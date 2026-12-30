/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2019 Shawn Curry (noneyabiz@mail.wasent.cz)
** Copyright (C) 2018 Simon Wells (simonrwells@gmail.com)
** Copyright (C) 2015-2016 ravas (github.com/r-a-v-a-s)
** Copyright (C) 2015 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include "qc_applicationwindow.h"
#include "rs_system.h"

#include <QCloseEvent>
#include <QApplication>
#include <QGuiApplication>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QLayout>
#include <QMenuBar>
#include <QMdiArea>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QScreen>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTabBar>
#include <QStyleHints>
#include <QTimer>
#include <QToolBar>
#include <QWindow>

#include <algorithm>
#include <limits>
#include <utility>

#include "lc_iconcolorsoptions.h"

#include "lc_action_block_library_insert.h"
#include "lc_action_options_manager.h"
#include "lc_actiongroupmanager.h"
#include "lc_actionsshortcutsdialog.h"
#include "lc_anglesbasiswidget.h"
#include "lc_applicationwindowinitializer.h"
#include "lc_appwindowdialogsinvoker.h"
#include "lc_creatorinvoker.h"
#include "lc_customstylehelper.h"
#include "lc_defaultactioncontext.h"
#include "lc_documentsstorage.h"
#include "lc_exporttoimageservice.h"
#include "lc_graphicviewport.h"
#include "lc_gridviewinvoker.h"
#include "lc_infocursorsettingsmanager.h"
#include "lc_lastopenfilesopener.h"
#include "lc_layertreewidget.h"
#include "lc_menufactory.h"
#include "lc_namedviewslistwidget.h"
#include "lc_offsetimportsession.h"
#include "lc_penpalettewidget.h"
#include "lc_penwizard.h"
#include "lc_printing.h"
#include "lc_propertysheetwidget.h"
#include "lc_qtstatusbarmanager.h"
#include "lc_quickinfowidget.h"
#include "lc_releasechecker.h"
#include "lc_relzerocoordinateswidget.h"
#include "lc_shortcuts_manager.h"
#include "lc_snapmanager.h"
#include "lc_snapoptionswidgetsholder.h"
#include "lc_ucslistwidget.h"
#include "lc_ucsstatewidget.h"
#include "lc_workspacesinvoker.h"
#include "qc_dialogfactory.h"
#include "qc_mdiwindow.h"
#include "qg_actionhandler.h"
#include "qg_activelayername.h"
#include "qg_blockwidget.h"
#include "qg_commandwidget.h"
#include "qg_coordinatewidget.h"
#include "qg_exitdialog.h"
#include "qg_graphicview.h"
#include "qg_layerwidget.h"
#include "qg_librarywidget.h"
#include "qg_mousewidget.h"
#include "qg_pentoolbar.h"
#include "qg_recentfiles.h"
#include "qg_selectionwidget.h"
#include "qg_snaptoolbar.h"
#include "rs_actioninterface.h"
#include "rs_actionprintpreview.h"
#include "rs_debug.h"
#include "rs_fileio.h"
#include "rs_settings.h"
#include "rs_units.h"
#include "twostackedlabels.h"

#ifndef QC_APP_ICON
# define QC_APP_ICON ":/images/librecad.png"
#endif
#ifndef QC_ABOUT_ICON
# define QC_ABOUT_ICON ":/images/intro_librecad.png"
#endif

/*	- Window Title Bar Extra (character) Size.
 *	- Notes: Extra characters appearing in the windows title bar
 *	  are " - [", ... "]" (5), and sometimes "Print preview of " (17).
 *	*/
#define WTB_EXTRA_SIZE        (5 + 17)

/*	Window Title Bar Maximum Size.
 *	Notes: On Windows XP, this is 79.
 *	*/
#define WTB_MAX_SIZE        79

class QSplashScreen;
/**
 * Constructor. Initializes the app.
 */
QC_ApplicationWindow::QC_ApplicationWindow() {
#ifdef _WINDOWS
    qt_ntfs_permission_lookup++; // turn checking on
#endif
    setWindowIcon(QIcon(QC_APP_ICON));

    LC_ApplicationWindowInitializer initializer(this);
    initializer.initApplication();

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // Re-apply icon styling defaults when the OS color scheme flips so the
    // toolbar icons don't go invisible on a newly-dark palette. Stored user
    // overrides are preserved because loadColor() returns the stored value
    // when present and falls back to the (now theme-aware) default only
    // when the key is absent.
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, [this](Qt::ColorScheme) {
                LC_IconColorsOptions opts;
                opts.loadSettings();
                opts.applyOptions();
                fireIconsRefresh();
            });
#endif

    // Re-paint toolbars when the OS-level primary screen changes (e.g. the
    // user swaps which monitor is primary while LibreCAD is running). The
    // canvas's own m_isHiDpi state is computed once at LC_GraphicViewRenderer
    // construction and currently does NOT re-evaluate here — see the
    // // fixme - sand comment at lc_graphicviewrenderer.cpp:43. Tracking that
    // through to the per-MDI-window renderer is follow-up work documented in
    // Task D of the plan; this connect at least refreshes icons and any
    // listener wired to iconsRefreshed().
    connect(qApp, &QGuiApplication::primaryScreenChanged,
            this, [this](QScreen*) { fireIconsRefresh(); });
}

/**
 * Destructor.
 */
QC_ApplicationWindow::~QC_ApplicationWindow() {
    RS_DEBUG->print("QC_ApplicationWindow::~QC_ApplicationWindow");
    // Destroying an MDI child can activate another child. The singleton may
    // already be reset, so no activation callback may run during teardown.
    if (m_mdiAreaCAD) disconnect(m_mdiAreaCAD, nullptr, this, nullptr);
    cancelPendingImports();

    // Quitting closes every drawing through doClose(), and the windows' deferred
    // deletes run as the event loop ends. Should a window be left, destroy it
    // (and its drawing) now, detached from the widgets and while the action
    // context and dialog factory it uses still exist: as a child widget it would
    // be destroyed after them.
    setupWidgetsByWindow(nullptr);
    m_actionHandler->setDocumentAndView(nullptr, nullptr);
    QList<QPointer<QC_MDIWindow>> leftWindows;
    for (QMdiSubWindow* subWindow : m_mdiAreaCAD->subWindowList()) {
        auto* w = qobject_cast<QC_MDIWindow*>(subWindow);
        if (w != nullptr) {
            // the views' signals must not reach this half-destroyed window
            w->getGraphicView()->disconnect(this);
            leftWindows.append(w);
        }
    }
    for (const QPointer<QC_MDIWindow>& w : std::as_const(leftWindows)) {
        // null if its parent window already destroyed it
        delete w.data();
    }
    m_windowList.clear();

#ifdef _WINDOWS
    qt_ntfs_permission_lookup--; // turn it off again
#endif

    delete m_dialogFactory;
    delete m_actionContext;
}

void QC_ApplicationWindow::initializeDockLayout() {
    if (m_dockLayoutInitialized) return;
    m_dockLayoutInitialized = true;
    m_defaultDockSizing = true;
    for (Qt::DockWidgetArea area : {Qt::LeftDockWidgetArea, Qt::RightDockWidgetArea,
                                     Qt::TopDockWidgetArea, Qt::BottomDockWidgetArea}) {
        m_requestedDockAreas.insert(int(area), true);
    }
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        const QString name = dock->objectName();
        if (name.isEmpty()) continue;
        m_factoryDockVisibility.insert(name, !dock->isHidden());
        m_requestedDockVisibility.insert(name, !dock->isHidden());
        dock->installEventFilter(this);
        connect(dock->toggleViewAction(), &QAction::triggered, this, [this, dock](bool checked) {
            if (m_dockLayoutApplying) return;
            m_requestedDockVisibility[dock->objectName()] = checked;
            if (checked) requestDockVisible(dock);
            else {
                if (m_priorityDockName == dock->objectName()) m_priorityDockName.clear();
                scheduleDockFit();
            }
        });
        connect(dock, &QDockWidget::visibilityChanged, this,
                [this](bool) { scheduleDockFit(); });
        connect(dock, &QDockWidget::dockLocationChanged, this,
                [this, dock](Qt::DockWidgetArea area) {
                    if (!m_dockLayoutApplying && !m_dockFitRunning && !dock->isHidden()
                        && area != Qt::NoDockWidgetArea) {
                        m_requestedDockAreas[int(area)] = true;
                        // Give a drop the same priority as an explicit show request.
                        m_priorityDockName = dock->objectName();
                    }
                    scheduleDockFit();
                });
        connect(dock, &QDockWidget::topLevelChanged, this, [this, dock](bool floating) {
            if (floating) {
                if (!m_dockLayoutApplying && !m_dockFitRunning) m_floatingDocksRequested = true;
                QTimer::singleShot(0, dock, [this, dock] {
                    if (QWindow* handle = dock->windowHandle();
                        handle && !handle->property("_lc_screen_watched").toBool()) {
                        handle->setProperty("_lc_screen_watched", true);
                        connect(handle, &QWindow::screenChanged, this,
                                [this](QScreen*) { scheduleDockFit(); });
                    }
                    scheduleDockFit();
                });
            }
            scheduleDockFit();
        });
    }
    for (QToolBar* toolbar : findChildren<QToolBar*>()) toolbar->installEventFilter(this);
    if (statusBar()) statusBar()->installEventFilter(this);
    if (menuBar()) menuBar()->installEventFilter(this);
    m_mdiAreaCAD->installEventFilter(this);
    connect(this, &QMainWindow::tabifiedDockWidgetActivated, this, [this](QDockWidget* dock) {
        if (dock && !m_dockLayoutApplying && !m_dockFitRunning)
            m_selectedTabs.insert(dockGroupKey(dock), dock->objectName());
    });
    updateDockAreaActions();
}

void QC_ApplicationWindow::prepareWindowForShow() {
    // Let the fitter resolve child minimums instead of preventing native resizing.
    if (layout()) layout()->setSizeConstraint(QLayout::SetNoConstraint);
    setMinimumSize(0, 0);
    if (m_mdiAreaCAD) m_mdiAreaCAD->setMinimumSize(0, 0);
    QScreen* screen = QGuiApplication::screenAt(frameGeometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) reflowBottomToolbars(screen->availableGeometry().width() - 48);
    clampWindowToScreen(this);
}

QMap<QString, bool> QC_ApplicationWindow::requestedDockVisibility() const {
    return m_requestedDockVisibility;
}

QVariantMap QC_ApplicationWindow::dockAreaSizes() const { return m_dockAreaSizes; }
void QC_ApplicationWindow::setDockAreaSizes(const QVariantMap& sizes) { m_dockAreaSizes = sizes; }

bool QC_ApplicationWindow::dockAreaRequested(Qt::DockWidgetArea area) const {
    return m_requestedDockAreas.value(int(area), true);
}

bool QC_ApplicationWindow::floatingDocksRequested() const {
    return m_floatingDocksRequested;
}

void QC_ApplicationWindow::restoreDockLayout(const QMap<QString, bool>& requested,
                                              bool hasRequested, const QHash<int, bool>& areas,
                                              const QByteArray& state) {
    QScopedValueRollback<bool> guard(m_dockLayoutApplying, true);
    m_autoCollapsedGroups.clear();
    m_collapsedSelectedTabs.clear();
    m_collapsedGroupMembers.clear();
    m_collapsedMemberKey.clear();
    m_collapsedPressure.clear();
    m_fittedDockState.clear();
    m_autoToolbarBreaks.clear();
    m_selectedTabs.clear();
    m_priorityDockName.clear();
    m_requestedDockVisibility.clear();
    const bool stateRestored = !state.isEmpty() && restoreState(state);
    m_defaultDockSizing = !stateRestored;
    m_defaultDockSizingWindow = QSize();
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        const QString name = dock->objectName();
        if (name.isEmpty()) continue;
        const bool factoryDefault = m_factoryDockVisibility.value(name, !dock->isHidden());
        const auto area = dock->isFloating() ? Qt::NoDockWidgetArea : dockWidgetArea(dock);
        const bool visible = hasRequested ? requested.value(name, factoryDefault)
                           : stateRestored && areas.value(int(area), true) ? !dock->isHidden() : factoryDefault;
        m_requestedDockVisibility.insert(name, visible);
    }
    for (auto it = areas.cbegin(); it != areas.cend(); ++it) {
        m_requestedDockAreas.insert(it.key(), it.value());
    }
    m_floatingDocksRequested = areas.value(int(Qt::NoDockWidgetArea), true);
    applyRequestedDockVisibility();
    updateDockAreaActions();
    scheduleDockFit();
}

void QC_ApplicationWindow::setDockAreaRequested(Qt::DockWidgetArea area, bool state) {
    const QString areaKey = QString::number(int(area));
    if (!state && dockAreaRequested(area) && !m_dockAreaSizes.contains(areaKey)) {
        QVariantMap sizes;
        for (QDockWidget* dock : findChildren<QDockWidget*>()) {
            if (!dock->isFloating() && dockWidgetArea(dock) == area && !dock->isHidden()
                && rect().intersects(dock->geometry()) && !dock->objectName().isEmpty())
                sizes.insert(dock->objectName(), QVariantList{dock->width(), dock->height()});
        }
        if (!sizes.isEmpty()) {
            m_dockAreaSizes.insert(areaKey, sizes);
            m_dockAreaSizes.insert("window:" + areaKey, QVariantList{width(), height()});
        }
    }
    m_requestedDockAreas[int(area)] = state;
    if (!state && !m_priorityDockName.isEmpty()) {
        if (QDockWidget* priority = findChild<QDockWidget*>(m_priorityDockName);
            priority && dockWidgetArea(priority) == area) m_priorityDockName.clear();
    }
    if (state) {
        for (QDockWidget* dock : findChildren<QDockWidget*>()) {
            if (!dock->isFloating() && dockWidgetArea(dock) == area) {
                restoreCollapsedGroup(dockGroupKey(dock));
                if (m_requestedDockVisibility.value(dock->objectName(), false))
                    m_priorityDockName = dock->objectName();
            }
        }
    }
    applyRequestedDockVisibility();
    if (state) {
        const QVariantMap sizes = m_dockAreaSizes.value(areaKey).toMap();
        for (auto it = sizes.cbegin(); it != sizes.cend(); ++it) {
            QDockWidget* dock = findChild<QDockWidget*>(it.key());
            if (dock && !dock->isFloating() && dockWidgetArea(dock) == area && !dock->isHidden())
                dock->raise();
        }
    }
    updateDockAreaActions();
    scheduleDockFit();
}

void QC_ApplicationWindow::toggleLeftDockArea(bool state) {
    setDockAreaRequested(Qt::LeftDockWidgetArea, state);
}
void QC_ApplicationWindow::toggleRightDockArea(bool state) {
    setDockAreaRequested(Qt::RightDockWidgetArea, state);
}
void QC_ApplicationWindow::toggleTopDockArea(bool state) {
    setDockAreaRequested(Qt::TopDockWidgetArea, state);
}
void QC_ApplicationWindow::toggleBottomDockArea(bool state) {
    setDockAreaRequested(Qt::BottomDockWidgetArea, state);
}
void QC_ApplicationWindow::toggleFloatingDockwidgets(bool state) {
    m_floatingDocksRequested = state;
    applyRequestedDockVisibility();
    updateDockAreaActions();
    scheduleDockFit();
}

void QC_ApplicationWindow::requestDockVisible(QDockWidget* dock) {
    if (!dock) return;
    m_requestedDockVisibility[dock->objectName()] = true;
    m_priorityDockName = dock->objectName();
    if (dock->isFloating()) m_floatingDocksRequested = true;
    else if (!dockAreaRequested(dockWidgetArea(dock))) {
        setDockAreaRequested(dockWidgetArea(dock), true);
        m_priorityDockName = dock->objectName();
    }
    restoreCollapsedGroup(dockGroupKey(dock));
    applyRequestedDockVisibility();
    dock->raise();
    updateDockAreaActions();
    scheduleDockFit();
}

