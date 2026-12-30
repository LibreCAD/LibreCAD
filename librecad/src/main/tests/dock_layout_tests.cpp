// SPDX-License-Identifier: GPL-2.0-or-later

#include <QtTest>
#include <QtWidgets>

#include "qc_applicationwindow.h"
#include "rs_debug.h"
#include "rs_fontlist.h"
#include "rs_patternlist.h"
#include "rs_settings.h"
#include "rs_system.h"

class LC_DockLayoutTests : public QObject {
    Q_OBJECT

    QTemporaryDir settingsDirectory;
    QC_ApplicationWindow* window {nullptr};
    std::unique_ptr<QC_ApplicationWindow>* instance {nullptr};

    QDockWidget* addDock(const QString& name, const QSize& minimum = QSize(150, 60))
    {
        auto* dock = new QDockWidget(name, window);
        dock->setObjectName(name);
        auto* content = new QWidget(dock);
        content->setMinimumSize(minimum);
        dock->setWidget(content);
        window->addDockWidget(Qt::RightDockWidgetArea, dock);
        window->requestedDockVisibility[name] = true;
        return dock;
    }

    void isolatedLayout()
    {
        window->collapsedDockGroups.clear();
        for (auto it = window->requestedDockVisibility.begin(); it != window->requestedDockVisibility.end(); ++it)
            it.value() = false;
        window->applyDockVisibility();
        for (auto* toolbar : window->findChildren<QToolBar*>()) toolbar->hide();
        window->statusBar()->hide();
        window->requestedDockAreas[Qt::RightDockWidgetArea] = true;
        window->fittedDockState.clear();
    }

    void settle()
    {
        QTest::qWait(400);
    }

    static void sendMouse(QWidget* target, QEvent::Type type, const QPoint& global, Qt::MouseButtons buttons)
    {
        QMouseEvent event(type, target->mapFromGlobal(global), global,
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          buttons, Qt::NoModifier);
        QApplication::sendEvent(target, &event);
    }