QString QC_ApplicationWindow::dockGroupKey(QDockWidget* dock) const {
    const QString collapsed = m_collapsedMemberKey.value(dock->objectName());
    if (!collapsed.isEmpty()) return collapsed;
    QStringList names{dock->objectName()};
    if (!dock->isFloating()) {
        for (QDockWidget* peer : tabifiedDockWidgets(dock)) names.append(peer->objectName());
    }
    names.sort();
    return names.join(QLatin1Char('|'));
}

void QC_ApplicationWindow::collapseDockGroup(const QList<QDockWidget*>& docks,
                                              const QString& key, QDockWidget* selected,
                                              Qt::Orientation pressure) {
    QStringList names;
    for (QTabBar* bar : findChildren<QTabBar*>()) {
        QStringList order;
        for (int tab = 0; tab < bar->count(); ++tab) {
            for (QDockWidget* dock : docks) {
                if (bar->tabText(tab) == dock->windowTitle()) order.append(dock->objectName());
            }
        }
        if (order.size() == docks.size() && docks.size() > 1) {
            names = order;
            break;
        }
    }
    for (QDockWidget* dock : docks) {
        if (!names.contains(dock->objectName())) names.append(dock->objectName());
        m_collapsedMemberKey.insert(dock->objectName(), key);
    }
    m_collapsedGroupMembers.insert(key, names);
    m_collapsedPressure.insert(key, pressure);
    // findChild() with an empty name would return any dock
    if (QDockWidget* remembered = m_selectedTabs.contains(key) ? findChild<QDockWidget*>(m_selectedTabs.value(key))
                                                               : nullptr) selected = remembered;
    if (selected) {
        m_collapsedSelectedTabs.insert(key, selected->objectName());
        m_selectedTabs.insert(key, selected->objectName());
    }
    m_autoCollapsedGroups.append(key);
    applyRequestedDockVisibility();
}

void QC_ApplicationWindow::restoreCollapsedGroup(const QString& key) {
    if (!m_autoCollapsedGroups.contains(key)) return;
    QScopedValueRollback<bool> guard(m_dockLayoutApplying, true);
    const QStringList members = m_collapsedGroupMembers.take(key);
    const QString selected = m_collapsedSelectedTabs.take(key);
    m_autoCollapsedGroups.removeAll(key);
    m_collapsedPressure.remove(key);
    for (const QString& name : members) m_collapsedMemberKey.remove(name);
    applyRequestedDockVisibility();
    QDockWidget* first = nullptr;
    for (const QString& name : members) {
        QDockWidget* dock = findChild<QDockWidget*>(name);
        if (!dock || dock->isFloating()) continue;
        if (!first) first = dock;
        else tabifyDockWidget(first, dock);
    }
    applyRequestedDockVisibility();
    if (QDockWidget* dock = findChild<QDockWidget*>(selected)) dock->raise();
}

QByteArray QC_ApplicationWindow::dockLayoutStateForSaving() {
    if (m_autoCollapsedGroups.isEmpty() && m_autoToolbarBreaks.isEmpty()) return saveState();
    QScopedValueRollback<bool> guard(m_dockLayoutApplying, true);
    QScopedValueRollback<bool> fitting(m_dockFitRunning, true);
    const QRect effectiveGeometry = geometry();
    const auto options = dockOptions();
    setDockOptions(options & ~QMainWindow::AnimatedDocks);
    const bool updates = updatesEnabled();
    setUpdatesEnabled(false);
    const QByteArray effective = saveState();
    const QStringList collapsed = m_autoCollapsedGroups;
    const auto members = m_collapsedGroupMembers;
    const auto memberKeys = m_collapsedMemberKey;
    const auto selected = m_collapsedSelectedTabs;
    const auto selectedTabs = m_selectedTabs;
    const auto pressure = m_collapsedPressure;
    const auto toolbarBreaks = m_autoToolbarBreaks;
    for (const QString& key : collapsed) restoreCollapsedGroup(key);
    for (const QString& name : toolbarBreaks) {
        if (QToolBar* toolbar = findChild<QToolBar*>(name)) removeToolBarBreak(toolbar);
    }
    m_autoToolbarBreaks.clear();
    const QByteArray requested = saveState();
    restoreState(effective);
    m_autoCollapsedGroups = collapsed;
    m_collapsedGroupMembers = members;
    m_collapsedMemberKey = memberKeys;
    m_collapsedSelectedTabs = selected;
    m_selectedTabs = selectedTabs;
    m_collapsedPressure = pressure;
    m_autoToolbarBreaks = toolbarBreaks;
    applyRequestedDockVisibility();
    if (layout()) layout()->activate();
    if (!isMaximized() && !isFullScreen()) setGeometry(effectiveGeometry);
    updateDockAreaActions();
    setDockOptions(options);
    setUpdatesEnabled(updates);
    return requested;
}

void QC_ApplicationWindow::applyRequestedDockVisibility() {
    QScopedValueRollback<bool> guard(m_dockLayoutApplying, true);
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        if (dock->objectName().isEmpty()) continue;
        const bool areaEnabled = dock->isFloating() ? m_floatingDocksRequested
            : dockAreaRequested(dockWidgetArea(dock));
        const bool visible = m_requestedDockVisibility.value(
            dock->objectName(), m_factoryDockVisibility.value(dock->objectName(), true))
            && areaEnabled && !m_autoCollapsedGroups.contains(dockGroupKey(dock));
        dock->setVisible(visible);
    }
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        if (!dock->isHidden() && m_selectedTabs.value(dockGroupKey(dock)) == dock->objectName())
            dock->raise();
    }
}

void QC_ApplicationWindow::updateDockAreaActions() {
    const auto setChecked = [](QAction* action, bool checked) {
        if (!action) return;
        const QSignalBlocker blocker(action);
        action->setChecked(checked);
    };
    const auto anyShown = [this](Qt::DockWidgetArea area) {
        for (QDockWidget* dock : findChildren<QDockWidget*>()) {
            if (!dock->isFloating() && dockWidgetArea(dock) == area && !dock->isHidden()) return true;
        }
        return false;
    };
    setChecked(m_dockAreasToggleActions.left, anyShown(Qt::LeftDockWidgetArea));
    setChecked(m_dockAreasToggleActions.right, anyShown(Qt::RightDockWidgetArea));
    setChecked(m_dockAreasToggleActions.top, anyShown(Qt::TopDockWidgetArea));
    setChecked(m_dockAreasToggleActions.bottom, anyShown(Qt::BottomDockWidgetArea));
    bool floatingShown = false;
    for (QDockWidget* dock : findChildren<QDockWidget*>())
        floatingShown |= dock->isFloating() && !dock->isHidden();
    setChecked(m_dockAreasToggleActions.floating, floatingShown);
}

void QC_ApplicationWindow::clampWindowToScreen(QWidget* window) {
    if (!window || window->isMaximized() || window->isFullScreen()) return;
    const auto screens = QGuiApplication::screens();
    if (screens.isEmpty()) return;
    const QRect frame = window->frameGeometry();
    QScreen* target = nullptr;
    if (window->isVisible() && window->windowHandle()) target = window->windowHandle()->screen();
    if (!target) target = QGuiApplication::screenAt(frame.center());
    if (!target) {
        int bestIntersection = 0;
        for (QScreen* screen : screens) {
            const QRect intersection = frame.intersected(screen->geometry());
            const int area = intersection.width() * intersection.height();
            if (area > bestIntersection) {
                bestIntersection = area;
                target = screen;
            }
        }
    }
    if (!target) target = QGuiApplication::primaryScreen();
    if (!target) return;

    const QRect available = target->availableGeometry();
    if (available.contains(frame)) return;
    const QSize margins = frame.size() - window->size();
    const QPoint inset = window->geometry().topLeft() - frame.topLeft();
    QRect bounded(frame.topLeft(), frame.size().boundedTo(available.size()));
    if (bounded.right() > available.right()) bounded.moveRight(available.right());
    if (bounded.bottom() > available.bottom()) bounded.moveBottom(available.bottom());
    if (bounded.left() < available.left()) bounded.moveLeft(available.left());
    if (bounded.top() < available.top()) bounded.moveTop(available.top());
    const QSize client(qMax(1, bounded.width() - margins.width()),
                       qMax(1, bounded.height() - margins.height()));
    window->setGeometry(QRect(bounded.topLeft() + inset, client));
}

void QC_ApplicationWindow::reflowBottomToolbars(int availableWidth) {
    for (const QString& name : std::as_const(m_autoToolbarBreaks)) {
        if (QToolBar* toolbar = findChild<QToolBar*>(name);
            toolbar && toolBarArea(toolbar) == Qt::BottomToolBarArea) removeToolBarBreak(toolbar);
    }
    m_autoToolbarBreaks.clear();
    if (!layout()) return;
    QList<QToolBar*> toolbars;
    // Layout items follow the user order even before widget geometry updates.
    const int itemCount = layout()->count();
    for (int i = 0; i < itemCount; ++i) {
        auto* item = layout()->itemAt(i);
        auto* toolbar = item ? qobject_cast<QToolBar*>(item->widget()) : nullptr;
        if (toolbar && !toolbar->isHidden() && !toolbar->isFloating()
            && toolBarArea(toolbar) == Qt::BottomToolBarArea) toolbars.append(toolbar);
    }
    int rowWidth = 0;
    const int budget = qMax(1, availableWidth);
    for (QToolBar* toolbar : std::as_const(toolbars)) {
        if (toolBarBreak(toolbar)) rowWidth = 0;
        const int width = toolbar->minimumSizeHint().width();
        if (rowWidth > 0 && rowWidth + width > budget) {
            insertToolBarBreak(toolbar);
            m_autoToolbarBreaks.insert(toolbar->objectName());
            rowWidth = 0;
        }
        rowWidth += width;
    }
}

void QC_ApplicationWindow::scheduleDockFit() {
    if (m_dockFitPending || m_dockFitRunning || !isVisible()) return;
    m_dockFitPending = true;
    QTimer::singleShot(0, this, &QC_ApplicationWindow::fitDocksToWindow);
}

void QC_ApplicationWindow::fitDocksToWindow() {
    // Qt reserves a temporary gap while dragging. Keep one fit pending since
    // releasing a floating dock need not emit another location change.
    if (qobject_cast<QDockWidget*>(QWidget::mouseGrabber())) {
        QTimer::singleShot(100, this, &QC_ApplicationWindow::fitDocksToWindow);
        return;
    }
    m_dockFitPending = false;
    if (m_dockFitRunning || !isVisible() || isMinimized() || !m_mdiAreaCAD) return;
    QScopedValueRollback<bool> running(m_dockFitRunning, true);
    QScreen* screen = windowHandle() ? windowHandle()->screen() : nullptr;
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const auto options = dockOptions();
    setDockOptions(options & ~QMainWindow::AnimatedDocks);
    const auto activateLayout = [this] {
        if (layout()) {
            layout()->invalidate();
            layout()->activate();
        }
        if (centralWidget()->layout()) centralWidget()->layout()->activate();
    };
    const auto restoreLayout = [this, &activateLayout](const QByteArray& state, const QRect& rect) {
        QScopedValueRollback<bool> applying(m_dockLayoutApplying, true);
        restoreState(state);
        applyRequestedDockVisibility();
        activateLayout();
        if (!isMaximized() && !isFullScreen()) setGeometry(rect);
        activateLayout();
    };
    const QSize available = (isFullScreen() ? screen->geometry() : screen->availableGeometry()).size();
    if (available != m_fittedDockScreen) m_priorityDockName.clear();
    const QString priorityName = m_priorityDockName;
    reflowBottomToolbars(qMin(width(), available.width()) - 48);
    clampWindowToScreen(this);
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        if (dock->isFloating() && dock->isVisible()) clampWindowToScreen(dock);
    }
    activateLayout();
    if (m_defaultDockSizing) {
        // Follow the window (e.g. a maximize the window manager applies late) until anything else sizes the docks.
        if (size() == m_defaultDockSizingWindow) {
            if (saveState() != m_fittedDockState) m_defaultDockSizing = false;
        } else {
            applyDefaultDockSizes();
            activateLayout();
        }
    } else if (m_fittedDockState.isEmpty() && 5 * (width() - centralWidget()->geometry().right() - 1) > 2 * width()) {
        // A restored layout with right docks over 40% of the window, as earlier builds saved them
        applyDefaultDockSizes();
        activateLayout();
    }

    const QSize floor(qMin(480, qMax(200, width() - 100)),
                      qMin(320, qMax(160, height() - 100)));
    const auto windowSize = [this] {
        return isMaximized() || isFullScreen() ? size() : frameGeometry().size();
    };
    const auto violation = [this, &floor, &available, &windowSize] {
        const QSize minimum = layout() ? layout()->minimumSize() : QSize(0, 0);
        return QSize(qMax(0, windowSize().width() - available.width())
                         + qMax(0, minimum.width() - width())
                         + qMax(0, floor.width() - m_mdiAreaCAD->width()),
                     qMax(0, windowSize().height() - available.height())
                         + qMax(0, minimum.height() - height())
                         + qMax(0, floor.height() - m_mdiAreaCAD->height()));
    };

    struct Group { QString key; QList<QDockWidget*> docks; int priority; };
    QList<Group> groups;
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        if (dock->isFloating() || dock->objectName().isEmpty()) continue;
        const QString key = dockGroupKey(dock);
        if (std::any_of(groups.cbegin(), groups.cend(), [&](const Group& g) { return g.key == key; })) continue;
        QList<QDockWidget*> members{dock};
        if (m_collapsedGroupMembers.contains(key)) {
            members.clear();
            for (const QString& name : m_collapsedGroupMembers.value(key)) {
                if (QDockWidget* member = findChild<QDockWidget*>(name)) members.append(member);
            }
        } else members.append(tabifiedDockWidgets(dock));
        int priority = dockWidgetArea(dock) == Qt::RightDockWidgetArea ? 0 : 20;
        const auto holds = [&members](const char* name) {
            return std::any_of(members.cbegin(), members.cend(), [name](QDockWidget* member) {
                return member->objectName() == QLatin1String(name);
            });
        };
        // The Layer List outlasts the Command Line, which outlasts the other docks
        if (holds("layer_dockwidget")) priority += 31;
        else if (holds("command_dockwidget")) priority += 30;
        groups.append({key, members, priority});
    }
    std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
        return a.priority == b.priority ? a.key < b.key : a.priority < b.priority;
    });

    const bool capacityChanged = saveState() != m_fittedDockState
        || m_mdiAreaCAD->size() != m_fittedDockCanvas || available != m_fittedDockScreen;
    const QStringList collapsed = m_autoCollapsedGroups;
    for (auto it = collapsed.crbegin(); capacityChanged && it != collapsed.crend(); ++it) {
        const QString key = *it;
        const QStringList names = m_collapsedGroupMembers.value(key);
        const QString selected = m_collapsedSelectedTabs.value(key);
        const auto pressure = m_collapsedPressure.value(key, Qt::Horizontal);
        const QByteArray state = saveState();
        const QRect rect = geometry();
        restoreCollapsedGroup(key);
        activateLayout();
        if (m_defaultDockSizing) {
            applyDefaultDockSizes();
            activateLayout();
        }
        if (violation() != QSize(0, 0)
            || (!isMaximized() && !isFullScreen() && size() != rect.size())
            || m_mdiAreaCAD->width() < floor.width() + (pressure == Qt::Horizontal ? 24 : 0)
            || m_mdiAreaCAD->height() < floor.height() + (pressure == Qt::Vertical ? 24 : 0)) {
            QList<QDockWidget*> docks;
            for (const QString& name : names) {
                if (QDockWidget* dock = findChild<QDockWidget*>(name)) docks.append(dock);
            }
            collapseDockGroup(docks, key, findChild<QDockWidget*>(selected), pressure);
            restoreLayout(state, rect);
        }
    }

    // resizeDocks sizes the whole group, while the active dock excludes the tab bar.
    const auto sizeWithTabs = [this](QDockWidget* active, QSize size) {
        const QRect dockRect(active->mapTo(this, QPoint()), active->size());
        for (QTabBar* bar : findChildren<QTabBar*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (!bar->isVisible() || bar->count() < 2) continue;
            const QRect barRect(bar->mapTo(this, QPoint()), bar->size());
            const bool horizontalOverlap = barRect.left() <= dockRect.right()
                && barRect.right() >= dockRect.left();
            const bool verticalOverlap = barRect.top() <= dockRect.bottom()
                && barRect.bottom() >= dockRect.top();
            if (horizontalOverlap && (qAbs(barRect.top() - dockRect.bottom() - 1) <= 1
                                      || qAbs(dockRect.top() - barRect.bottom() - 1) <= 1)) {
                size.rheight() += barRect.height();
                break;
            }
            if (verticalOverlap && (qAbs(barRect.left() - dockRect.right() - 1) <= 1
                                    || qAbs(dockRect.left() - barRect.right() - 1) <= 1)) {
                size.rwidth() += barRect.width();
                break;
            }
        }
        return size;
    };

    // Keep the snapshot while a smaller window or a collapsed group prevents restoration.
    QStringList eligibleAreas;
    for (auto it = m_dockAreaSizes.cbegin(); it != m_dockAreaSizes.cend(); ++it) {
        bool isArea = false;
        const auto area = Qt::DockWidgetArea(it.key().toInt(&isArea));
        if (!isArea || !dockAreaRequested(area)) continue;
        const QVariantList savedWindow = m_dockAreaSizes.value("window:" + it.key()).toList();
        if (savedWindow.size() == 2
            && (width() < savedWindow[0].toInt() || height() < savedWindow[1].toInt())) continue;
        QList<QDockWidget*> docks;
        QList<int> widths, heights;
        QSet<QString> groups;
        const QVariantMap sizes = it.value().toMap();
        for (auto entry = sizes.cbegin(); entry != sizes.cend(); ++entry) {
            QDockWidget* dock = findChild<QDockWidget*>(entry.key());
            const QVariantList size = entry.value().toList();
            if (!dock || dock->isFloating() || dockWidgetArea(dock) != area
                || size.size() != 2 || size[0].toInt() <= 0 || size[1].toInt() <= 0) continue;
            const QString group = dockGroupKey(dock);
            if (groups.contains(group)) continue;
            QDockWidget* active = currentTab(dock);
            if (active->isHidden() || !rect().intersects(active->geometry())) continue;
            groups.insert(group);
            docks.append(active);
            const QSize target = sizeWithTabs(active, QSize(size[0].toInt(), size[1].toInt()));
            widths.append(target.width());
            heights.append(target.height());
        }
        if (!docks.isEmpty()) {
            resizeDocks(docks, widths, Qt::Horizontal);
            resizeDocks(docks, heights, Qt::Vertical);
            activateLayout();
        }
        eligibleAreas.append(it.key());
    }

    const auto protectedGroup = [&priorityName](const Group& group) {
        return std::any_of(group.docks.cbegin(), group.docks.cend(), [&priorityName](QDockWidget* dock) {
            return dock->objectName() == priorityName;
        });
    };
    const auto shownDock = [this](const Group& group) -> QDockWidget* {
        for (QDockWidget* dock : group.docks) {
            if (dock->isVisible()) return currentTab(dock);
        }
        return nullptr;
    };

    // Reclaim just the missing canvas space before hiding a group. Qt enforces
    // the minimum size of the dock and its tabbed peers.
    for (const Group& group : std::as_const(groups)) {
        const QSize missing = floor - m_mdiAreaCAD->size();
        if (missing.width() <= 0 && missing.height() <= 0) break;
        auto* dock = shownDock(group);
        if (!dock || !rect().intersects(dock->geometry())) continue;
        const auto area = dockWidgetArea(dock);
        if (area == Qt::NoDockWidgetArea) continue;
        const bool side = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
        const int shortage = side ? missing.width() : missing.height();
        if (shortage <= 0) continue;
        const QSize size = sizeWithTabs(dock, dock->size());
        const int target = (side ? size.width() : size.height()) - shortage;
        resizeDocks({dock}, {qMax(1, target)}, side ? Qt::Horizontal : Qt::Vertical);
        activateLayout();
    }

    const auto previousCollapsedCount = m_autoCollapsedGroups.size();
    QSet<QString> tried;
    bool protectRequestedDock = true;
    while (violation() != QSize(0, 0)) {
        const Group* candidate = nullptr;
        for (const Group& group : std::as_const(groups)) {
            if (tried.contains(group.key) || m_autoCollapsedGroups.contains(group.key)
                || (protectRequestedDock && protectedGroup(group)) || !shownDock(group)) continue;
            candidate = &group;
            break;
        }
        if (!candidate) {
            const QSize required = layout() ? layout()->minimumSize() + windowSize() - size() : windowSize();
            if (protectRequestedDock && !priorityName.isEmpty()
                && (windowSize().width() > available.width() || windowSize().height() > available.height()
                    || required.width() > available.width() || required.height() > available.height())) {
                protectRequestedDock = false;
                tried.clear();
                continue;
            }
            break;
        }
        const QByteArray state = saveState();
        const QRect rect = geometry();
        const QSize before = violation();
        const auto pressure = before.height() > 0 ? Qt::Vertical : Qt::Horizontal;
        QStringList trial;
        const auto collapse = [this, &trial, &tried, &activateLayout, &shownDock, pressure](const Group& group) {
            collapseDockGroup(group.docks, group.key, shownDock(group), pressure);
            trial.append(group.key);
            tried.insert(group.key);
            activateLayout();
            clampWindowToScreen(this);
            activateLayout();
        };
        const auto improves = [&before, &violation] {
            const QSize after = violation();
            return after.width() <= before.width() && after.height() <= before.height() && after != before;
        };
        collapse(*candidate);
        const auto area = dockWidgetArea(candidate->docks.first());
        // Split groups can share a column/row: try reclaiming it together.
        if (!improves() && ((before.width() > 0
                            && (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea))
                           || (before.height() > 0
                               && (area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea)))) {
            for (const Group& group : std::as_const(groups)) {
                if (group.docks.isEmpty() || dockWidgetArea(group.docks.first()) != area
                    || tried.contains(group.key) || m_autoCollapsedGroups.contains(group.key)
                    || (protectRequestedDock && protectedGroup(group)) || !shownDock(group)) continue;
                collapse(group);
                if (improves()) break;
            }
        }
        if (improves()) {
            for (const QString& key : trial)
                m_collapsedPressure[key] = violation().width() < before.width() ? Qt::Horizontal : Qt::Vertical;
        } else {
            for (const QString& key : trial) restoreCollapsedGroup(key);
            restoreLayout(state, rect);
        }
    }
    clampWindowToScreen(this);
    activateLayout();
    for (const QString& areaKey : std::as_const(eligibleAreas)) {
        const auto area = Qt::DockWidgetArea(areaKey.toInt());
        const QVariantList savedWindow = m_dockAreaSizes.value("window:" + areaKey).toList();
        const QVariantMap sizes = m_dockAreaSizes.value(areaKey).toMap();
        bool restored = true;
        for (auto it = sizes.cbegin(); it != sizes.cend(); ++it) {
            QDockWidget* dock = findChild<QDockWidget*>(it.key());
            const QVariantList target = it.value().toList();
            if (!dock || dock->isFloating() || dockWidgetArea(dock) != area
                || target.size() != 2 || target[0].toInt() <= 0 || target[1].toInt() <= 0) continue;
            dock = currentTab(dock);
            if (dock->isHidden() || !rect().intersects(dock->geometry())) {
                restored = false;
                continue;
            }
            // Split groups stretch along their area's long axis as the window grows.
            const bool compareWidth = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea
                || savedWindow.size() != 2 || width() == savedWindow[0].toInt();
            const bool compareHeight = area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea
                || savedWindow.size() != 2 || height() == savedWindow[1].toInt();
            if ((compareWidth && qAbs(dock->width() - target[0].toInt()) > 2)
                || (compareHeight && qAbs(dock->height() - target[1].toInt()) > 2)) restored = false;
        }
        if (restored) {
            m_dockAreaSizes.remove(areaKey);
            m_dockAreaSizes.remove("window:" + areaKey);
        }
    }
    if (m_autoCollapsedGroups.size() > previousCollapsedCount
        && statusBar()->isVisible() && statusBar()->currentMessage().isEmpty())
        statusBar()->showMessage(tr("Reopen hidden panels from the Workspace menu."), 5000);
    updateDockAreaActions();
    setDockOptions(options);
    m_fittedDockState = saveState();
    m_fittedDockCanvas = m_mdiAreaCAD->size();
    m_fittedDockScreen = available;
    if (m_defaultDockSizing) m_defaultDockSizingWindow = size();
}

// The current tab of the dock's tab group: the other tabs are visible too, but parked outside the window
QDockWidget* QC_ApplicationWindow::currentTab(QDockWidget* dock) const {
    const QList<QDockWidget*> peers = dock->isFloating() ? QList<QDockWidget*>() : tabifiedDockWidgets(dock);
    for (QTabBar* bar : findChildren<QTabBar*>(QString(), Qt::FindDirectChildrenOnly)) {
        bool groupBar = false;
        for (int tab = 0; tab < bar->count(); ++tab) groupBar |= bar->tabText(tab) == dock->windowTitle();
        if (bar->isHidden() || !groupBar) continue;
        for (QDockWidget* peer : peers) {
            if (peer->windowTitle() == bar->tabText(bar->currentIndex())) return peer;
        }
        break;
    }
    if (peers.isEmpty() && !dock->isFloating()) {
        // Qt drops hidden docks from their tab group, but we retain the last group membership.
        for (auto it = m_selectedTabs.cbegin(); it != m_selectedTabs.cend(); ++it) {
            const QStringList members = it.key().split(QLatin1Char('|'));
            if (!members.contains(dock->objectName())) continue;
            const auto eligible = [this, dock](QDockWidget* candidate) {
                return candidate && candidate != dock && !candidate->isHidden() && !candidate->isFloating()
                    && dockWidgetArea(candidate) == dockWidgetArea(dock);
            };
            if (QDockWidget* selected = findChild<QDockWidget*>(it.value()); eligible(selected)) return selected;
            for (const QString& name : members) {
                if (QDockWidget* candidate = findChild<QDockWidget*>(name); eligible(candidate)) return candidate;
            }
        }
    }
    return dock;
}

void QC_ApplicationWindow::applyDefaultDockSizes() {
    // About a fifth of the window for the right docks (their minimum widths may need more),
    // and a short Command Line below them
    auto* command = findChild<QDockWidget*>("command_dockwidget");
    for (QDockWidget* dock : findChildren<QDockWidget*>()) {
        if (dock != command && !dock->isHidden() && !dock->isFloating()
            && dockWidgetArea(dock) == Qt::RightDockWidgetArea) {
            resizeDocks({dock}, {qMin(320, width() / 5)}, Qt::Horizontal);
            break;
        }
    }
    if (command && !command->isHidden() && !command->isFloating() && tabifiedDockWidgets(command).isEmpty())
        resizeDocks({command}, {140}, Qt::Vertical);
}

void QC_ApplicationWindow::checkForNewVersion() const {
    m_releaseChecker->checkForNewVersion();
}

void QC_ApplicationWindow::forceCheckForNewVersion() const {
    m_releaseChecker->checkForNewVersion(true);
}

void QC_ApplicationWindow::onNewVersionAvailable() const {
    m_dlgHelpr->showNewVersionAvailableDialog(m_releaseChecker.get());
}

// fixme - should it be there or in persistence?
void QC_ApplicationWindow::startAutoSaveTimer(const bool startAutoBackup) {
    if (startAutoBackup) {
        if (m_autosaveTimer == nullptr) {
            m_autosaveTimer = std::make_unique<QTimer>(this);
            m_autosaveTimer->setObjectName("autosave");
            connect(m_autosaveTimer.get(), &QTimer::timeout, this, &QC_ApplicationWindow::autoSaveCurrentDrawing);
        }
        if (!m_autosaveTimer->isActive()) {
            // autosaving has been turned on. Make a backup immediately
            LC_GROUP_GUARD("Defaults");
            {
                LC_SET("AutoBackupDocument", 1);
                autoSaveCurrentDrawing();
                const int ms = 60000 * LC_GET_INT("AutoSaveTime", 5);
                m_autosaveTimer->start(ms);
            }
        }
    }
    else {
        if (m_autosaveTimer != nullptr) {
            m_autosaveTimer.reset();
        }
    }
}

void QC_ApplicationWindow::tryShowRelativeInput(RS2::RelativePointParam paramType) const {
    RS_ActionInterface* currentAction = m_actionContext->getCurrentAction();
    if (currentAction != nullptr) {
        currentAction->tryShowRelativeInput(paramType);
    }
}

/**
 * @brief QC_ApplicationWindow::getAppWindow() accessor for the application window singleton instance
 * @return QC_ApplicationWindow* the application window instance
 */
std::unique_ptr<QC_ApplicationWindow>& QC_ApplicationWindow::getAppWindow() {
    static auto instance = std::unique_ptr < QC_ApplicationWindow > (new QC_ApplicationWindow);
    // singleton could be reset: cannot be called after reseting
    Q_ASSERT(instance != nullptr);
    return instance;
}

void QC_ApplicationWindow::setupMDIWindowTitleByFile(QC_MDIWindow* w, const QString& drawingFileFullPath, const bool draftMode,
                                                     const bool forPreview) {
    const QString fileName = getFileNameFromFullPath(drawingFileFullPath);
    QString baseName;
    if (forPreview) {
        baseName = tr("Print preview for %1").arg(fileName);
    }
    else {
        baseName = fileName;
    }
    setupMDIWindowTitleByName(w, baseName, draftMode);
}

void QC_ApplicationWindow::setupMDIWindowTitleByName(QC_MDIWindow* w, const QString& baseTitleString, const bool draftMode) {
    if (draftMode) {
        const QString title = baseTitleString + "[*]" + " [" + tr("Draft Mode") + "]";
        w->setWindowTitle(title);
    }
    else {
        const auto title = baseTitleString + "[*]";
        w->setWindowTitle(title);
    }
}

/**
 * Force-Save(as) the content of the sub window.  Retry on failure.
 * @return true success (or window was not modified)
 * @return false user cancelled (or window was null)
 */
bool QC_ApplicationWindow::doSave(QC_MDIWindow* w, const bool forceSaveAs) {
    if (w == nullptr) {
        return false;
    }
    if (w->isModified() || forceSaveAs) {
        QString drawingFileFullPath = w->getFileName();
        if (drawingFileFullPath.isEmpty()) {
            doActivate(w); // show the user the drawing for save as
        }
        QString msg;
        bool cancelled = false;
        const bool saved = forceSaveAs ? w->saveDocumentAs(cancelled) : w->saveDocument(cancelled);
        if (saved) {
            if (cancelled) {
                showStatusMessage(tr("Save cancelled"), 2000);
                return false;
            }

            drawingFileFullPath = w->getFileName();
            // Say what the file could not hold; the save itself went through.
            const QString leftOut = RS_FileIO::instance()->lastExportReport();
            msg = leftOut.isEmpty()
                ? tr("Saved drawing: %1").arg(drawingFileFullPath)
                : tr("Saved drawing: %1. Left out: %2")
                      .arg(drawingFileFullPath, leftOut.split(QLatin1Char('\n')).join(QStringLiteral("; ")));
            showStatusMessage(msg, 2000);

            m_recentFilesList->addIfAbsent(drawingFileFullPath);

            const auto graphicView = w->getGraphicView();
            const bool draftMode = graphicView->isDraftMode();
            setupMDIWindowTitleByFile(w, drawingFileFullPath, draftMode, graphicView->isPrintPreview());
            if (w == getCurrentMDIWindow()) {
                updateSaveActionText(drawingFileFullPath);
            }

            const bool autoBackup = LC_GET_ONE_BOOL("Defaults", "AutoBackupDocument", true);
            startAutoSaveTimer(autoBackup);
        }
        else {
            msg = tr("Cannot save the file ") + w->getFileName() + tr(" , please check the filename and permissions.");
            showStatusMessage(msg, 2000);
            return doSave(w, true);
        }
    }
    return true;
}