    void dragCommandDock(QDockWidget* command, bool lateMove = false)
    {
        // Start on the vertical title, clear of the close and float buttons.
        const QPoint start(command->widget()->geometry().left() / 2, command->height() / 2);
        QVERIFY(!command->childAt(start));
        const QPoint startGlobal = command->mapToGlobal(start);
        sendMouse(command, QEvent::MouseButtonPress, startGlobal, Qt::LeftButton);
        QTest::qWait(50);
        QWidget* grabber = QWidget::mouseGrabber() ? QWidget::mouseGrabber() : command;
        for (int step = 1; step <= 20; ++step) {
            sendMouse(grabber, QEvent::MouseMove,
                      startGlobal + QPoint(-16 * step, -8 * step), Qt::LeftButton);
            QTest::qWait(30);
        }
        sendMouse(grabber, QEvent::MouseButtonRelease,
                  startGlobal + QPoint(-320, -160), Qt::NoButton);
        if (lateMove) {
            // The failed grab already delivered the only release.
            sendMouse(command, QEvent::MouseMove, startGlobal + QPoint(-321, -161), Qt::LeftButton);
            sendMouse(window, QEvent::MouseMove, startGlobal + QPoint(-305, -160), Qt::NoButton);
        }
        settle();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(settingsDirectory.isValid());
        qApp->setQuitOnLastWindowClosed(false);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settingsDirectory.path());
        QCoreApplication::setOrganizationName(QString("LibreCAD-DockLayoutTests-%1").arg(qApp->applicationPid()));
        QCoreApplication::setApplicationName("initialization");
        QCoreApplication::setApplicationVersion("2.2.1");
        RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
        RS_SETTINGS->init(qApp->organizationName(), qApp->applicationName());
        RS_SYSTEM->init("LibreCAD", "2.2.1", "librecad", QString(LIBRECAD_TEST_SOURCE_DIR) + "/unix");
        RS_FONTLIST->init();
        RS_PATTERNLIST->init();
    }

    void init()
    {
        QCoreApplication::setApplicationName(QString::fromLatin1(QTest::currentTestFunction()));
        QSettings settings;
        settings.clear();
        settings.setValue("Startup/FirstLoad", false);
        settings.setValue("Defaults/AutoBackupDocument", false);
        RS_SETTINGS->init(qApp->organizationName(), qApp->applicationName());
        if (!instance) instance = &QC_ApplicationWindow::getAppWindow();
        else instance->reset(new QC_ApplicationWindow);
        window = instance->get();
        window->prepareWindowForShow();
        window->resize(700, 500);
        window->show();
        settle();
    }

    void cleanup()
    {
        instance->reset();
        window = nullptr;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void cleanupTestCase()
    {
        QSettings(QSettings::NativeFormat, QSettings::UserScope, qApp->organizationName(),
                  "savedDockSizesSurviveRestart").clear();
    }

    void movingCommandEnablesDestination()
    {
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        window->requestDockVisible(command);
        window->addDockWidget(Qt::BottomDockWidgetArea, command);
        QVERIFY(window->requestedDockAreas.value(Qt::BottomDockWidgetArea));
        window->slotFileNew();
        QVERIFY(window->requestedDockVisibility.value(command->objectName()));
        QVERIFY(!command->isHidden());
    }

    void fullscreenDoesNotHideDocks()
    {
        isolatedLayout();
        auto* dock = addDock("fullscreen_panel");
        window->resize(700, 500);
        settle();
        QVERIFY(!dock->isHidden());
        window->showFullScreen();
        QTRY_VERIFY(window->isFullScreen());
        QTest::qWait(1500);
        QVERIFY(!dock->isHidden());
        window->showNormal();
        QTRY_VERIFY(!window->isFullScreen());
        QTest::qWait(1500);
        QVERIFY(!dock->isHidden());
    }

    void splitGroupsReclaimSharedWidth()
    {
        isolatedLayout();
        auto* first = addDock("split_first");
        auto* second = addDock("split_second");
        window->resize(420, 500);
        settle();
        QVERIFY(first->isHidden());
        QVERIFY(second->isHidden());
        QVERIFY(window->mdiAreaCAD->width() >= 320);
    }

    void protectedSplitGroupsCannotExceedScreen()
    {
        isolatedLayout();
        const QRect available = qApp->primaryScreen()->availableGeometry();
        auto* first = addDock("oversized_first", QSize(available.width() + 100, 60));
        auto* second = addDock("oversized_second", QSize(available.width() + 100, 60));
        window->requestDockVisible(second);
        window->fitDockLayout();
        QVERIFY(first->isHidden());
        QVERIFY(second->isHidden());
        QVERIFY(available.contains(window->frameGeometry()));
        QVERIFY(window->requestedDockVisibility.value(second->objectName()));
    }

    void toolbarClosureRestoresDocksWithoutWindowGrowth()
    {
        isolatedLayout();
        auto* first = addDock("restore_first");
        auto* second = addDock("restore_second");
        auto* toolbar = window->findChild<QToolBar*>("file_toolbar");
        QVERIFY(toolbar);
        toolbar->clear();
        auto* content = new QWidget(toolbar);
        content->setFixedSize(110, 100);
        toolbar->addWidget(content);
        window->addToolBar(Qt::LeftToolBarArea, toolbar);
        toolbar->show();
        window->resize(796, 500);
        window->resizeDocks({first}, {320}, Qt::Horizontal);
        settle();
        QVERIFY(first->isVisible());
        QVERIFY(second->isVisible());
        QCOMPARE(window->mdiAreaCAD->width(), 480);

        // The wider toolbar leaves too little room even at minimum dock width.
        content->setFixedWidth(200);
        settle();
        QVERIFY(first->isHidden());
        QVERIFY(second->isHidden());
        const QSize size = window->size();
        toolbar->hide();
        settle();
        QCOMPARE(window->size(), size);
        QVERIFY(!first->isHidden());
        QVERIFY(!second->isHidden());
        QVERIFY(window->mdiAreaCAD->width() >= 504);
    }

    void savingDoesNotMutateEffectiveLayout()
    {
        isolatedLayout();
        auto* first = addDock("save_first", QSize(150, 400));
        addDock("save_second", QSize(150, 400));
        auto collapsed = window->captureDockGroup(first);
        collapsed.pressure = Qt::Vertical;
        window->collapsedDockGroups.append(collapsed);
        window->applyDockVisibility();
        window->resize(700, 500);
        settle();
        const QByteArray state = window->saveState();
        const QRect geometry = window->geometry();
        const auto requested = window->requestedDockVisibility;
        const QByteArray intended = window->dockStateForSaving();
        settle();
        QCOMPARE(window->geometry(), geometry);
        QCOMPARE(window->saveState(), state);
        QCOMPARE(window->requestedDockVisibility, requested);
        QVERIFY(!intended.isEmpty());
    }

    void areaTogglePreservesIndividualChoices()
    {
        isolatedLayout();
        auto* first = addDock("area_first");
        auto* second = addDock("area_second");
        window->requestedDockVisibility[second->objectName()] = false;
        window->getAction("RightDockAreaToggle")->setChecked(true);
        window->getAction("RightDockAreaToggle")->trigger();
        QVERIFY(first->isHidden());
        QVERIFY(second->isHidden());
        window->getAction("RightDockAreaToggle")->trigger();
        QVERIFY(!first->isHidden());
        QVERIFY(second->isHidden());
    }

    void leftAreaTogglePreservesDockSizes()
    {
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        QVERIFY(line && circle);
        window->requestedDockAreas[Qt::RightDockWidgetArea] = false;
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        window->requestedDockVisibility[line->objectName()] = true;
        window->requestedDockVisibility[circle->objectName()] = true;
        window->applyDockVisibility();
        window->resize(796, 550);
        settle();
        window->resizeDocks({line}, {260}, Qt::Horizontal);
        window->resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
        settle();
        const QSize lineSize = line->size();
        const QSize circleSize = circle->size();
        for (bool viaDock : {false, true}) {
            window->toggleLeftDockArea(false);
            settle();
            if (viaDock) window->requestDockVisible(line);
            else window->toggleLeftDockArea(true);
            settle();
            QCOMPARE(line->size(), lineSize);
            QCOMPARE(circle->size(), circleSize);
        }
    }

    void constrainedDockSizesSurviveRepeatedToggle()
    {
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        QVERIFY(line && circle);
        window->requestedDockAreas[Qt::RightDockWidgetArea] = false;
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        window->requestedDockVisibility[line->objectName()] = true;
        window->requestedDockVisibility[circle->objectName()] = true;
        window->applyDockVisibility();
        window->resize(796, 550);
        settle();
        window->resizeDocks({line}, {260}, Qt::Horizontal);
        window->resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
        settle();
        const QSize lineSize = line->size(), circleSize = circle->size();
        window->toggleLeftDockArea(false);
        settle();
        const QVariantMap saved = window->dockAreaSizes;
        QVERIFY(!saved.isEmpty());
        window->resize(420, 400);
        settle();
        window->toggleLeftDockArea(true);
        settle();
        QCOMPARE(window->dockAreaSizes, saved);
        window->toggleLeftDockArea(false);
        settle();
        QCOMPARE(window->dockAreaSizes, saved);
        window->resize(796, 550);
        settle();
        window->toggleLeftDockArea(true);
        settle();
        QCOMPARE(line->size(), lineSize);
        QCOMPARE(circle->size(), circleSize);
        QVERIFY(window->dockAreaSizes.isEmpty());
    }

    void restoringAreaKeepsOtherDockChanges()
    {
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        QVERIFY(line);
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        window->requestedDockVisibility[line->objectName()] = true;
        window->applyDockVisibility();
        auto* right = addDock("independent_right", QSize(100, 60));
        window->resize(796, 550);
        settle();
        window->resizeDocks({line}, {150}, Qt::Horizontal);
        settle();
        window->toggleLeftDockArea(false);
        settle();
        window->resizeDocks({right}, {120}, Qt::Horizontal);
        settle();
        const int width = right->width();
        window->toggleLeftDockArea(true);
        settle();
        QCOMPARE(right->width(), width);
    }

    void movedDockDoesNotBlockNewAreaSnapshot()
    {
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        QVERIFY(line && circle);
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        window->requestedDockVisibility[line->objectName()] = true;
        window->applyDockVisibility();
        window->resize(796, 550);
        settle();
        window->toggleLeftDockArea(false);
        settle();
        QVERIFY(!window->dockAreaSizes.isEmpty());
        window->resize(600, 450);
        window->toggleLeftDockArea(true);
        settle();
        QVERIFY(!window->dockAreaSizes.isEmpty());

        window->addDockWidget(Qt::RightDockWidgetArea, line);
        window->resize(796, 550);
        settle();
        QVERIFY(window->dockAreaSizes.isEmpty());

        window->requestDockVisible(circle);
        settle();
        window->toggleLeftDockArea(false);
        settle();
        const QString leftKey = QString::number(int(Qt::LeftDockWidgetArea));
        QVERIFY(window->dockAreaSizes.value(leftKey).toMap().contains(circle->objectName()));
    }

    void issue3185TabbedToggle_data()
    {
        QTest::addColumn<int>("tabPosition");
        QTest::newRow("south") << int(QTabWidget::South);
        QTest::newRow("north") << int(QTabWidget::North);
        QTest::newRow("west") << int(QTabWidget::West);
        QTest::newRow("east") << int(QTabWidget::East);
    }

    void issue3185TabbedToggle()
    {
        QFETCH(int, tabPosition);
        isolatedLayout();
        window->setTabPosition(Qt::LeftDockWidgetArea, QTabWidget::TabPosition(tabPosition));
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* polyline = window->findChild<QDockWidget*>("dock_polyline");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        auto* curve = window->findChild<QDockWidget*>("dock_curve");
        auto* ellipse = window->findChild<QDockWidget*>("dock_ellipse");
        QVERIFY(line && polyline && circle && curve && ellipse);
        window->requestedDockAreas[Qt::RightDockWidgetArea] = false;
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        for (auto* dock : {line, polyline, circle, curve, ellipse})
            window->requestedDockVisibility[dock->objectName()] = true;
        window->applyDockVisibility();
        window->resize(796, 550);
        line->raise();
        curve->raise();
        settle();
        window->resizeDocks({line}, {260}, Qt::Horizontal);
        window->resizeDocks({line, curve}, {140, 360}, Qt::Vertical);
        settle();
        const QSize lineSize = line->size(), curveSize = curve->size();
        const QString firstSelection = window->captureDockGroup(line).selected;
        const QString secondSelection = window->captureDockGroup(curve).selected;
        QVERIFY(!line->isHidden());
        QVERIFY(!curve->isHidden());
        QVERIFY(window->rect().intersects(line->geometry()));
        QVERIFY(window->rect().intersects(curve->geometry()));
        QCOMPARE(firstSelection, line->objectName());
        QCOMPARE(secondSelection, curve->objectName());
        window->toggleLeftDockArea(false);
        settle();
        window->toggleLeftDockArea(true);
        settle();
        const auto firstAfter = window->captureDockGroup(line).selected;
        const auto secondAfter = window->captureDockGroup(curve).selected;
        QVERIFY(!line->isHidden());
        QVERIFY(!curve->isHidden());
        QVERIFY(window->rect().intersects(line->geometry()));
        QVERIFY(window->rect().intersects(curve->geometry()));
        QCOMPARE(firstAfter, firstSelection);
        QCOMPARE(secondAfter, secondSelection);
        QCOMPARE(line->size(), lineSize);
        QCOMPARE(curve->size(), curveSize);
        QVERIFY(window->dockAreaSizes.isEmpty());
        window->toggleLeftDockArea(false);
        settle();
        window->requestDockVisible(polyline);
        settle();
        QVERIFY(!polyline->isHidden());
        QVERIFY(window->rect().intersects(polyline->geometry()));
    }

    void issue3185TabbedRestart_data()
    {
        QTest::addColumn<bool>("hidden");
        QTest::addColumn<bool>("maximized");
        QTest::newRow("visible at exit") << false << false;
        QTest::newRow("hidden at exit") << true << false;
        QTest::newRow("visible maximized") << false << true;
        QTest::newRow("hidden maximized") << true << true;
    }

    void issue3185TabbedRestart()
    {
        QFETCH(bool, hidden);
        QFETCH(bool, maximized);
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* polyline = window->findChild<QDockWidget*>("dock_polyline");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        auto* curve = window->findChild<QDockWidget*>("dock_curve");
        auto* ellipse = window->findChild<QDockWidget*>("dock_ellipse");
        QVERIFY(line && polyline && circle && curve && ellipse);
        window->requestedDockAreas[Qt::RightDockWidgetArea] = false;
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        for (auto* dock : {line, polyline, circle, curve, ellipse})
            window->requestedDockVisibility[dock->objectName()] = true;
        window->applyDockVisibility();
        if (maximized) window->showMaximized();
        else window->resize(796, 550);
        line->raise();
        curve->raise();
        settle();
        window->resizeDocks({line}, {260}, Qt::Horizontal);
        window->resizeDocks({line, curve}, {140, 360}, Qt::Vertical);
        settle();
        const QSize lineSize = line->size(), curveSize = curve->size();
        QVERIFY(!line->isHidden());
        QVERIFY(!curve->isHidden());
        QVERIFY(window->rect().intersects(line->geometry()));
        QVERIFY(window->rect().intersects(curve->geometry()));
        if (hidden) { window->toggleLeftDockArea(false); settle(); }
        const QByteArray geometry = window->saveGeometry();
        QSettings settings;
        const QVariantMap savedSizes = window->dockSizesForSaving();
        if (hidden || maximized)
            QVERIFY(savedSizes.contains(QString::number(int(Qt::LeftDockWidgetArea))));
        settings.setValue("Geometry/StateOfWidgets", window->dockStateForSaving());
        settings.setValue("Geometry/DockAreaSizes", savedSizes);
        QVariantMap requested;
        for (auto it = window->requestedDockVisibility.cbegin(); it != window->requestedDockVisibility.cend(); ++it)
            requested.insert(it.key(), it.value());
        settings.setValue("Geometry/RequestedDockVisibility", requested);
        settings.setValue("Geometry/LeftDockArea", window->requestedDockAreas.value(Qt::LeftDockWidgetArea));
        settings.setValue("Geometry/RightDockArea", window->requestedDockAreas.value(Qt::RightDockWidgetArea));
        settings.setValue("Geometry/TopDockArea", window->requestedDockAreas.value(Qt::TopDockWidgetArea));
        settings.setValue("Geometry/BottomDockArea", window->requestedDockAreas.value(Qt::BottomDockWidgetArea));
        settings.setValue("Geometry/FloatingDockwidgets", window->requestedDockAreas.value(Qt::NoDockWidgetArea));
        settings.sync();
        instance->reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        instance->reset(new QC_ApplicationWindow);
        window = instance->get();
        window->restoreGeometry(geometry);
        window->prepareWindowForShow();
        for (auto* toolbar : window->findChildren<QToolBar*>()) toolbar->hide();
        window->statusBar()->hide();
        if (maximized) window->showMaximized();
        else window->show();
        settle();
        if (hidden) { window->toggleLeftDockArea(true); settle(); }
        line = window->findChild<QDockWidget*>("dock_line");
        curve = window->findChild<QDockWidget*>("dock_curve");
        QVERIFY(line && curve);
        QVERIFY(!line->isHidden());
        QVERIFY(!curve->isHidden());
        QVERIFY(window->rect().intersects(line->geometry()));
        QVERIFY(window->rect().intersects(curve->geometry()));
        QCOMPARE(line->size(), lineSize);
        QCOMPARE(curve->size(), curveSize);
        QVERIFY(window->dockAreaSizes.isEmpty());
    }

    void savedDockSizesSurviveRestart_data()
    {
        QTest::addColumn<bool>("reopenConstrained");
        QTest::newRow("area hidden") << false;
        QTest::newRow("area open in smaller window") << true;
    }

    void savedDockSizesSurviveRestart()
    {
        QFETCH(bool, reopenConstrained);
        isolatedLayout();
        auto* line = window->findChild<QDockWidget*>("dock_line");
        auto* circle = window->findChild<QDockWidget*>("dock_circle");
        QVERIFY(line && circle);
        window->requestedDockAreas[Qt::RightDockWidgetArea] = false;
        window->requestedDockAreas[Qt::LeftDockWidgetArea] = true;
        window->requestedDockVisibility[line->objectName()] = true;
        window->requestedDockVisibility[circle->objectName()] = true;
        window->applyDockVisibility();
        window->resize(796, 550);
        settle();
        window->resizeDocks({line}, {260}, Qt::Horizontal);
        window->resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
        settle();
        const QSize lineSize = line->size(), circleSize = circle->size();
        window->toggleLeftDockArea(false);
        settle();
        if (reopenConstrained) {
            window->resize(420, 400);
            settle();
            window->toggleLeftDockArea(true);
            settle();
        }
        const QVariantMap saved = window->dockAreaSizes;
        QVERIFY(!saved.isEmpty());
        struct NativeSettingsGuard {
            QSettings::Format previous {QSettings::defaultFormat()};
            NativeSettingsGuard() { QSettings::setDefaultFormat(QSettings::NativeFormat); }
            ~NativeSettingsGuard() { QSettings::setDefaultFormat(previous); }
        } nativeSettings;
        window->storeSettings();
        QCOMPARE(QSettings().value("Geometry/DockAreaSizes").toMap(), saved);
        instance->reset();
        instance->reset(new QC_ApplicationWindow);
        window = instance->get();
        window->prepareWindowForShow();
        for (auto* toolbar : window->findChildren<QToolBar*>()) toolbar->hide();
        window->statusBar()->hide();
        window->show();
        settle();
        QCOMPARE(window->dockAreaSizes, saved);
        window->resize(796, 550);
        settle();
        if (!reopenConstrained) window->toggleLeftDockArea(true);
        settle();
        line = window->findChild<QDockWidget*>("dock_line");
        circle = window->findChild<QDockWidget*>("dock_circle");
        QVERIFY(line && circle);
        QCOMPARE(line->size(), lineSize);
        QCOMPARE(circle->size(), circleSize);
        QVERIFY(window->dockAreaSizes.isEmpty());
    }

    void explicitPenWizardChoiceSurvivesActivationAndRestore()
    {
        auto* pen = window->findChild<QDockWidget*>("pen_wiz");
        window->requestDockVisible(pen);
        window->slotFileNew();
        QVERIFY(window->requestedDockVisibility.value("pen_wiz"));
        QSettings settings;
        settings.setValue("Geometry/StateOfWidgets", window->dockStateForSaving());
        QVariantMap requested;
        for (auto it = window->requestedDockVisibility.cbegin(); it != window->requestedDockVisibility.cend(); ++it)
            requested.insert(it.key(), it.value());
        settings.setValue("Geometry/RequestedDockVisibility", requested);
        window->initSettings();
        QVERIFY(window->requestedDockVisibility.value("pen_wiz"));
    }

    void collapsedTabGroupRetainsSelection()
    {
        isolatedLayout();
        auto* first = addDock("tab_first");
        auto* second = addDock("tab_second");
        window->tabifyDockWidget(first, second);
        second->raise();
        addDock("tab_split");
        window->resize(796, 500);
        settle();
        const auto intended = window->captureDockGroup(second);
        window->resize(420, 500);
        settle();
        QVERIFY(first->isHidden());
        QVERIFY(second->isHidden());
        window->resize(796, 500);
        settle();
        QVERIFY(!first->isHidden());
        QVERIFY(!second->isHidden());
        const auto restored = window->captureDockGroup(second);
        QCOMPARE(restored.names, intended.names);
        QCOMPARE(restored.selected, intended.selected);
    }

    void userHiddenDockStaysHidden()
    {
        auto* dock = window->findChild<QDockWidget*>("layer_dockwidget");
        window->requestDockVisible(dock);
        dock->close();
        QVERIFY(!window->requestedDockVisibility.value(dock->objectName()));
        window->resize(1800, 1400);
        settle();
        QVERIFY(dock->isHidden());
    }

    void commandFocusSurvivesDeferredFit()
    {
        window->slotFocusCommandLine();
        settle();
        QVERIFY(!window->findChild<QDockWidget*>("command_dockwidget")->isHidden());
    }

    void hidingPriorityTabReleasesItsGroup()
    {
        isolatedLayout();
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        auto* layers = window->findChild<QDockWidget*>("layer_dockwidget");
        window->tabifyDockWidget(layers, command);
        window->resize(420, 500);
        window->requestDockVisible(layers);
        window->requestDockVisible(command);
        settle();
        QVERIFY(!command->isHidden());
        QVERIFY(window->rect().contains(command->geometry()));
        window->requestDockVisible(command);
        window->fitDockLayout();
        QCOMPARE(window->priorityDockName, command->objectName());
        command->toggleViewAction()->trigger();
        QVERIFY(window->priorityDockName.isEmpty());
        settle();
        QVERIFY(!window->requestedDockVisibility.value(command->objectName()));
        QVERIFY(window->requestedDockVisibility.value(layers->objectName()));
        QVERIFY(layers->isHidden());
        QVERIFY(window->mdiAreaCAD->width() >= 320);
    }

    void floatingCommandIsClampedToScreen()
    {
        auto* dock = window->findChild<QDockWidget*>("command_dockwidget");
        dock->setFloating(true);
        window->requestDockVisible(dock);
        dock->move(-10000, -10000);
        settle();
        QVERIFY(qApp->primaryScreen()->availableGeometry().contains(dock->frameGeometry()));
    }

    void invalidStateUsesFactoryVisibility()
    {
        QSettings settings;
        settings.setValue("Geometry/StateOfWidgets", QByteArray("invalid"));
        settings.remove("Geometry/RequestedDockVisibility");
        window->initSettings();
        QCOMPARE(window->requestedDockVisibility, window->factoryDockVisibility);
    }

    void initialRightDockWidth_data()
    {
        QTest::addColumn<QString>("state");
        QTest::newRow("missing") << QString();
        QTest::newRow("invalid") << QString("invalid");
        QTest::newRow("saved") << QString("saved");
    }

    void initialRightDockWidth()
    {
        QFETCH(QString, state);
        window->hide();
        window->resize(1280, 900);
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestDockVisible(command);
        window->resizeDocks({command}, {600}, Qt::Horizontal);
        window->layout()->activate();
        const int savedWidth = command->width();
        QVERIFY(savedWidth > 390);
        QSettings settings;
        if (state == "saved") settings.setValue("Geometry/StateOfWidgets", window->saveState());
        else if (state.isEmpty()) settings.remove("Geometry/StateOfWidgets");
        else settings.setValue("Geometry/StateOfWidgets", state.toLatin1());
        window->initSettings();
        window->layout()->activate();
        QCOMPARE(command->width(), state == "saved" ? savedWidth : 390);
        window->resizeDocks({command}, {600}, Qt::Horizontal);
        window->layout()->activate();
        QCOMPARE(command->width(), savedWidth);
    }

    void dockShrinksBeforeHiding_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("area");
        QTest::addColumn<bool>("tabbed");
        const QString command = QStringLiteral("command_dockwidget");
        const QString line = QStringLiteral("dock_line");
        QTest::newRow("bottom") << command << int(Qt::BottomDockWidgetArea) << false;
        QTest::newRow("top") << command << int(Qt::TopDockWidgetArea) << false;
        QTest::newRow("bottom tabs") << command << int(Qt::BottomDockWidgetArea) << true;
        QTest::newRow("line below") << line << int(Qt::BottomDockWidgetArea) << false;
        QTest::newRow("line above") << line << int(Qt::TopDockWidgetArea) << false;
        QTest::newRow("line right") << line << int(Qt::RightDockWidgetArea) << false;
        QTest::newRow("blocks left") << QStringLiteral("block_dockwidget") << int(Qt::LeftDockWidgetArea) << false;
    }

    void dockShrinksBeforeHiding()
    {
        QFETCH(QString, name);
        QFETCH(int, area);
        QFETCH(bool, tabbed);
        isolatedLayout();
        auto* dock = window->findChild<QDockWidget*>(name);
        QVERIFY(dock);
        window->resize(796, 540);
        window->requestedDockAreas[window->dockWidgetArea(dock)] = true;
        window->requestedDockVisibility[name] = true;
        window->applyDockVisibility();
        settle();

        const QSize originalSize = window->size();
        window->addDockWidget(Qt::DockWidgetArea(area), dock);
        QDockWidget* peer = nullptr;
        if (tabbed) {
            peer = addDock("command_peer");
            window->tabifyDockWidget(dock, peer);
            peer->show();
            dock->raise();
        }
        const bool side = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
        window->resizeDocks({dock}, {side ? 400 : 250}, side ? Qt::Horizontal : Qt::Vertical);
        window->layout()->activate();
        QVERIFY(dock->isVisible());
        QVERIFY(side ? window->mdiAreaCAD->width() < 480 : window->mdiAreaCAD->height() < 320);
        settle();

        QCOMPARE(window->dockWidgetArea(dock), Qt::DockWidgetArea(area));
        QVERIFY(dock->isVisible());
        QVERIFY(window->rect().intersects(dock->geometry()));
        QVERIFY(window->mdiAreaCAD->width() >= 480);
        QVERIFY(window->mdiAreaCAD->height() >= 320);
        QVERIFY(dock->height() >= dock->widget()->minimumSizeHint().height());
        QVERIFY(dock->width() >= dock->widget()->minimumSizeHint().width());
        if (peer) QVERIFY(window->tabifiedDockWidgets(dock).contains(peer));
        QCOMPARE(window->size(), originalSize);
    }

    void droppedDockHasPriority()
    {
        isolatedLayout();
        auto* dock = window->findChild<QDockWidget*>("block_dockwidget");
        QVERIFY(dock);
        window->resize(796, 500);
        window->requestedDockVisibility[dock->objectName()] = true;
        window->applyDockVisibility();
        auto* other = addDock("other", QSize(250, 60));
        settle();
        QVERIFY(dock->isVisible());
        QVERIFY(other->isVisible());

        // The two side panels cannot both fit alongside a 480-pixel canvas.
        window->addDockWidget(Qt::LeftDockWidgetArea, dock);
        settle();
        QVERIFY(dock->isVisible());
        QVERIFY(other->isHidden());
        QVERIFY(window->requestedDockVisibility.value(other->objectName()));
        dock->close();
        settle();
        QVERIFY(other->isVisible());
        QVERIFY(dock->isHidden());
        QVERIFY(!window->requestedDockVisibility.value(dock->objectName()));
    }

    void automaticCollapseNotifiesOnce()
    {
        isolatedLayout();
        window->resize(796, 550);
        window->statusBar()->show();
        settle();
        window->statusBar()->clearMessage();
        auto* dock = addDock("wide_panel", QSize(240, 60));
        window->resize(550, 550);
        settle();
        QVERIFY(dock->isHidden());
        QVERIFY(!window->statusBar()->currentMessage().isEmpty());
        window->statusBar()->clearMessage();
        window->fitDockLayout();
        QVERIFY(window->statusBar()->currentMessage().isEmpty());
        window->resize(796, 550);
        settle();
        QVERIFY(dock->isVisible());
        QVERIFY(window->statusBar()->currentMessage().isEmpty());
    }

    void commandHistoryShrinksBeforeHidingDock()
    {
        isolatedLayout();
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestedDockVisibility[command->objectName()] = true;
        window->applyDockVisibility();
        auto* panel = addDock("stacked_panel", QSize(150, 290));
        window->resize(796, 500);
        settle();
        QCOMPARE(window->height(), 500);
        QVERIFY(!panel->isHidden());
        QVERIFY(!command->isHidden());
        QVERIFY(command->height() < command->sizeHint().height());
        QVERIFY(command->height() >= command->widget()->minimumSizeHint().height());
    }

    void shortWindowKeepsRequestedHeight()
    {
        isolatedLayout();
        auto* dock = addDock("tall_panel", QSize(150, 460));
        dock->setMinimumHeight(qApp->primaryScreen()->availableGeometry().height() + 1);
        settle();
        QVERIFY(dock->isHidden());

        // A rejected dock restore can resize the widget even when the native
        // window stays put. The window manager's reply then triggers another fit.
        struct ResizeCounter : QObject {
            int count = 0;
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) ++count;
                return false;
            }
        } resizes;
        window->installEventFilter(&resizes);
        const int height = window->height() - 3;
        window->resize(window->width(), height);
        settle();
        QCOMPARE(resizes.count, 1);
        QCOMPARE(window->height(), height);
        QVERIFY(dock->isHidden());
        QVERIFY(window->requestedDockVisibility.value(dock->objectName()));

        dock->setMinimumHeight(0);
        window->resize(760, 550);
        settle();
        QVERIFY(!dock->isHidden());

        window->resize(760, 430);
        settle();
        QCOMPARE(window->height(), 430);
        QVERIFY(dock->isHidden());
    }

    void maximizedWindowFitsTallDock()
    {
        isolatedLayout();
        window->showMaximized();
        settle();
        const QSize maximized = window->size();
        auto* dock = addDock("oversized_tall");
        // Leave too little room for the dock and menu bar together.
        dock->setMinimumHeight(maximized.height() - window->menuBar()->sizeHint().height() + 1);
        window->requestDockVisible(dock);
        settle();
        QCOMPARE(window->size(), maximized);
        QVERIFY(dock->isHidden());
        QVERIFY(window->requestedDockVisibility.value(dock->objectName()));
    }

    void firstRunMaximizeFitsScreen()
    {
        QSettings().setValue("Startup/FirstLoad", true);
        instance->reset(new QC_ApplicationWindow);
        window = instance->get();
        window->prepareWindowForShow();
        window->showMaximized();
        settle();
        const QSize available = qApp->primaryScreen()->availableGeometry().size();
        QVERIFY(window->isMaximized());
        QVERIFY(!window->windowResizeIdle.isActive());
        QVERIFY(window->width() <= available.width());
        QVERIFY(window->height() <= available.height());
        QVERIFY(window->mdiAreaCAD->width() >= qMin(480, qMax(200, window->width() - 100)));
        QVERIFY(window->mdiAreaCAD->height() >= qMin(320, qMax(160, window->height() - 100)));
        QVERIFY(window->layout()->totalMinimumSize().width() <= window->width());
        QVERIFY(window->layout()->totalMinimumSize().height() <= window->height());
    }

    void oversizedRestoredGeometryFitsScreen()
    {
        window->setGeometry(-200, -100, 1800, 1400);
        window->prepareWindowForShow();
        settle();
        QVERIFY(qApp->primaryScreen()->availableGeometry().contains(window->frameGeometry()));
    }

    void draggingCommandDockKeepsLayoutAndSurvivesResize_data()
    {
        QTest::addColumn<bool>("lateMove");
        QTest::newRow("regular drop") << false;
        QTest::newRow("early release followed by motion") << true;
    }

    void draggingCommandDockKeepsLayoutAndSurvivesResize()
    {
        QFETCH(bool, lateMove);
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestDockVisible(command);
        settle();
        QVERIFY(!command->isHidden());

        const int mdiHeightBefore = window->mdiAreaCAD->height();
        const int centralTopBefore = window->centralWidget()->geometry().top();
        QVERIFY(mdiHeightBefore > 80);

        dragCommandDock(command, lateMove);
        QVERIFY(command->isFloating());
        QVERIFY(window->dockRestoreUnsafe);
        QVERIFY(window->isVisible());
        QVERIFY2(window->mdiAreaCAD->height() >= mdiHeightBefore - 20,
                 qPrintable(QString("MDI height collapsed after Command drag: %1 -> %2")
                            .arg(mdiHeightBefore).arg(window->mdiAreaCAD->height())));
        QVERIFY2(qAbs(window->centralWidget()->geometry().top() - centralTopBefore) <= 8,
                 "Central widget moved after Command drag");

        window->resize(qMax(320, window->width() - 40), qMax(240, window->height() - 40));
        settle();
        QVERIFY(window->isVisible());
        QVERIFY2(window->mdiAreaCAD->height() > 80, "MDI collapsed after resize following Command drag");
        QVERIFY(window->centralWidget()->geometry().top() < window->height() / 2);
        QTRY_VERIFY(!window->dockDragIdle.isActive());
        QTRY_COMPARE(window->fittedDockCanvas, window->mdiAreaCAD->size());
        const QByteArray effective = window->saveState();
        QVERIFY(!window->dockStateForSaving().isEmpty());
        QCOMPARE(window->saveState(), effective);
    }

    void dockContentSelectionDoesNotStartDockDrag()
    {
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestDockVisible(command);
        settle();
        auto* edit = command->findChild<QLineEdit*>();
        QVERIFY(edit);
        edit->setText("test selection of command text");
        const QPoint start = edit->mapToGlobal(QPoint(6, edit->height() / 2));
        const QPoint end = start + QPoint(51, 0);
        sendMouse(edit, QEvent::MouseButtonPress, start, Qt::LeftButton);
        sendMouse(edit, QEvent::MouseMove, end, Qt::LeftButton);
        sendMouse(edit, QEvent::MouseButtonRelease, end, Qt::NoButton);
        QVERIFY(edit->hasSelectedText());
        QVERIFY(!window->dockDragIdle.isActive());
        QVERIFY(!window->dockRestoreUnsafe);
    }

    void dockTrackingLeavesOtherWindowsShortcutsAlone()
    {
        QWidget other;
        QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_Return, Qt::NoModifier);
        key.ignore();
        QApplication::sendEvent(&other, &key);
        QVERIFY(!key.isAccepted());
    }

    void rejectedCollapseAfterDragPreservesSplitTabs_data()
    {
        issue3185TabbedToggle_data();
    }

    void rejectedCollapseAfterDragPreservesSplitTabs()
    {
        QFETCH(int, tabPosition);
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestDockVisible(command);
        settle();
        dragCommandDock(command);
        QVERIFY(command->isFloating());

        // Hiding the right-hand tabs cannot relieve vertical pressure from a
        // bottom dock. Each rejected trial must restore both split groups.
        isolatedLayout();
        window->setTabPosition(Qt::RightDockWidgetArea, QTabWidget::TabPosition(tabPosition));
        window->requestedDockAreas[Qt::BottomDockWidgetArea] = true;
        auto* upper = addDock("upper");
        auto* lower = addDock("lower");
        window->tabifyDockWidget(upper, addDock("upper_peer"));
        window->tabifyDockWidget(lower, addDock("lower_peer"));
        window->resize(796, 500);
        settle();
        upper->raise();
        lower->raise();
        settle();
        window->resizeDocks({upper}, {217}, Qt::Horizontal);
        window->resizeDocks({upper, lower}, {153, 310}, Qt::Vertical);
        settle();
        const QRect upperRect = upper->geometry(), lowerRect = lower->geometry();
        QVERIFY(window->rect().intersects(upperRect));
        QVERIFY(window->rect().intersects(lowerRect));
        auto* bottom = addDock("tall_bottom", QSize(160, 300));
        window->addDockWidget(Qt::BottomDockWidgetArea, bottom);
        bottom->show();
        settle();
        QVERIFY(bottom->isHidden());
        QCOMPARE(upper->geometry(), upperRect);
        QCOMPARE(lower->geometry(), lowerRect);
        const QByteArray effective = window->saveState();
        QVERIFY(!window->dockStateForSaving().isEmpty());
        QCOMPARE(window->saveState(), effective);
    }

    void floatingCommandKeepsCanvasHeight()
    {
        auto* command = window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(command);
        window->requestDockVisible(command);
        settle();
        const int before = window->mdiAreaCAD->height();
        command->setFloating(true);
        settle();
        QVERIFY(command->isFloating());
        QVERIFY(!window->dockRestoreUnsafe);
        QVERIFY(window->mdiAreaCAD->height() >= before - 20);
        window->resize(qMax(320, window->width() - 40), qMax(240, window->height() - 40));
        settle();
        QVERIFY(window->isVisible());
        QVERIFY(window->mdiAreaCAD->height() > 80);
    }

    void enlargeKeepsSingleStatusBar()
    {
        auto assertStatusBarAtBottom = [this] {
            QCOMPARE(window->findChildren<QStatusBar*>().size(), 1);
            QVERIFY(window->statusBar()->isVisible());
            QVERIFY(window->statusBar()->geometry().bottom() >= window->height() - 8);
            QVERIFY(window->centralWidget()->geometry().bottom() < window->statusBar()->geometry().top());
            if (auto* snap = window->findChild<QToolBar*>("snap_toolbar")) {
                QVERIFY(snap->isVisible());
                QVERIFY(snap->geometry().bottom() < window->statusBar()->geometry().top());
            }
            QWidget* hit = window->childAt(window->width() / 2, window->height() - 12);
            while (hit && hit != window->statusBar()) hit = hit->parentWidget();
            QCOMPARE(hit, window->statusBar());
        };

        window->statusBar()->show();
        const QRect available = qApp->primaryScreen()->availableGeometry();
        window->setGeometry(available.x() + 20, available.y() + 20,
                            qMin(700, available.width() - 40),
                            qMin(480, available.height() - 80));
        settle();
        assertStatusBarAtBottom();

        const int startHeight = window->height();
        for (int height = startHeight + 10; height <= available.height() + 80; height += 10) {
            window->resize(window->width(), height);
            QTest::qWait(20);
        }
        settle();
        QVERIFY(!window->windowResizeIdle.isActive());
        QVERIFY(available.contains(window->frameGeometry()));
        assertStatusBarAtBottom();

        window->resize(window->width(), qMax(360, window->height() - 80));
        settle();
        assertStatusBarAtBottom();

        for (int height = window->height() + 10; height <= available.height() + 80; height += 10) {
            window->resize(window->width(), height);
            QTest::qWait(20);
        }
        settle();
        QVERIFY(!window->windowResizeIdle.isActive());
        QVERIFY(available.contains(window->frameGeometry()));
        assertStatusBarAtBottom();
        QVERIFY(window->layout()->totalMinimumSize().height() <= window->height());
    }

    void firstRunMaximizeFitsDuringContinuedResizes()
    {
        QSettings().setValue("Startup/FirstLoad", true);
        instance->reset(new QC_ApplicationWindow);
        window = instance->get();
        window->prepareWindowForShow();
        window->showMaximized();
        QTest::qWait(20);
        // Font and layout work can keep delivering resize events after maximize.
        // Dock fitting still has to finish while those events continue.
        for (int i = 0; i < 10; ++i) {
            QResizeEvent event(window->size(), window->size());
            QApplication::sendEvent(window, &event);
            QTest::qWait(50);
        }
        QVERIFY(window->isMaximized());
        QVERIFY(window->mdiAreaCAD->width() >= qMin(480, qMax(200, window->width() - 100)));
        QVERIFY(window->mdiAreaCAD->height() >= qMin(320, qMax(160, window->height() - 100)));
        QVERIFY(window->layout()->totalMinimumSize().width() <= window->width());
        QVERIFY(window->layout()->totalMinimumSize().height() <= window->height());
        QVERIFY(!window->windowResizeIdle.isActive());
    }
};

QTEST_MAIN(LC_DockLayoutTests)
#include "dock_layout_tests.moc"