void QC_ApplicationWindow::activeMDIWindowChanged(QC_MDIWindow* window) {
    m_activeMdiSubWindow = window;
}

/**
 * Force-Close this sub window.
 * @param w
 * @param activateNext also activate the next window in the window_list, if any
 */
void QC_ApplicationWindow::doClose(QC_MDIWindow* w, const bool activateNext) {
    RS_GraphicView *graphicView = w->getGraphicView();
    if (graphicView != nullptr && graphicView->isClosing()) {
        return;
    }
    if (graphicView != nullptr) {
        graphicView->killAllActions();
    }

    QC_MDIWindow* parentWindow = w->getParentWindow();
    if (parentWindow != nullptr) {
        parentWindow->removeChildWindow(w);
    }

    const auto graphic = w->getDocument()->getGraphic();
    if (graphic != nullptr) {
        const auto view = w->getGraphicView();
        graphic->removeLayerListListener(view);
    }

    // doClose(child) removes the child from this list: iterate over a copy
    const QList<QC_MDIWindow*> children = w->getChildWindows();
    for (const auto child : children) {
        // block editors and print previews; just force these closed
        doClose(child, false); // they belong to the document (changes already saved there)
    }

    w->getChildWindows().clear();
    // m_mdiAreaCAD->removeSubWindow(w);
    if (w->getSaveOnClosePolicy() == QC_MDIWindow::SaveOnClosePolicy::CANCEL) {
        // support for cancelling of saving untitled new document (via close all and close event)
        return;
    }
    w->getGraphicView()->beginClose();
    w->close();
    m_windowList.removeOne(w);

    if (m_activeMdiSubWindow == nullptr || m_activeMdiSubWindow == w) {
        setupWidgetsByWindow(nullptr);
    }
    m_openedFiles.removeAll(w->getFileName());

    activeMDIWindowChanged(nullptr);
    m_actionHandler->setDocumentAndView(nullptr, nullptr);

    if (activateNext && !m_windowList.empty()) {
        if (parentWindow != nullptr) {
            doActivate(parentWindow);
        }
        else {
            doActivate(m_windowList.back());
        }
    }
    enableFileActions();
}

void QC_ApplicationWindow::enableFileActions() {
    if (m_windowList.isEmpty()) {
        enableFileActions(nullptr);
    }
}

// fixme - sand - files - change to signals?
void QC_ApplicationWindow::setupWidgetsByWindow(const QC_MDIWindow* w) const {
    RS_GraphicView* gv = (w == nullptr) ? nullptr : w->getGraphicView();

    // fixme - sand - files - replace by updating list of instances, to simplify introduction of new widgets

    m_layerWidget->setGraphicView(gv);
    m_layerTreeWidget->setGraphicView(gv);
    m_namedViewsWidget->setGraphicView(gv);
    m_ucsListWidget->setGraphicView(gv);
    m_quickInfoWidget->setGraphicView(gv);
    m_anglesBasisWidget->setGraphicView(gv);
    m_penPaletteWidget->setGraphicView(gv);
    m_blockWidget->setGraphicView(gv);
    m_coordinateWidget->setGraphicView(gv);
    m_relativeZeroCoordinatesWidget->setGraphicView(gv);
    m_penToolBar->setGraphicView(gv);
    m_activeLayerNameWidget->setGraphicView(gv);
    m_selectionWidget->setGraphicView(gv);
    m_penWizard->setGraphicView(gv);
    m_propertySheetWidget->setGraphicView(gv);
}

/**
 * Force-Activate this sub window.
 */
void QC_ApplicationWindow::doActivate(QMdiSubWindow* w) {
    LC_MDIApplicationWindow::doActivate(w);
    enableFileActions(qobject_cast<QC_MDIWindow*>(w));
    // fixme - sand - potentially, there we may just fire signal to widgets...
}

int QC_ApplicationWindow::showCloseDialog(const QC_MDIWindow* w, const bool showSaveAll) const {
    return m_dlgHelpr->showCloseDialog(w, showSaveAll);
}

void QC_ApplicationWindow::updateSaveActionText(const QString& fileName) {
    const QString name = getFileNameFromFullPath(fileName);
    LC_ShortcutsManager::setActionTextAndToolTip(getAction("FileSave"),
        name.isEmpty() ? tr("&Save") : tr("&Save %1"), name);
    LC_ShortcutsManager::setActionTextAndToolTip(getAction("FileSaveAs"),
        name.isEmpty() ? tr("Save &as...") : tr("Save %1 &as..."), name);
}

/**
 * Enable the available file actions for this sub-window.
 */
void QC_ApplicationWindow::enableFileActions(const QC_MDIWindow* w) {
    const bool hasWindow = w != nullptr;
    updateSaveActionText(hasWindow ? w->getFileName() : QString{});

    enableActions({
                      "FileSave",
                      "FileSaveAs",
                      "FileExportMakerCam",
                      "FilePrintPDF",
                      "FileExport",
                      "FilePrint",
                      "FilePrintPreview",
                      "FileClose"
                  }, hasWindow);

    enableActions({"FileSaveAll", "FileCloseAll"}, hasWindow && m_windowList.count() > 1);
}

LC_ActionContext* QC_ApplicationWindow::getActionContext() const {
    return m_actionContext;
}

/**
 * Close Event. Called when the user tries to close the app.
 */
void QC_ApplicationWindow::closeEvent(QCloseEvent* ce) {
    if (tryCloseAllBeforeExist()) {
        cancelPendingImports();
        ce->accept();
    } else ce->ignore();
}

bool QC_ApplicationWindow::isAcceptableDragNDropFileName(const QString& fileName) {
    if (fileName.endsWith(R"(.dxf)", Qt::CaseInsensitive) || fileName.endsWith(R"(.cxf)", Qt::CaseInsensitive) || fileName.endsWith(
        R"(.lff)", Qt::CaseInsensitive) || fileName.endsWith(R"(.shp)", Qt::CaseInsensitive)) {
        return QFileInfo::exists(fileName);
    }
    return false;
}

void QC_ApplicationWindow::dropEvent(QDropEvent* event) {
    event->acceptProposedAction();
    //limit maximum number of dropped files to be opened
    unsigned counts = 0;
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString& fileName = url.toLocalFile();
        if (isAcceptableDragNDropFileName(fileName)) {
            openFile(fileName);
            if (++counts > 32) {
                return;
            }
        }
    }
}

void QC_ApplicationWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            const QString& fileName = url.toLocalFile();
            if (isAcceptableDragNDropFileName(fileName)) {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void QC_ApplicationWindow::setPreviousZoomEnable(const bool enable) {
    m_previousZoomEnable = enable;
    enableAction("ZoomPrevious", enable);
}

void QC_ApplicationWindow::setUndoEnable(const bool enable) {
    m_undoEnable = enable;
    enableAction("EditUndo", enable);
}

void QC_ApplicationWindow::setRedoEnable(const bool enable) {
    m_redoEnable = enable;
    enableAction("EditRedo", enable);
}

void QC_ApplicationWindow::setSaveEnable(const bool enable) const {
    enableAction("FileSave", enable);
}

void QC_ApplicationWindow::slotEnableActions(const bool enable) const {
    enableAction("ZoomPrevious", enable && m_previousZoomEnable);
    enableAction("EditUndo", enable && m_undoEnable);
    enableAction("EditRedo", enable && m_redoEnable);
}

/**
 * Initializes the global application settings from the
 * config file (unix, mac) or registry (windows).
 */
void QC_ApplicationWindow::initSettings() {
    RS_DEBUG->print("QC_ApplicationWindow::initSettings()");

    const bool first_load = LC_GET_ONE_BOOL("Startup", "FirstLoad", true);
    if (!first_load) {
        m_workspacesInvoker->init();
    }
    fireWorkspacesChanged();
    m_styleHelper->loadFromSettings();
    LC_GROUP("Appearance");
    {
        QAction* viewLinesDraftAction = getAction("ViewLinesDraft");
        viewLinesDraftAction->setChecked(LC_GET_BOOL("DraftLinesMode", false));

        const bool draftMode = LC_GET_BOOL("DraftMode", false);

        getAction("ViewDraft")->setChecked(draftMode);
        viewLinesDraftAction->setDisabled(draftMode);

        QAction* viewAntialiasing = getAction("ViewAntialiasing");
        const bool antialiasing = LC_GET_BOOL("Antialiasing", false);
        viewAntialiasing->setChecked(antialiasing);
    }
    LC_GROUP_END();
    m_infoCursorSettingsManager->loadFromSettings();
}

/**
 * Stores the global application settings to file or registry.
 */
void QC_ApplicationWindow::storeSettings() const {
    if (RS_Settings::saveIsAllowed) {
        m_workspacesInvoker->persist();
        m_penPaletteWidget->persist();
        // fixme - sand - decided whether shortcuts should be also saved... This may be necessary if
        // the path for settins was changed.
        // m_actionGroupManager->persist();

        m_snapToolBar->saveSnapMode();
    }
}

void QC_ApplicationWindow::slotKillAllActions() {
    const QC_MDIWindow* win = getCurrentMDIWindow();
    if (win != nullptr) {
        RS_GraphicView* gv = win->getGraphicView();
        if (gv != nullptr) {
            gv->switchToDefaultAction();
        }
    }
}

/**
 * Sets the keyboard focus on the command line.
 */
void QC_ApplicationWindow::slotFocusCommandLine() {
    // if command widget is not visible - show it first
    auto* cmd_dockwidget = findChild<QDockWidget*>("command_dockwidget");
    requestDockVisible(cmd_dockwidget);
    m_commandWidget->focusWidget();
}

void QC_ApplicationWindow::slotFocusOptionsWidget() {
    // fixme - sand - files - fix for mor reliable focus settings
    if (m_toolOptionsToolbar != nullptr) {
        m_toolOptionsToolbar->setFocus();
    }
}

/**
 * Shows the given error on the command line.
 */
void QC_ApplicationWindow::slotError(const QString& msg) const {
    m_commandWidget->appendHistory(msg);
}

void QC_ApplicationWindow::slotShowDrawingOptions() const {
    m_actionHandler->setCurrentAction(RS2::ActionOptionsDrawingGrid);
}

void QC_ApplicationWindow::slotShowDrawingOptionsUnits() const {
    m_actionHandler->setCurrentAction(RS2::ActionOptionsDrawingUnits);
}

/**
 * Hands focus back to the application window. In the rare event
 * of a escape press from the layer widget (e.g after switching desktops
 * in XP).
 */
void QC_ApplicationWindow::slotFocus() {
    setFocus();
}

void QC_ApplicationWindow::disableUIForAbsentDrawing() {
    enableWidgets(false);
    enableWidgetList(false, {m_layerTreeWidget, m_layerWidget, m_commandWidget});
    m_snapToolBar->getSnapOptionsHolder()->hideSnapOptions();
    m_coordinateWidget->clearContent();
    m_relativeZeroCoordinatesWidget->clearContent();
}

/**
 * Called when a document window was activated.
 */
void QC_ApplicationWindow::doWindowActivated(QMdiSubWindow* w, const bool forced) {
    if (w == nullptr) {
        // when it may occur???
        disableUIForAbsentDrawing();
        // todo - check which other widgets in status bar or so should be cleared if no files..
        emit windowsChanged(false);
        activeMDIWindowChanged(nullptr);
        return;
    }

    // doClose() has detached the widgets from a closed window, whose document
    // is freed with it: do not attach them again.
    const auto* activatedMdiWindow = qobject_cast<QC_MDIWindow*>(w);
    if (activatedMdiWindow != nullptr) {
        const QG_GraphicView* activatedView = activatedMdiWindow->getGraphicView();
        if (activatedView == nullptr || activatedView->isClosing()) {
            return;
        }
    }

    if (!m_restoreActiveFile.isEmpty() && !m_importActivationDepth && w != m_activeMdiSubWindow && nextStartupSelection()) {
        m_startupSelectedWindow = w;
        m_startupSelectionChanged = true;
    }

    if (w == m_activeMdiSubWindow) {
        // this may occur after file open, so additional update is needed :(
        RS_GraphicView* activatedGraphicView = getCurrentGraphicView();
        if (activatedGraphicView != nullptr) {
            const RS_Graphic* activatedGraphic = activatedGraphicView->getGraphic();
            if (activatedGraphic != nullptr) {
                const bool printPreview = activatedGraphicView->isPrintPreview();
                if (!printPreview) {
                    const bool isometricGrid = activatedGraphic->isIsometricGrid();
                    const RS2::IsoGridViewType isoViewType = activatedGraphic->getIsoView();
                    updateGridViewActions(isometricGrid, isoViewType);
                }
                activatedGraphicView->loadSettings();
                activatedGraphicView->redraw();
            }
        }
        return;
    }

    // kill active actions in previous windows.that will prevent the situation described by issue #1762 with
    // non-finished action started on previous window and action that is active with UI still checked  after window switch
    doForEachSubWindowGraphicView([](const QG_GraphicView* graphicView, [[maybe_unused]] QC_MDIWindow* sw) {
        RS_ActionInterface* ai = graphicView->getCurrentAction();
        if (ai != nullptr) {
            ai->hideOptions();
            ai->hideSnapOptions();
            // actually, this is a "brute force" approach for now.
            // todo - more intelligent approach is for sure to uncheck the action (for action in progress in  old
            // todo window without killing action and restore the action toggle state on return to that view.
            // todo hawever, it seems that will require some additional relation between action an QAction and
            // todo support from ActionHandler
            // fixme - return to this later
            graphicView->killAllActions();
        }
    });

    const auto windowActivated = static_cast<QC_MDIWindow*>(w);
    activeMDIWindowChanged(windowActivated);
    enableFileActions(windowActivated);

    RS_Document* activatedDocument = windowActivated->getDocument();
    if (activatedDocument != nullptr) {
        QG_GraphicView* activatedGraphicView = windowActivated->getGraphicView();
        activatedGraphicView->loadSettings();

        const RS_Graphic* activatedGraphic = windowActivated->getGraphic();
        RS_Units::setCurrentDrawingUnits(activatedDocument->getGraphic()->getUnit());

        m_actionHandler->setDocumentAndView(activatedDocument, activatedGraphicView);
        setupWidgetsByWindow(windowActivated);

        // Update all inserts in this graphic (blocks might have changed):
        activatedDocument->updateInserts();
        // whether to enable undo/redo buttons
        activatedDocument->updateUndoState();

        m_snapManager->setRelativeZeroLock(activatedGraphicView->getViewPort()->isRelativeZeroLocked());

        activatedGraphicView->redraw();

        // set pen from pen toolbar
        slotPenChanged(m_penToolBar->getPen());

        if (!forced) {
            // update toggle button status:
            emit gridChanged(activatedGraphic->isGridOn());
        }

        const bool printPreview = activatedGraphicView->isPrintPreview();
        if (!printPreview) {
            const bool isometricGrid = activatedGraphic->isIsometricGrid();
            const RS2::IsoGridViewType isoViewType = activatedGraphic->getIsoView();
            updateGridViewActions(isometricGrid, isoViewType);
            m_actionHandler->setSnaps(m_snapToolBar->getSnaps());
        }

        // Enable the menu and toolbar items before print preview greys its share of them:
        // emitted after it, the signal would enable Current Drawing Preferences, Line Types
        // and the pen wizard again.
        emit windowsChanged(true);
        updateActionsAndWidgetsForPrintPreview(printPreview);

        const RS_ActionInterface* currentAction = activatedGraphicView->getCurrentAction();
        if (currentAction != nullptr) {
            currentAction->showOptions();
        }
    }
    else {
        // Disable menu and toolbar items
        emit windowsChanged(false);
    }
}

/**
 * Called when the menu 'workspaces' is about to be shown.
 * This is used to update the window list in the menu.
 */
void QC_ApplicationWindow::slotWorkspacesMenuAboutToShow() const {
    m_menuFactory->onWorkspaceMenuAboutToShow(m_windowList);
}

QMenu* QC_ApplicationWindow::createGraphicViewContentMenu(const QMouseEvent* event, QG_GraphicView* view, RS_Entity* entity,
                                                          const RS_Vector& pos) const {
    QStringList actions;
    const bool mayInvokeDefaultMenu = m_creatorInvoker->getMenuActionsForMouseEvent(event, entity, actions);
    return m_menuFactory->createGraphicViewPopupMenu(view, entity, pos, actions, mayInvokeDefaultMenu);
}

/**
 * Called when the user selects a document window from the
 * window list.
 */
void QC_ApplicationWindow::slotWindowsMenuActivated(bool /*id*/) {
    const int ii = qobject_cast<QAction*>(sender())->data().toInt();
    QMdiSubWindow* w = m_mdiAreaCAD->subWindowList().at(ii);
    if (w != nullptr && w != m_mdiAreaCAD->activeSubWindow()) {
        doActivate(w);
    }
}

/**
 * Called when something changed in the pen toolbar
 * (e.g. color, width, style).
 */
void QC_ApplicationWindow::slotPenChanged(const RS_Pen& pen) {
    const QC_MDIWindow* w = getCurrentMDIWindow();
    if (w != nullptr) {
        w->slotPenChanged(pen);
    }
}

QC_MDIWindow* QC_ApplicationWindow::createNewDrawingWindow(RS_Document* doc, const QString& expectedFileName) {
    return createDrawingWindow(doc, expectedFileName, {});
}

QC_MDIWindow* QC_ApplicationWindow::createOwnedDrawingWindow(std::unique_ptr<RS_Graphic> graphic, const QString& expectedFileName) {
    return createDrawingWindow(nullptr, expectedFileName, std::move(graphic));
}

QC_MDIWindow* QC_ApplicationWindow::createDrawingWindow(RS_Document* doc, const QString& expectedFileName,
                                                         std::unique_ptr<RS_Graphic> owned) {
    static unsigned id = 0;
    id++;

    auto* w = owned ? new QC_MDIWindow(std::move(owned), m_mdiAreaCAD, false, m_actionContext)
                    : new QC_MDIWindow(doc, m_mdiAreaCAD, false, m_actionContext);
    QG_GraphicView* view = setupNewGraphicView(w);

    m_actionHandler->setDocumentAndView(w->getDocument(), view);

    QString baseTitleString;
    if (w->getDocument()->rtti() == RS2::EntityBlock) {
        baseTitleString = tr("Block '%1'").arg(expectedFileName);
    }
    else {
        if (expectedFileName.isEmpty()) {
            baseTitleString = tr("unnamed document %1").arg(id);
        }
        else {
            baseTitleString = getFileNameFromFullPath(expectedFileName);
        }
    }

    const bool draftMode = LC_GET_ONE_BOOL("Appearance", "DraftMode", false);
    view->setDraftMode(draftMode);

    setupMDIWindowTitleByName(w, baseTitleString, draftMode);
    w->setWindowIcon(QIcon(":/icons/document.lci"));

    // fixme - sand- where that listeners are removed?
    RS_Graphic* graphic = w->getDocument()->getGraphic();
    if (graphic != nullptr) {
        graphic->addLayerListListener(view);
    }

    m_windowList << w;
    m_mdiAreaCAD->addSubWindow(w);
    return w;
}

void QC_ApplicationWindow::recreateToolbarsMenu() {
    m_menuFactory->recreateToolbarsMenu();
}

QG_GraphicView* QC_ApplicationWindow::setupNewGraphicView(const QC_MDIWindow* w) {
    QG_GraphicView* view = w->getGraphicView();
    LC_GROUP("Appearance");
    const bool antialiasing = LC_GET_BOOL("Antialiasing"); // fixme - sand - check whether its not loaded in loadSettings() later
    const bool showScrollbars = LC_GET_BOOL("ScrollBars", true);
    const bool cursor_hiding = LC_GET_BOOL("cursor_hiding");
    LC_GROUP_END();

    view->setAntialiasing(antialiasing);
    view->setCursorHiding(cursor_hiding);
    view->setDeviceName(LC_GET_ONE_STR("Hardware", "Device", "Mouse"));
    if (showScrollbars) {
        view->addScrollbars();
        view->setScrollBarToolTips(true);
    }
     connect(view, &QG_GraphicView::gridStatusChanged, this, &QC_ApplicationWindow::updateGridStatus);
     connect(view, &RS_GraphicView::currentActionChanged, this, &QC_ApplicationWindow::onViewCurrentActionChanged);
    // ==========================================================================================================================
    // NOTE: this connect leads to quite a mystical HEAP CORRUPTION in destructor in RS_GraphicView desctructor (or, of view->disconnedAll()
    // is called. Dr.Memory dies earlier than it access this connect, so the reason is not too obvious.
    // However, such heap corruption is observed only under MSVC compiler (Win 10), and only if functions inlining is
    // enabled by compiler options (i.e with complier options used by default).
    // I'm still not sure what is the reason for heap corruption there, however, it's seems that actually that slot is not actually needed
    // as so far it seems it is not called.
    // Thus let this commented call be there for now, and most probably it should be removed later (or some other slot will be used).
    // ==========================================================================================================================
    // connect(view, &RS_GraphicView::previousZoomAvailable, this, &QC_ApplicationWindow::setPreviousZoomEnable);
    // ==========================================================================================================================

    return view;
}

bool QC_ApplicationWindow::newDrawingFromTemplate(const QString& fileName) {
    if (!fileName.isEmpty()) {
        auto type = RS_FileIO::detectFormat(fileName);
        if (!LC_OffsetImportSession::supportsType(type)) type = RS2::FormatDXFRW;
        return beginStagedImport(fileName, type, RS2::DxfTextEncoding::Declared, true);
    }
    QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
    auto* w = createNewDrawingWindow(nullptr, "");
    qApp->processEvents(QEventLoop::AllEvents, 1000);
    completeNewDrawing(w, fileName);
    QApplication::restoreOverrideCursor();
    return true;
}

void QC_ApplicationWindow::completeNewDrawing(QC_MDIWindow* w, const QString& fileName) {
    updateCoordinateWidgetFormat();
    doActivate(w);
    doArrangeWindows(RS2::CurrentMode);
    autoZoomAfterLoad(w->getGraphicView());
    showStatusMessage(fileName.isEmpty() ? tr("New Drawing created.") : tr("New document from template: ") + fileName, 2000);
    if (const auto graphic = w->getGraphic()) {
        if (fileName.isEmpty()) graphic->onLoadingCompleted();
        emit gridChanged(graphic->isGridOn());
    }
}

/**
 * Menu file -> New (using a predefined Template).
 */
void QC_ApplicationWindow::slotFileNewFromDefaultTemplate() {
    //tried to load template file indicated in RS_Settings
    const QString templateFileName = LC_GET_ONE_STR("Paths", "Template", "");
    newDrawingFromTemplate(templateFileName);
}

void QC_ApplicationWindow::slotFileNewFromTemplate() {
    const QString fileName = m_dlgHelpr->requestTemplateFileName();
    if (fileName.isEmpty()) {
        showStatusMessage(tr("Select Template aborted"), 2000);
        return;
    }

    newDrawingFromTemplate(fileName);
}

/**
 * Menu file -> open.
 */
void QC_ApplicationWindow::slotFileOpen() {
    const QPair<QString, RS2::FormatType> info = m_dlgHelpr->requestDrawingFileName(RS2::FormatUnknown);
    const QString fileName = info.first;
    if (!fileName.isEmpty()) {
        openFile(fileName, info.second);
    }
}

void QC_ApplicationWindow::slotFileOpenLegacyLibreCadUtf8() {
    const QString explanation = tr(
        "Use this only for known old LibreCAD R12–R2004 DXF files that contain "
        "UTF-8 text but declare the ANSI_1252 code page. This is not "
        "automatic encoding detection.\n\n"
        "The original opens in a separate document. Mixed encodings and raw "
        "metadata are not guaranteed to recover correctly. Review the result, "
        "then use Save As to save a corrected copy instead of replacing the original.");
    if (QMessageBox::warning(this, tr("Legacy LibreCAD DXF recovery"), explanation,
                             QMessageBox::Ok | QMessageBox::Cancel,
                             QMessageBox::Cancel) != QMessageBox::Ok) {
        return;
    }

    const QString directory = LC_GET_ONE_STR("Paths", "Open", RS_SYSTEM->getHomeDir());
    const QString fileName = QFileDialog::getOpenFileName(
        this, tr("Open Legacy LibreCAD DXF (UTF-8)"), directory,
        tr("DXF drawings (*.dxf *.DXF)"));
    if (!fileName.isEmpty()) {
        openFile(fileName, RS2::FormatDXFRW, RS2::DxfTextEncoding::LegacyLibreCadUtf8);
    }
}

void QC_ApplicationWindow::slotEditActiveBlock() {
    QC_MDIWindow* parent = getCurrentMDIWindow();
    if (parent == nullptr) {
        return;
    }

    // If block is opened from another block the parent must be set
    // to graphic that contain all these blocks.
    if (parent->getDocument()->rtti() == RS2::EntityBlock) {
        parent = parent->getParentWindow();
    }

    //get blocklist from block widget, bug#3497154
    const RS_BlockList* blockList = m_blockWidget->getBlockList();

    if (blockList == nullptr) {
        return;
    }

    RS_Block* activeBlock = blockList->getActive();
    if (activeBlock == nullptr) {
        return;
    }

    QC_MDIWindow* blockWindow = getWindowWithDoc(activeBlock);
    if (blockWindow != nullptr) {
        m_mdiAreaCAD->setActiveSubWindow(blockWindow);
    }
    else {
        QC_MDIWindow* w = createNewDrawingWindow(activeBlock, activeBlock->getName());
        setupWidgetsByWindow(w);
        parent->addChildWindow(w);
        qApp->processEvents(QEventLoop::AllEvents, 1000);
        // the parent needs a pointer to the block window and vice versa
        updateCoordinateWidgetFormat();
        doActivate(w);
        doArrangeWindows(RS2::CurrentMode);

        const QG_GraphicView* graphicView = w->getGraphicView();
        graphicView->zoomAuto();
    }
}

QString QC_ApplicationWindow::getFileNameFromFullPath(const QString& path) {
    const QFileInfo info(path);
    return info.fileName();
}

void QC_ApplicationWindow::updateCoordinateWidgetFormat() const {
    m_coordinateWidget->setCoordinates({0.0, 0.0}, {0.0, 0.0}, true);
}

void QC_ApplicationWindow::updateWidgetsAsDocumentLoaded(const QC_MDIWindow* w) {
    m_layerWidget->slotUpdateLayerList(); // fixme - sand - rework to signals...?
    m_layerTreeWidget->slotFilteringMaskChanged();
    m_namedViewsWidget->reload();
    m_ucsListWidget->reload();
    m_quickInfoWidget->updateFormats();
    m_propertySheetWidget->updateFormats();

    const auto graphic = w->getGraphic();
    if (graphic != nullptr) {
        m_layerWidget->activateLayer(graphic->getActiveLayer());
        if (const int objects_removed = graphic->clean()) {
            const auto msg = QObject::tr("Invalid objects removed:");
            m_commandWidget->appendHistory(msg + " " + QString::number(objects_removed));
        }
        emit gridChanged(graphic->isGridOn());

        m_anglesBasisWidget->update(graphic);
    }

    // update coordinate widget format:
    updateCoordinateWidgetFormat();
}

void QC_ApplicationWindow::autoZoomAfterLoad(const QG_GraphicView* graphicView) {
    if (LC_GET_ONE_BOOL("CADPreferences", "AutoZoomDrawing", true)) {
        graphicView->zoomAuto(false);
    }
}

int QC_ApplicationWindow::maybeSurfaceBlocksDock(RS_Graphic *graphic) {
  if (graphic == nullptr || m_blockWidget == nullptr)
    return 0;
  if (graphic->countDeep() != 0)
    return 0;

  RS_BlockList *blockList = m_blockWidget->getBlockList();
  if (blockList == nullptr)
    return 0;

  int hits = 0;
  for (int i = 0; i < blockList->count(); ++i) {
    RS_Block *block = blockList->at(i);
    if (block == nullptr || block->isDeleted())
      continue;
    // *Model_Space / *Paper_Space[N] are pseudo-blocks that mirror the
    // ENTITIES section; surfacing them is pointless.
    if (block->getName().startsWith('*'))
      continue;
    if (block->countDeep() > 0)
      ++hits;
  }
  if (hits == 0)
    return 0;

  if (auto *dock = qobject_cast<QDockWidget *>(m_blockWidget->parentWidget())) {
    requestDockVisible(dock);
    if (dock->isFloating())
        dock->activateWindow();
  }
  return hits;
}

void QC_ApplicationWindow::openFile(const QString& fileName, const RS2::FormatType type,
                                  const RS2::DxfTextEncoding encoding) {
    const bool legacyUtf8 = encoding == RS2::DxfTextEncoding::LegacyLibreCadUtf8;
    if (legacyUtf8 && QFileInfo(fileName).suffix().compare(QLatin1String("dxf"), Qt::CaseInsensitive) != 0) {
        const QString message = tr("Legacy LibreCAD UTF-8 recovery opens DXF files only. "
                                   "Use ordinary Open for DWG and other formats.");
        m_commandWidget->appendHistory(message);
        QMessageBox::information(this, tr("Legacy LibreCAD DXF recovery"), message);
        return;
    }
    if (!QFileInfo::exists(fileName)) {
        m_commandWidget->appendHistory(tr("File '%1' does not exist. Opening aborted").arg(fileName));
        return;
    }

    const auto actualType = type == RS2::FormatUnknown ? RS_FileIO::detectFormat(fileName) : type;
    if (LC_OffsetImportSession::supportsType(actualType)) {
        beginStagedImport(fileName, actualType, encoding, false);
        return;
    }

    QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));

    if (m_openedFiles.indexOf(fileName) >= 0) {
        const QString message = tr("Warning: File already opened : ") + fileName;
        showStatusMessage(message, 2000);
    }

    // Create new document window:
    const auto w = createNewDrawingWindow(nullptr, fileName);
    qApp->processEvents(QEventLoop::AllEvents, 1000);

    // open the file in the new view:
    bool success = false;
    if (QFileInfo::exists(fileName)) {
        success = w->loadDocument(fileName, type, encoding);
    }
    else {
        const QString msg = tr("Cannot open the file\n%1\nPlease check its existence and permissions.").arg(fileName);
        m_commandWidget->appendHistory(msg);
        QMessageBox::information(this, QMessageBox::tr("Warning"), msg, QMessageBox::Ok);
    }
    if (!success) {
        // error
        QApplication::restoreOverrideCursor();

        //file opening failed, clean up QC_MDIWindow and QMdiSubWindow
        slotFilePrintPreview(false);
        doClose(w); //force closing, without asking user for confirmation
        return;
    }

    completeOpenedDrawing(w, fileName, legacyUtf8);
    QApplication::restoreOverrideCursor();
}

void QC_ApplicationWindow::cancelPendingImports() {
    const auto pending = std::exchange(m_pendingImports, {});
    m_queuedImports.clear();
    clearStartupImportSelection();
    for (const auto& session : pending) {
        if (session) { session->cancel(); delete session.data(); }
    }
}

void QC_ApplicationWindow::clearStartupImportSelection() {
    m_restoreActiveFile.clear();
    m_startupSelectedWindow.clear();
    m_startupSelectionChanged = false;
}

quint64 QC_ApplicationWindow::nextStartupSelection() {
    if (m_restoreActiveFile.isEmpty()) return 0;
    if (m_startupSelectionSerial == std::numeric_limits<quint64>::max()) {
        clearStartupImportSelection();
        return 0;
    }
    return ++m_startupSelectionSerial;
}

bool QC_ApplicationWindow::hasPendingImports() const {
    return !m_pendingImports.isEmpty() || !m_queuedImports.isEmpty();
}

void QC_ApplicationWindow::restoreActiveFileAfterPendingImports(const QString& fileName) {
    clearStartupImportSelection();
    activateWindowWithFile(fileName);
    m_restoreActiveFile = hasPendingImports() ? fileName : QString{};
    nextStartupSelection();
}

bool QC_ApplicationWindow::beginStagedImport(const QString& fileName, RS2::FormatType type,
                                              RS2::DxfTextEncoding encoding, bool asTemplate) {
    if (!m_queuedImports.isEmpty() || m_pendingImports.size() >= MaxActiveImports) {
        if (m_queuedImports.size() >= MaxQueuedImports) {
            m_commandWidget->appendHistory(tr("Too many pending imports; '%1' was not opened.").arg(fileName));
            return false;
        }
        const auto selectionRequest = nextStartupSelection();
        m_queuedImports.append({fileName, type, encoding, asTemplate, selectionRequest});
        showStatusMessage(tr("Queued import: ") + fileName, 2000);
        const QPointer<QC_ApplicationWindow> window(this);
        QTimer::singleShot(0, this, [window] { if (window) window->startQueuedImports(); });
        return true;
    }
    return startStagedImport(fileName, type, encoding, asTemplate, nextStartupSelection());
}

void QC_ApplicationWindow::startQueuedImports() {
    const QPointer<QC_ApplicationWindow> window(this);
    while (m_pendingImports.size() < MaxActiveImports && !m_queuedImports.isEmpty()) {
        const auto request = m_queuedImports.takeFirst();
        startStagedImport(request.fileName, request.type, request.encoding, request.asTemplate, request.selectionRequest);
        if (!window) return;
    }
    if (!hasPendingImports()) clearStartupImportSelection();
}

bool QC_ApplicationWindow::startStagedImport(const QString& fileName, RS2::FormatType type,
                                              RS2::DxfTextEncoding encoding, bool asTemplate, quint64 selectionRequest) {
    if (!asTemplate && m_openedFiles.contains(fileName))
        showStatusMessage(tr("Warning: File already opened : ") + fileName, 2000);
    auto* session = new LC_OffsetImportSession(this);
    m_pendingImports.append(session);
    const QPointer<QC_ApplicationWindow> window(this);
    const QPointer<LC_OffsetImportSession> pending(session);
    const bool started = session->startWithDecision(fileName, type, encoding,
        [window, pending, fileName](bool hasEntities, const QString& error, LC_OffsetImportSession::PartialReply reply) {
            if (!window || !pending) return;
            const bool canAccept = hasEntities && fileName.endsWith(".dwg", Qt::CaseInsensitive);
            const QString details = QObject::tr("Import error:") + "\n    " + error;
            const QString message = canAccept
                ? details + "\n\n" + QObject::tr("Anyhow, there are some entities identified.") + "\n" +
                    QObject::tr("If you open the file now, the drawing may be not complete or unusable.") + "\n\n" +
                    QObject::tr("Ignore error and open the file?")
                : details;
            auto* box = new QMessageBox(canAccept ? QMessageBox::Warning : QMessageBox::Critical,
                canAccept ? QObject::tr("Warning") : QObject::tr("Error"), message,
                canAccept ? QMessageBox::Yes | QMessageBox::No : QMessageBox::Ok, window);
            box->setAttribute(Qt::WA_DeleteOnClose);
            if (canAccept) box->setDefaultButton(QMessageBox::No);
            QObject::connect(box, &QMessageBox::finished, pending, [reply](int result) { reply(result == QMessageBox::Yes); });
            QObject::connect(pending, &QObject::destroyed, box, &QDialog::reject);
            box->open();
        },
        [window, pending, fileName, encoding, asTemplate, selectionRequest](LC_OffsetImportSession::Outcome outcome) {
            if (!window || !pending) return;
            window->m_pendingImports.removeAll(pending);
            pending->deleteLater();
            QTimer::singleShot(0, window, [window] { if (window) window->startQueuedImports(); });
            if (outcome.status != LC_OffsetImportSession::Status::Complete || !outcome.graphic) {
                if (outcome.status != LC_OffsetImportSession::Status::ReadFailed) {
                    auto* box = new QMessageBox(QMessageBox::Critical, QObject::tr("Error"), outcome.error,
                                                QMessageBox::Ok, window);
                    box->setAttribute(Qt::WA_DeleteOnClose); box->open();
                }
                if (!window->hasPendingImports()) window->clearStartupImportSelection();
                return;
            }
            QPointer<QC_MDIWindow> mdi;
            try {
                ++window->m_importActivationDepth;
                const auto activationGuard = qScopeGuard([window] {
                    if (window) --window->m_importActivationDepth;
                });
                const bool sourceUnverified = outcome.sourceUnverified || !outcome.sourceStamp.matches(fileName);
                LC_DocumentsStorage storage;
                if (asTemplate) storage.finalizeTemplateGraphic(*outcome.graphic);
                else {
                    storage.finalizeLoadedGraphic(*outcome.graphic, fileName);
                    outcome.graphic->setSourceFileIdentity(outcome.sourceStamp);
                    if (outcome.sourceStamp.valid) outcome.graphic->setLastSaveTime(outcome.sourceStamp.modified);
                    if (sourceUnverified) {
                        outcome.graphic->setFormatType(RS2::FormatUnknown);
                        outcome.graphic->setModified(true);
                    }
                }
                if (!window) return;
                mdi = window->createOwnedDrawingWindow(std::move(outcome.graphic), asTemplate ? QString{} : fileName);
                if (!window || !mdi) return;
                if (asTemplate) mdi->getGraphicView()->zoomAuto(false);
                else mdi->initializeLoadedDocument(fileName);
                if (!window || !mdi) return;
                if (asTemplate) window->completeNewDrawing(mdi, fileName);
                else window->completeOpenedDrawing(mdi, fileName, encoding == RS2::DxfTextEncoding::LegacyLibreCadUtf8);
                if (window && !window->m_restoreActiveFile.isEmpty()) {
                    if (mdi && selectionRequest && selectionRequest == window->m_startupSelectionSerial) {
                        window->m_startupSelectedWindow = mdi;
                        window->m_startupSelectionChanged = true;
                    }
                    if (window->m_startupSelectionChanged) {
                        auto* selected = qobject_cast<QC_MDIWindow*>(window->m_startupSelectedWindow.data());
                        if (selected && window->m_windowList.contains(selected)) window->doActivate(selected);
                    } else {
                        window->activateWindowWithFile(window->m_restoreActiveFile);
                    }
                }
                if (window && outcome.downgraded)
                    window->m_commandWidget->appendHistory(QObject::tr("%1 offset curves could not be restored as editable and were retained as ordinary geometry.").arg(qulonglong(outcome.downgraded)));
                if (window && sourceUnverified)
                    window->m_commandWidget->appendHistory(asTemplate
                        ? QObject::tr("The template changed or could not be verified while loading; the new drawing may not match the current template.")
                        : QObject::tr("The source changed or could not be verified while loading; use Save As to avoid overwriting it."));
            } catch (...) {
                if (window && mdi) window->doClose(mdi);
                if (window) window->m_commandWidget->appendHistory(QObject::tr("Could not complete the imported drawing."));
            }
            if (window && !window->hasPendingImports()) window->clearStartupImportSelection();
        });
    if (!started) {
        m_pendingImports.removeAll(pending);
        delete session;
        m_commandWidget->appendHistory(tr("Could not start importing '%1'.").arg(fileName));
    }
    return started;
}

void QC_ApplicationWindow::completeOpenedDrawing(QC_MDIWindow* w, const QString& fileName, bool legacyUtf8) {
    // update recent files menu:
    m_recentFilesList->add(fileName);
    m_openedFiles.push_back(fileName);

    if (m_mdiAreaCAD->viewMode() == QMdiArea::TabbedView) {
        const QList<QTabBar*> tabBarList = m_mdiAreaCAD->findChildren<QTabBar*>();
        QTabBar* tabBar = tabBarList.at(0);
        if (tabBar != nullptr) {
            tabBar->setExpanding(false);
            tabBar->setTabToolTip(tabBar->currentIndex(), fileName);
        }
    }
    else {
        doArrangeWindows(RS2::CurrentMode);
    }

    doActivate(w);

    updateWidgetsAsDocumentLoaded(w);

    const auto graphicView = w->getGraphicView();
    const auto graphic = graphicView->getGraphic(true);
    const bool modifiedBeforeZoom = graphic && graphic->isModified();
    autoZoomAfterLoad(graphicView);
    if (graphic) graphic->setModified(modifiedBeforeZoom);
    int blocksWithGeometry = maybeSurfaceBlocksDock(graphic);
    QString message;
    int messageTimeout = 0;
    if (legacyUtf8) {
      message = tr("Loaded with legacy LibreCAD UTF-8 recovery: %1. "
                   "Use Save As to save a corrected copy. Mixed encodings and raw "
                   "metadata are not guaranteed to recover correctly.").arg(fileName);
      if (blocksWithGeometry > 0) {
        message += tr(" Modelspace is empty; %n block(s) in the Blocks dock contain geometry.",
                      "", blocksWithGeometry);
      }
      m_commandWidget->appendHistory(message);
      messageTimeout = 10000;
    } else if (blocksWithGeometry > 0) {
      message = tr("Loaded %1 — modelspace is empty; %n block(s) in the Blocks "
                   "dock contain geometry.",
                   "", blocksWithGeometry)
                    .arg(fileName);
      messageTimeout = 8000;
    } else {
      message = tr("Loaded document: ") + fileName;
      messageTimeout = 2000;
    }
    showStatusMessage(message, messageTimeout);

}

void QC_ApplicationWindow::notifyCurrentDrawingOptionsChanged() {
    const auto graphicView = getCurrentGraphicView();
    RS_Graphic* graphic = graphicView->getGraphic(true);
    updateCoordinateWidgetFormat();
    m_quickInfoWidget->updateFormats();
    m_propertySheetWidget->updateFormats();
    m_anglesBasisWidget->update(graphic);
    m_relativeZeroCoordinatesWidget->updateFormats();
    m_ucsListWidget->reload();
    m_namedViewsWidget->reload();
    graphicView->loadSettings();
    m_penToolBar->refreshLineTypes(graphic->getLineTypeList());
    graphic->update();
    graphicView->redraw();
    graphicView->repaint();
}

void QC_ApplicationWindow::refreshDrawingLineTypes(const RS_Graphic& graphic) const {
    const auto* graphicView = getCurrentGraphicView();
    if (graphicView != nullptr && graphicView->getGraphic(true) == &graphic) {
        m_penToolBar->refreshLineTypes(graphic.getLineTypeList());
    }
}

void QC_ApplicationWindow::changeDrawingOptions(const int tabToShowIndex) {
    // Actions such as Dimension Styles call this straight, not through the action handler, and
    // a start whose files all failed to open leaves them enabled: without a drawing there is
    // nothing to show.
    const auto graphicView = getCurrentGraphicView();
    if (graphicView == nullptr) {
        return;
    }
    RS_Graphic* graphic = graphicView->getGraphic(true);
    if (graphic == nullptr) {
        return;
    }

    const int dialogResult = m_dlgHelpr->requestOptionsDrawingDialog(*graphic, tabToShowIndex);
    if (dialogResult == QDialog::Accepted) {
        notifyCurrentDrawingOptionsChanged();
        // fixme - sand - emit signal?
    }
    else {
    }
}

void QC_ApplicationWindow::openFile(const QString& fileName) {
    openFile(fileName, RS2::FormatUnknown);
}

/**
 * Menu file -> save.
 */
void QC_ApplicationWindow::slotFileSave() {
    if (doSave(getCurrentMDIWindow())) {
        m_recentFilesList->updateRecentFilesMenu();
    }
}

/**
 * Menu file -> save as.
 */
void QC_ApplicationWindow::slotFileSaveAs() {
    if (doSave(getCurrentMDIWindow(), true)) {
        m_recentFilesList->updateRecentFilesMenu();
    }
}

bool QC_ApplicationWindow::doSaveAllFiles() {
    QC_MDIWindow* current = getCurrentMDIWindow();
    bool result{true};
    for (const auto w : std::as_const(m_windowList)) {
        if (w != nullptr && w->isModified()) {
            result = doSave(w);
            if (!result) {
                showStatusMessage(tr("Save All cancelled"), 2000);
                break;
            }
        }
    }
    doActivate(current);
    m_recentFilesList->updateRecentFilesMenu();
    return result;
}

void QC_ApplicationWindow::slotFileSaveAll() {
    doSaveAllFiles();
}

/**
 * Autosave.
 */
void QC_ApplicationWindow::autoSaveCurrentDrawing() {
    RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): begin");
    if (!LC_GET_ONE_BOOL("Defaults", "AutoBackupDocument", true)) {
        RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): AutoBackupDocument disabled");
        startAutoSaveTimer(false);
        return;
    }

    const QC_MDIWindow* w = getCurrentMDIWindow();
    RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): current window=%p",
                    static_cast<const void*>(w));
    if (w != nullptr) {
        QString autosaveFileName;
        RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): calling autoSaveDocument");
        if (w->autoSaveDocument(autosaveFileName)) {
            RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): auto-save succeeded, file='%s'",
                            autosaveFileName.toLatin1().data());
            showStatusMessage(tr("Auto-saved drawing"), 2000);
        }
        else {
            RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): auto-save failed, file='%s'",
                            autosaveFileName.toLatin1().data());
            // error
            m_autosaveTimer->stop();
            QMessageBox::information(this, QMessageBox::tr("Warning"),
                                     tr("Cannot auto-save the file\n%1\nPlease check the permissions.\n" "Auto-save disabled.").arg(
                                         autosaveFileName), QMessageBox::Ok);
            showStatusMessage(tr("Auto-saving failed"), 2000);
        }
    } else {
        RS_DEBUG->print("QC_ApplicationWindow::autoSaveCurrentDrawing(): no current window");
    }
}

void QC_ApplicationWindow::showStatusMessage(const QString& msg, [[maybe_unused]] const int timeout) const {
    commandMessage(msg);
}

void QC_ApplicationWindow::initCompleted() {
    enableFileActions();
}

void QC_ApplicationWindow::slotFileExport() {
    const auto* w = getCurrentMDIWindow();
    if (w != nullptr) {
        const auto graphic = w->getGraphic();
        if (graphic != nullptr) {
            const QString currentDocumentFileName = w->getFileName();
            const LC_ExportToImageService exportService(this, m_dlgHelpr.get());
            exportService.exportGraphicsToImage(graphic, currentDocumentFileName);
        }
    }
}

/**
 * Called when a sub window is about to close.
 * If modified, show the Save/Close/Cancel dialog, then do the request.
 * If a save is needed but the user cancels, the window is not closed.
 */
void QC_ApplicationWindow::closeWindow(QC_MDIWindow* win) {
    if (win != nullptr) {
        bool cancel = false;
        const bool hasParent = win->getParentWindow() != nullptr;
        if (win->isModified() && !hasParent) {
            // fixme - sand - files - simplify the logic there
            switch (showCloseDialog(win)) {
                case QG_ExitDialog::Save:
                    cancel = !doSave(win);
                    break;
                case QG_ExitDialog::Cancel:
                    cancel = true;
                    break;
                default:
                    break;
            }
        }
        if (!cancel) {
            doClose(win);
            doArrangeWindows(RS2::CurrentMode);
        }
    }
}

bool QC_ApplicationWindow::doCloseAllFiles() {
    bool hasParent(false);
    QC_MDIWindow::SaveOnClosePolicy policy = QC_MDIWindow::SaveOnClosePolicy::ASK;
    // doClose() removes windows from m_windowList, a parent's block editors
    // too, and processEvents() below may already destroy them: iterate over a
    // copy, and skip a window once it is no longer listed.
    const QList<QC_MDIWindow*> windows = m_windowList;
    for (const auto w : windows) {
        if (w != nullptr && m_windowList.contains(w)) {
            hasParent = w->getParentWindow() != nullptr;
            if (w->isModified() && !hasParent && policy == QC_MDIWindow::SaveOnClosePolicy::ASK) {
                doActivate(w);
                switch (showCloseDialog(w, m_windowList.count() > 1)) {
                    case QG_ExitDialog::DontSaveAll:
                        policy = QC_MDIWindow::SaveOnClosePolicy::DONT_SAVE;
                        break;
                    case QG_ExitDialog::DontSave:
                        w->setSaveOnClosePolicy(QC_MDIWindow::SaveOnClosePolicy::DONT_SAVE);
                        break;
                    case QG_ExitDialog::SaveAll:
                        policy = QC_MDIWindow::SaveOnClosePolicy::SAVE;
                        break;
                    case QG_ExitDialog::Save: {
                        w->setSaveOnClosePolicy(QC_MDIWindow::SaveOnClosePolicy::SAVE);
                        if (!doSave(w)) {
                            showStatusMessage(tr("Close All cancelled"), 2000);
                            return true;
                        }
                        break;
                    }
                    case QG_ExitDialog::Cancel:
                        showStatusMessage(tr("Close All cancelled"), 2000);
                        return true;
                    default:
                        break;
                }
            }
            if (policy != QC_MDIWindow::SaveOnClosePolicy::ASK) {
                w->setSaveOnClosePolicy(policy);
            }
            doClose(w);
            if (w->getSaveOnClosePolicy() == QC_MDIWindow::SaveOnClosePolicy::CANCEL) {
                // this may occur if window contains new untitled document. In such case, the user will be
                // prompted to enter the name of the document via save dialog - and here it is possible to cancel
                // save - so cancelling save for new doc affects the process of all windows save.
                showStatusMessage(tr("Close All cancelled"), 2000);
                return true;
            }
            doArrangeWindows(RS2::CurrentMode);
        }
        qApp->processEvents(QEventLoop::AllEvents, 1000);
    }
    return false;
}

/**
 * File > Close All - loop through all open windows, and close them.
 * Prompt user to save changes for modified documents.  If the user cancels
 * the remaining unsaved documents will not be closed.
 *
 * @return true success
 * @return false the user cancelled.
 */
void QC_ApplicationWindow::slotFileCloseAll() {
    doCloseAllFiles();
}

void QC_ApplicationWindow::slotFilePrintPDF() {
    doPrint(LC_Printing::PrinterType::PDF);
}

/**
 * Menu file -> print.
 */
void QC_ApplicationWindow::slotFilePrint() {
    doPrint(LC_Printing::PrinterType::Printer);
}

void QC_ApplicationWindow::doPrint(const LC_Printing::PrinterType printerType) {
    QC_MDIWindow* w = getCurrentMDIWindow();
    if (w == nullptr) {
        return;
    }

    // Avoid printing without print preview
    if (!w->getGraphicView()->isPrintPreview()) {
        slotFilePrintPreview(true);
        return;
    }

    const RS_Graphic* graphic = w->getDocument()->getGraphic();
    if (graphic != nullptr) {
        LC_Printing::print(*w, printerType);
    }
}

bool QC_ApplicationWindow::closePrintPreview(QC_MDIWindow* parent) {
    const QG_GraphicView* graphicView = parent->getGraphicView();
    if (graphicView->isPrintPreview()) {
        graphicView->hideOptions();
        RS_DEBUG->print("QC_ApplicationWindow::slotFilePrintPreview(): close");
        updateActionsAndWidgetsForPrintPreview(false);
        doClose(parent);
        doArrangeWindows(RS2::CurrentMode);
        return true;
    }
    return false;
}

void QC_ApplicationWindow::openPrintPreview(QC_MDIWindow* parent) {
    // look for an existing print preview:
    QC_MDIWindow* existingPrintPreview = parent->getPrintPreview();

    if (existingPrintPreview != nullptr) {
        doActivate(existingPrintPreview);
        doArrangeWindows(RS2::CurrentMode);
        updateActionsAndWidgetsForPrintPreview(true);
    }
    else {
        if (!parent->getGraphicView()->isPrintPreview()) {
            auto* w = new QC_MDIWindow(parent->getDocument(), m_mdiAreaCAD, true, m_actionContext);
            m_mdiAreaCAD->addSubWindow(w);
            parent->addChildWindow(w);

            const bool draftMode = LC_GET_ONE_BOOL("Appearance", "DraftMode");
            setupMDIWindowTitleByFile(w, parent->getFileName(), draftMode, true);

            w->setWindowIcon(QIcon(":/icons/document.lci"));
            QG_GraphicView* view = w->getGraphicView();
            view->setDeviceName(LC_GET_ONE_STR("Hardware", "Device", "Mouse"));
            const auto printPreviewAction = new RS_ActionPrintPreview(m_actionContext);
            printPreviewAction->postCreateInit();
            view->setDefaultAction(printPreviewAction); // fixme - sand - is it correct for preview?

            // fixme - view_connect_ok
             connect(view, &RS_GraphicView::currentActionChanged, this, &QC_ApplicationWindow::onViewCurrentActionChanged);

            // only graphics offer block lists, blocks don't
            /*RS_DEBUG->print("  adding listeners");*/

            doActivate(w);
            doArrangeWindows(RS2::CurrentMode);

            view->zoomAuto(false);
            RS_Graphic* graphic = w->getDocument()->getGraphic();
            if (graphic != nullptr) {
                const auto plotSettings = graphic->getPlotSettings();
                const bool manual = plotSettings->isPaperScaleFixed() || plotSettings->hasManualPrintLayout();

                // The preview action has already fitted automatic drawings.
                if (manual && plotSettings->isBiggerThanPaper(graphic->getPrintSize())) {
                    RS_DEBUG->print("%s: don't call zoomPage()", __func__);
                }
                else {
                    RS_DEBUG->print("%s: call zoomPage()", __func__);
                    view->getViewPort()->zoomPage();
                }
            }
            updateActionsAndWidgetsForPrintPreview(true);
        }
    }
}

void QC_ApplicationWindow::slotFilePrintPreview(const bool on) {
    QC_MDIWindow* parent = getCurrentMDIWindow();
    if (parent == nullptr) {
        return;
    }

    if (on) {
        openPrintPreview(parent);
    }
    else {
        RS_DEBUG->print("QC_ApplicationWindow::slotFilePrintPreview(): off");
        closePrintPreview(parent);
    }
}

/**
 * Menu file -> quit.
 */
void QC_ApplicationWindow::slotFileQuit() {
    qApp->quit(); // signal handler closeEvent() will take care of modifications
}

/**
 * Shows / hides the grid.
 *
 * @param toggle true: show, false: hide.
 */
void QC_ApplicationWindow::slotViewGrid(const bool toggle) {
    const QC_MDIWindow* m = getCurrentMDIWindow();
    if (m != nullptr) {
        RS_Graphic* g = m->getGraphic();
        if (g != nullptr) {
            g->setGridOn(toggle);
            g->getSelection()->fireSelectionChanged();
        }
    }
    updateGrids();
    redrawAll();
}

/**
 * Enables / disables the draft mode.
 *
 * @param toggle true: enable, false: disable.
 */
void QC_ApplicationWindow::slotViewDraft(bool toggle) {
    LC_SET_ONE("Appearance", "DraftMode", toggle);
    // fixme - sand - files - probably just rely on signal??

    doForEachWindowGraphicView([toggle, this](QG_GraphicView* gv, QC_MDIWindow* w) {
        // fixme - sand - files - probably just rely on signal??
        gv->setDraftMode(toggle);
        const QString fileName = w->getFileName();
        setupMDIWindowTitleByFile(w, fileName, toggle, gv->isPrintPreview());
    });
    emit draftChanged(toggle);
    redrawAll();
}

void QC_ApplicationWindow::slotShowEntityDescriptionOnHover(bool toggle) {
    doForEachWindowGraphicView([toggle](QG_GraphicView* gv, [[maybe_unused]] QC_MDIWindow* w) {
        // fixme - sand - files - probably just rely on signal??
        gv->setShowEntityDescriptionOnHover(toggle);
    });
    emit showEntityDescriptionOnHoverChanged(toggle);
    redrawAll();
}

void QC_ApplicationWindow::slotViewDraftLines(bool toggle) {
    LC_SET_ONE("Appearance", "DraftLinesMode", toggle);
    doForEachWindowGraphicView([toggle](const QG_GraphicView* gv, [[maybe_unused]] QC_MDIWindow* w) {
        // fixme - sand - files - probably just rely on signal??
        gv->setDraftLinesMode(toggle);
    });
    emit draftLinesChanged(toggle);
    redrawAll();
}

void QC_ApplicationWindow::slotViewAntialiasing(bool toggle) {
    LC_SET_ONE("Appearance", "Antialiasing", toggle);

    doForEachSubWindowGraphicView([toggle](const QG_GraphicView* gv, [[maybe_unused]] QC_MDIWindow* w) {
        // fixme - sand - files - probably just rely on signal??
        gv->setAntialiasing(toggle);
    });
    emit antialiasingChanged(toggle);
    redrawAll();
}

/**
 * Updates all grids of all graphic views.
 */
void QC_ApplicationWindow::updateGrids() const {
    doForEachSubWindowGraphicView([](QG_GraphicView* gv, [[maybe_unused]] QC_MDIWindow* w) {
        gv->loadSettings();
        gv->redraw(RS2::RedrawGrid);
    });
}

/**
 * Shows / hides the status bar.
 *
 * @param toggle true: show, false: hide.
 */
void QC_ApplicationWindow::slotViewStatusBar(const bool toggle) {
    statusBar()->setVisible(toggle);
    LC_SET_ONE("Appearance", "StatusBarVisible", toggle);
}

void QC_ApplicationWindow::slotViewGridOrtho(const bool toggle) {
    m_gridViewInvoker->setGridView(toggle, false, RS2::IsoGridViewType::Ortho);
}

void QC_ApplicationWindow::slotViewGridIsoLeft(const bool toggle) {
    m_gridViewInvoker->setGridView(toggle, true, RS2::IsoGridViewType::IsoLeft);
}

void QC_ApplicationWindow::slotViewGridIsoRight(const bool toggle) {
    m_gridViewInvoker->setGridView(toggle, true, RS2::IsoGridViewType::IsoRight);
}

void QC_ApplicationWindow::slotViewGridIsoTop(const bool toggle) {
    m_gridViewInvoker->setGridView(toggle, true, RS2::IsoGridViewType::IsoTop);
}

void QC_ApplicationWindow::updateGridViewActions(const bool isometric, const RS2::IsoGridViewType type) const {
    m_gridViewInvoker->updateGridViewActions(isometric, type);
}

void QC_ApplicationWindow::slotOptionsShortcuts() {
    LC_ActionsShortcutsDialog dlg(this, m_actionGroupManager.get());
    dlg.exec();
}

void QC_ApplicationWindow::rebuildMenuIfNecessary() const {
    m_menuFactory->recreateMainMenuIfNeeded(menuBar());
}

/**
 * Shows the dialog for general application preferences.
 */
void QC_ApplicationWindow::slotOptionsGeneral() {
    const int dialogResult = m_dlgHelpr->showGeneralOptionsDialog();
    if (dialogResult == QDialog::Accepted) {
        m_actionOptionsManager->update();
        if (m_actionHandler != nullptr) {
            if (const auto currentAction = m_actionHandler->getCurrentAction()) {
                currentAction->refreshBySettings();
            }
        }
        // fixme - check this signal, probably it's better to rely on settings change
        const bool hideRelativeZero = LC_GET_ONE_BOOL("Appearance", "hideRelativeZero");
        emit signalEnableRelativeZeroSnaps(!hideRelativeZero);

        const bool antialiasing = LC_GET_ONE_BOOL("Appearance", "Antialiasing", false);
        emit antialiasingChanged(antialiasing);

        m_statusbarManager->loadSettings();
        onCADTabBarIndexChanged(0); // force update if settings changed

        doForEachSubWindowGraphicView([this](QG_GraphicView* gv, const QC_MDIWindow* w) {
            gv->loadSettings();
            if (w == m_activeMdiSubWindow) {
                gv->redraw();
            }
        });

        // fixme - sand - consider emitting signal on properties change instead of processing changes there
        m_infoCursorSettingsManager->loadFromSettings();
        rebuildMenuIfNecessary();
    }
    fireCurrentActionIconChanged(nullptr);
}

void QC_ApplicationWindow::slotImportBlock() {
    if (getCurrentMDIWindow() == nullptr) {
        return;
    }

    const QString dxfPath = m_dlgHelpr->requestDrawingFileName().first;
    if (dxfPath.isEmpty()) {
        return;
    }

    // fixme - sand - files - rework - provide the user with error info?
    if (QFileInfo(dxfPath).isReadable()) {
        if (m_actionHandler != nullptr) {
            const std::shared_ptr<RS_ActionInterface> a = m_actionHandler->setCurrentAction(RS2::ActionLibraryInsert);
            if (a) {
                const auto action = static_cast<LC_ActionBlockLibraryInsert*>(a.get());
                action->setFile(dxfPath);
            }
            else {
                RS_DEBUG->print(RS_Debug::D_ERROR, "QC_ApplicationWindow::slotImportBlock:" "Cannot create action RS_ActionLibraryInsert");
            }
        }
    }
    else {
        RS_DEBUG->print(RS_Debug::D_ERROR, "QC_ApplicationWindow::slotImportBlock: Can't read file: '%s'", dxfPath.toLatin1().data());
    }
}

void QC_ApplicationWindow::showAboutWindow() const {
    m_dlgHelpr->showAboutWindow();
}

void QC_ApplicationWindow::openFilesOnStartup(QStringList& fileList, QSplashScreen* splash) const {
    m_lastFilesOpener->openLastOpenFiles(fileList, splash);
}

bool QC_ApplicationWindow::tryCloseAllBeforeExist() {
    m_lastFilesOpener->collectFilesList(m_windowList, m_activeMdiSubWindow);
    const bool mayExit = !doCloseAllFiles();

    if (mayExit) {
        m_lastFilesOpener->saveSettings();
        storeSettings();
    }
    return mayExit;
}

/**
 * Handle hotkeys. Don't let it to the default handler of Qt.
 * it will consume them also if a text field is active
 * which means it's impossible to enter a command.
 */
void QC_ApplicationWindow:: keyPressEvent(QKeyEvent* e) {
    const int key = e->key();
    switch (key) {
        case Qt::Key_Escape: {
            bool doDefaultProcessing = true;
            RS_GraphicView* graphicView = getCurrentGraphicView();
            if (graphicView != nullptr) {
                const auto currentAction = m_actionHandler->getCurrentAction();
                if (currentAction != nullptr) {
                    const RS2::ActionType actionType = currentAction->rtti();
                    if (RS2::isInteractiveInputAction(actionType)) {
                        graphicView->keyPressEvent(e);
                        e->accept();
                        doDefaultProcessing = false;
                    }
                    else if (currentAction->isVisualSnapApplicable() && currentAction->hasVisualSnap(true)) { // fixme - should we rely on hardcoded shortcut or it's better to use some action?
                        if (e->modifiers() && e->modifiers() & Qt::ShiftModifier) {
                            currentAction->removePreviousVisualSnapAddition();
                            e->accept();
                        } else {
                            currentAction->stopVisualSnap();
                            e->accept();
                        }
                        doDefaultProcessing = false;
                    }
                }
            }
            if (doDefaultProcessing) {
                slotKillAllActions();
                e->accept();
            }
            break;
        }
        /* Fixme - keyboard
         * it might be better to to use backspace instead of SHIFT+ESC?
         * Yet using Backspace may clash with command widget - so let it be commented until Cms will be reworked
         *case Qt::Key_Backspace: {
            RS_GraphicView* graphicView = getCurrentGraphicView();
            if (graphicView != nullptr) {
                const auto currentAction = m_actionHandler->getCurrentAction();
                if (currentAction != nullptr) {
                    if (currentAction->hasVisualSnap()) {
                        currentAction->removePrevioustVisualSnapAddition();
                        e->accept();
                    }
                }
            }
            break;
        }*/
        case Qt::Key_Return:
        case Qt::Key_Enter:
            // slotKillAllActions();
            onEnterKey();
            e->accept();
            break;

        case Qt::Key_Plus:
        case Qt::Key_Equal:
            m_actionHandler->setCurrentAction(RS2::ActionZoomIn);
            e->accept();
            break;

        case Qt::Key_Minus:
            m_actionHandler->setCurrentAction(RS2::ActionZoomOut);
            e->accept();
            break;
        case Qt::Key_Shift:
        case Qt::Key_Control:
        case Qt::Key_Meta:
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Tab:{
            RS_GraphicView* graphicView = getCurrentGraphicView();
            if (graphicView != nullptr) {
                QWidget* focusWidget = QApplication::focusWidget();
                const bool focuseNotInLineEdit = dynamic_cast<QLineEdit*>(focusWidget) == nullptr;
                if (focuseNotInLineEdit || true) {
                    graphicView->keyPressEvent(e);
                    if (!e->isAccepted()) {
                        if (key == Qt::Key_Shift || key == Qt::Key_Control) {
                            e->accept();
                        }
                    }
                }
            }
            [[fallthrough]];
        }
        default:
            e->ignore();
            // fixme - tmp-end
            RS_DEBUG->print("QC_ApplicationWindow::KeyPressEvent: IGNORED");
            break;
    }

    if (e->isAccepted()) {
        RS_DEBUG->print("QC_ApplicationWindow::KeyPressEvent: Accepted");
        return;
    }

    QMainWindow::keyPressEvent(e);
}

void QC_ApplicationWindow::keyReleaseEvent(QKeyEvent* e) {
    // The canvas normally has no keyboard focus. Keep its zoom preview in sync
    // when the modifier is released before the mouse moves again.
    if (e->key() == Qt::Key_Control || e->key() == Qt::Key_Meta) {
        auto* action = m_actionHandler ? m_actionHandler->getCurrentAction() : nullptr;
        if (action && action->rtti() == RS2::ActionZoomWindow) {
            action->keyReleaseEvent(e);
        }
    }
    QMainWindow::keyReleaseEvent(e);
}

void QC_ApplicationWindow::relayAction(QAction* q_action) {
    const auto view = getCurrentGraphicView();
    if (view == nullptr) {
        // this is possible if there are not open windows at all
        // when switching back to LibreCAD from another program
        // occasionally no drawings are activated
        qWarning("relayAction: graphicView is nullptr");
        return;
    }

    auto* graphicView = static_cast<QG_GraphicView*>(view);

    if (q_action == nullptr) {
        if (graphicView->isPrintPreview()) {
            q_action = getAction("FilePrintPreview");
        }
    }

    if (q_action != nullptr) {
        bool setAsCurrentActionInView = true;
        const auto property = q_action->property("_SetAsCurrentActionInView");
        if (property.isValid()) {
            setAsCurrentActionInView = property.toBool();
        }

        if (setAsCurrentActionInView) {
            graphicView->setCurrentQAction(q_action);
        }

        const QString commands(q_action->data().toString());
        if (!commands.isEmpty()) {
            const QString title(q_action->text().remove("&"));
            m_commandWidget->appendHistory(title + " : " + commands);
        }
    }

    fireCurrentActionIconChanged(q_action);
}

/**
 * Called by Qt after a toolbar or dockwidget right-click.
 * See QMainWindow::createPopupMenu() for more information.
 */
QMenu* QC_ApplicationWindow::createPopupMenu() {
    return m_menuFactory->createMainWindowPopupMenu();
}

void QC_ApplicationWindow::toggleFullscreen(const bool checked) {
    checked ? showFullScreen() : showMaximized();
    LC_SET_ONE("Appearance", "FullscreenMode", checked);
}

void QC_ApplicationWindow::toggleMainMenu(const bool toggle) {
    menuBar()->setVisible(toggle);
    LC_SET_ONE("Appearance", "MainMenuVisible", toggle);
}

void QC_ApplicationWindow::slotFileOpenRecent(const QAction* action) {
    const auto variant = action->data();
    if (variant.isValid()) {
        const QString fileName = variant.toString();
        openFile(fileName, RS2::FormatUnknown);
    }
}

/**
 * This slot manipulates the widget options dialog,
 * and reads / writes the associated settings.
 */
void QC_ApplicationWindow::widgetOptionsDialog() {
    if (m_dlgHelpr->showWidgetOptionsDialog()) {
        fireWidgetSettingsChanged();
    }
}

bool QC_ApplicationWindow::loadStyleSheet(const QString& path) const {
    return m_styleHelper->loadStyleSheet(path);
}

QStringList QC_ApplicationWindow::getBundledStyleSheets() const {
    return m_styleHelper->getBundledStyleSheets();
}

void QC_ApplicationWindow::reloadStyleSheet() {
    m_styleHelper->reloadStyleSheet();
}

bool QC_ApplicationWindow::eventFilter(QObject* obj, QEvent* event) {
    if (!m_dockLayoutApplying && !m_dockFitRunning && obj == m_mdiAreaCAD && event->type() == QEvent::Resize)
        scheduleDockFit();
    if (auto* dock = qobject_cast<QDockWidget*>(obj);
        dock && event->type() == QEvent::Close && !m_dockLayoutApplying) {
        m_requestedDockVisibility[dock->objectName()] = false;
        if (m_priorityDockName == dock->objectName()) m_priorityDockName.clear();
        scheduleDockFit();
    }
    if (auto* dock = qobject_cast<QDockWidget*>(obj);
        dock && dock->isFloating() && !m_dockLayoutApplying && !m_dockFitRunning
        && (event->type() == QEvent::Show || event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
        scheduleDockFit();
    }
    if (!m_dockLayoutApplying && !m_dockFitRunning &&
        (qobject_cast<QToolBar*>(obj) || obj == statusBar() || obj == menuBar()) &&
        (event->type() == QEvent::Show || event->type() == QEvent::Hide ||
         event->type() == QEvent::Resize)) {
        scheduleDockFit();
    }
    if (QEvent::FileOpen == event->type()) {
        const auto* openEvent = static_cast<QFileOpenEvent*>(event);
        openFile(openEvent->file(), RS2::FormatUnknown);
        return true;
    }
    return QObject::eventFilter(obj, event);
}

void QC_ApplicationWindow::showEvent(QShowEvent* event) {
    LC_MDIApplicationWindow::showEvent(event);
    if (!m_screenSignalsConnected) {
        m_screenSignalsConnected = true;
        const auto watchScreen = [this](QScreen* screen) {
            if (screen) connect(screen, &QScreen::availableGeometryChanged,
                                this, [this](const QRect&) { scheduleDockFit(); });
        };
        for (QScreen* screen : QGuiApplication::screens()) watchScreen(screen);
        connect(qApp, &QGuiApplication::screenAdded, this, [this, watchScreen](QScreen* screen) {
            watchScreen(screen);
            scheduleDockFit();
        });
        connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen*) { scheduleDockFit(); });
        if (windowHandle()) connect(windowHandle(), &QWindow::screenChanged,
                                    this, [this](QScreen*) { scheduleDockFit(); });
    }
    scheduleDockFit();
}

void QC_ApplicationWindow::resizeEvent(QResizeEvent* event) {
    LC_MDIApplicationWindow::resizeEvent(event);
    if (!m_dockFitRunning && !m_dockLayoutApplying) m_priorityDockName.clear();
    scheduleDockFit();
}

void QC_ApplicationWindow::onViewCurrentActionChanged(const RS2::ActionType actionType) {
    if (actionType != RS2::ActionNone && actionType != RS2::ActionDefault) {
        const auto qAction = m_actionGroupManager->getActionByType(actionType);
        relayAction(qAction);
    }
    else {
        fireCurrentActionIconChanged(nullptr);
    }
}

void QC_ApplicationWindow::updateGridStatus(const QString& status) const {
    m_gridStatusWidget->setBottomLabel(status);
}

void QC_ApplicationWindow::showDeviceOptions() {
    m_dlgHelpr->showDeviceOptions();
}

void QC_ApplicationWindow::updateDevice(const QString& device) {
    LC_SET_ONE("Hardware", "Device", device);
    for (const auto& win : std::as_const(m_windowList)) {
        win->getGraphicView()->setDeviceName(device);
    }
}

void QC_ApplicationWindow::saveNamedView() {
    m_namedViewsWidget->addNewView();
}

void QC_ApplicationWindow::saveWorkspace(const bool on) {
    m_workspacesInvoker->saveWorkspace(on);
}

void QC_ApplicationWindow::fillWorkspacesList(QList<QPair<int, QString>>& list) const {
    m_workspacesInvoker->fillWorkspacesList(list);
}

void QC_ApplicationWindow::applyWorkspaceById(const int id) const {
    m_workspacesInvoker->applyWorkspaceById(id);
}

void QC_ApplicationWindow::removeWorkspace(const bool on) {
    m_workspacesInvoker->removeWorkspace(on);
}

void QC_ApplicationWindow::restoreWorkspace(const bool on) {
    m_workspacesInvoker->restoreWorkspace(on);
}

void QC_ApplicationWindow::restoreNamedView1() {
    doRestoreNamedView(1);
}

void QC_ApplicationWindow::restoreNamedView2() {
    doRestoreNamedView(2);
}

void QC_ApplicationWindow::restoreNamedView3() {
    doRestoreNamedView(3);
}

void QC_ApplicationWindow::restoreNamedView4() {
    doRestoreNamedView(4);
}

void QC_ApplicationWindow::restoreNamedViewCurrent() {
    m_namedViewsWidget->restoreSelectedView();
}

void QC_ApplicationWindow::restoreNamedView5() {
    doRestoreNamedView(5);
}

void QC_ApplicationWindow::restoreNamedView(const QString& viewName) const {
    m_namedViewsWidget->restoreView(viewName);
}

void QC_ApplicationWindow::doRestoreNamedView(const int i) const {
    m_namedViewsWidget->restoreView(i);
}

void QC_ApplicationWindow::invokeToolbarCreator() {
    m_creatorInvoker->invokeToolbarCreator();
}

void QC_ApplicationWindow::invokeMenuCreator() {
    m_creatorInvoker->invokeMenuCreator();
}

void QC_ApplicationWindow::changeEvent([[maybe_unused]] QEvent* event) {
    if (event->type() == QEvent::WindowStateChange) scheduleDockFit();
    // returning to LC via Command+Tab won't always activate a subwindow #821

#if defined(Q_OS_MACOS)
    if (event->type() == QEvent::ActivationChange) {
        if (isActiveWindow()) {
            // A drawing may have closed or changed while a floating dock had focus.
            if (m_currentSubWindow && !m_mdiAreaCAD->activeSubWindow()
                && m_mdiAreaCAD->subWindowList().contains(m_currentSubWindow)) {
                m_mdiAreaCAD->setActiveSubWindow(m_currentSubWindow);
            }
        }
        else {
            m_currentSubWindow = m_mdiAreaCAD->currentSubWindow();
        }
    }
#endif
}

void QC_ApplicationWindow::invokeLicenseWindow() const {
    m_dlgHelpr->showLicenseWindow();
}

void QC_ApplicationWindow::showBlockActivated(const RS_Block* block) const {
    if (block != nullptr) {
        m_blockWidget->activateBlock(const_cast<RS_Block*>(block));
    }
}

QAction* QC_ApplicationWindow::getAction(const QString& actionName) const {
    return m_actionGroupManager->getActionByName(actionName);
}

void QC_ApplicationWindow::commandMessage(const QString& msg) const {
   m_commandWidget->appendHistory(msg);
}

LC_ActionGroup* QC_ApplicationWindow::getActionGroup(const QString& groupName) const {
    return m_actionGroupManager->getActionGroup(groupName);
}

// todo - think later about staying with signal-slot approach... current one is too explicit
void QC_ApplicationWindow::updateActionsAndWidgetsForPrintPreview(const bool printPreviewOn) {
    const bool enable = !printPreviewOn;
    enableWidgets(enable);
    for (const auto a : std::as_const(m_actionsToDisableInPrintPreviewList)) {
        if (a->isEnabled() != enable) {
            a->setEnabled(enable);
        }
    }
    if (enable) {
        // enabling the layer actions above overrode the lock actions the layer list had disabled
        m_layerWidget->updateLockActions();
    }
    enableWidgetList(enable, {
                         m_coordinateWidget,
                         m_selectionWidget,
                         m_activeLayerNameWidget,
                         m_gridStatusWidget,
                         m_relativeZeroCoordinatesWidget
                     });

    if (printPreviewOn) {
        m_mouseWidget->setActionIcon(QIcon());
        m_propertySheetWidget->setEnabled(true);
        m_propertySheetWidget->setCurrentQAction(getAction("FilePrintPreview"));
    }
    else {
        m_propertySheetWidget->setCurrentQAction(nullptr);
    }

    emit printPreviewChanged(printPreviewOn);
}

void QC_ApplicationWindow::enableWidgets(const bool enable) {
    enableWidgetList(enable, {
                         m_penPaletteWidget,
                         m_quickInfoWidget,
                         m_propertySheetWidget,
                         m_blockWidget,
                         m_penToolBar,
                         m_penWizard,
                         m_ucsListWidget,
                         m_ucsStateWidget,
                         m_anglesBasisWidget,
                         m_libraryWidget->getInsertButton(),
                         m_snapToolBar
                     });
    //  enableWidget(namedViewsWidget,enable);

    if (enable) {
        enableWidgetList(enable, {m_layerTreeWidget, m_layerWidget});
        // command widget should be enabled for print preview as it supports commands...
        // fixme - command widget should be aware of print preview mode and do not support other commands...
        enableWidget(m_commandWidget, enable);
    }
    // fixme - disable widgets from status bar ??
}

void QC_ApplicationWindow::fireIconsRefresh() {
    emit iconsRefreshed();
}

void QC_ApplicationWindow::fireWidgetSettingsChanged() {
    emit widgetSettingsChanged();
}

void QC_ApplicationWindow::fireCurrentActionIconChanged(QAction* actionIcon) {
    emit currentActionIconChanged(actionIcon);
}

void QC_ApplicationWindow::fireWorkspacesChanged() {
    const bool hasWorkspaces = m_workspacesInvoker->hasWorkspaces();
    emit workspacesChanged(hasWorkspaces);
}
