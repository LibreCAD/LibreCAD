/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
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

#ifndef QG_GRAPHICVIEW_H
#define QG_GRAPHICVIEW_H

#include <functional>

#include "lc_scrollmodel.h"
#include "lc_ucslist.h"
#include "rs.h"
#include "rs_blocklistlistener.h"
#include "rs_graphicview.h"
#include "rs_layerlistlistener.h"

class LC_RelativePointInputWidget;
struct LC_UCSMarkOptions;
class QEnterEvent;
class QG_ScrollBar;
class QGridLayout;
class QLabel;
class QMenu;
class QMouseEvent;
class LC_ActionContext;

/**
 * Fingerprint of the viewport state a scroll-model snapshot was built from:
 * {ox, oy, fx, fy, W, H, UCS}. Some paths change the viewport without notifying
 * (a silent VPORT restore, applyUCSAfterLoad, a keyboard zoom while a thumb is
 * held); when a scrollbar slot finds this key has changed since the snapshot
 * was taken, it rebases its origin before mapping the bar value (see
 * QG_GraphicView::rebaseScrollIfStale()).
 *
 * The UCS is fingerprinted by its comparable contents (whether one is active,
 * its origin and its X-axis angle), read directly off LC_GraphicViewport/
 * LC_CoordinatesMapper (hasUCS()/getUcsOrigin()/getXAxisAngle()) -- never via
 * LC_GraphicViewport::getCurrentUCS(), which heap-allocates a brand-new LC_UCS
 * on every call and would leak here, and whose address is never stable across
 * calls anyway (defeating equality while a UCS is active).
 */
struct LC_ScrollViewportKey {
    int ox = 0;
    int oy = 0;
    double fx = 0.0;
    double fy = 0.0;
    int w = 0;
    int h = 0;
    bool hasUcs = false;
    RS_Vector ucsOrigin;
    double ucsAngle = 0.0;

    bool operator==(const LC_ScrollViewportKey& other) const {
        if (ox != other.ox || oy != other.oy || fx != other.fx || fy != other.fy
            || w != other.w || h != other.h || hasUcs != other.hasUcs) {
            return false;
        }
        if (!hasUcs) {
            return true;
        }
        return ucsOrigin == other.ucsOrigin && ucsAngle == other.ucsAngle;
    }
    bool operator!=(const LC_ScrollViewportKey& other) const {
        return !(*this == other);
    }
};

/**
 * This is the Qt implementation of a widget which can view a 
 * graphic. 
 *
 * Instances of this class can be linked to layer lists using
 * addLayerListListener().
 */
class QG_GraphicView:   public RS_GraphicView,
                        public RS_LayerListListener,
                        public RS_BlockListListener,
                        public LC_UCSListListener{
    Q_OBJECT
public:
    void initRelativePointInputWidget();
    // fixme - sand - files - restore - what if action context is null?? As for hatch dialog?
    explicit QG_GraphicView(QWidget *parent,  RS_Document *doc = nullptr, LC_ActionContext* actionContext = nullptr);
    ~QG_GraphicView() override;

    int getWidth() const override;
    int getHeight() const override;
    void redraw(RS2::RedrawMethod method=RS2::RedrawAll, bool immediately = false) override;
    void adjustOffsetControls() override;
    void adjustZoomControls() override;
    void setMouseCursor(RS2::CursorType cursorType) override;
    void updateGridStatusWidget(QString text) override;
    void loadSettings() override;

    // Methods from RS_LayerListListener Interface:
    void layerEdited(RS_Layer*) override{
        redraw(RS2::RedrawDrawing);
    }
    void layerRemoved(RS_Layer*) override{
        redraw(RS2::RedrawDrawing);
    }

    void layerToggled(RS_Layer*) override;
    void layerActivated(RS_Layer *) override;

    /**
     * @brief setOffset
     * @param ox offset X
     * @param oy offset Y
     */
    void setOffset(int ox, int oy);

    void setAntialiasing(bool state) const;
    bool isAntialiasing() const;
    bool isDraftMode() const;
    void setDraftMode(bool dm);
    void setDraftLinesMode(bool mode) const;
    bool isDraftLinesMode() const;

    void setCursorHiding(bool state);
    void addScrollbars();
    bool hasScrollbars() const;
    /**
     * Gives the scrollbars (addScrollbars()) the distance tooltip, scrollBarToolTip().
     * For drawing windows; small previews (hatch, dimension style) do without.
     */
    void setScrollBarToolTips(bool enabled);
    /**
     * The tooltip of the horizontal (\p horizontal) or vertical bar: the drawing's and the
     * view's UCS range along that axis and where the drawing's range lies on it, e.g.
     * "Drawing X 0..100 · View X 1234.5..1336.8 · drawing's X range is 1134.5 to the left
     * (≈11.1 view widths)". Both ranges are computed when asked (the drawing's from the
     * same extents the scroll range uses), never cached. It says nothing about the other
     * axis. Empty (no tooltip) while the band setting, Appearance/ScrollBarContentBand, is off.
     */
    QString scrollBarToolTip(bool horizontal) const;
    void setCurrentQAction(QAction* q_action);
    QString obtainEntityDescription(RS_Entity* entity, RS2::EntityDescriptionLevel shortDescription) override;
    virtual void initView();
    const QString& getDeviceName() const {
        return m_device;
    }
    void setDeviceName(QString deviceName) {
        if (m_device != deviceName) {
            m_scroll = {};
            m_device = std::move(deviceName);
        }
    }
    const QList<QAction*>& getRecentActions() const {return m_recentActions;}
    LC_ActionContext* getActionContext() const {return m_actionContext;}
    void launchEditProperty(RS_Entity *entity) const;
    void keyPressEvent(QKeyEvent* e) override;
    void highlightUCSLocation(LC_UCS *ucs) override;
protected slots:
    void slotHScrolled(int value);
    void slotVScrolled(int value);
protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool invokeContextMenuForMouseEvent(QMouseEvent* e);
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    bool isMouseReleaseEventForDefaultAction(const QMouseEvent* event);
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    virtual bool proceedEvent(QEvent* event);
    void tabletEvent(QTabletEvent* e) override;
    void leaveEvent(QEvent*) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent*) override;
#else
    void enterEvent(QEvent*) override;
#endif
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    bool event(QEvent * event) override;
    void doZoom(RS2::ZoomDirection direction, const RS_Vector& center, double zoomFactor) const;
    void paintEvent(QPaintEvent *)override;
    void resizeEvent(QResizeEvent* e) override;
    void switchToAction(RS2::ActionType actionType, void* data = nullptr) const;
    RS_Entity* catchContextEntity(const QMouseEvent* event, RS_Vector& clickPos) const;
    void autoPanStep() const;
    void ucsHighlightStep();

    virtual void createViewRenderer();
    // For auto panning by the cursor close to the view border
    void startAutoPanTimer(const QMouseEvent *event);
    bool isAutoPan(const QMouseEvent* event) const;
    void deleteActionContext() const;
signals:
    void xbutton1_released();
    void gridStatusChanged(QString);
private:
    void zoomAtPointer(const QPointF& pos, double ratio, Qt::MouseButtons buttons);
    void refreshStretchWindow(const QPointF& pos, Qt::MouseButtons buttons);
    QString m_device;
    QList<QAction*> m_recentActions;

    //! Horizontal scrollbar.
    QG_ScrollBar* m_hScrollBar = nullptr;
    //! Vertical scrollbar.
    QG_ScrollBar* m_vScrollBar = nullptr;
    //! Layout used to fit in the view and the scrollbars.
    QGridLayout* m_layout = nullptr;
    //! CAD mouse cursor
    std::unique_ptr<QCursor> m_cursorCad;
    //! Delete mouse cursor
    std::unique_ptr<QCursor> m_cursorDel;
    //! Select mouse cursor
    std::unique_ptr<QCursor> m_cursorSelect;
    //! Magnifying glass mouse cursor
    std::unique_ptr<QCursor> m_cursorMagnifier;
    //! Hand mouse cursor
    std::unique_ptr<QCursor> m_cursorHand;

    double m_scrollZoomFactor = 1.137;

    struct TrackpadScroll {
        bool phased = false;
        bool smooth = false;
        QPoint remainder;
        QPointF zoomRemainder;
        qint64 source = -1;
    } m_scroll;
    QPointF trackpadDelta(const QWheelEvent* event, bool zoom);
    std::unique_ptr<LC_UCSMarkOptions> m_ucsMarkOptions;
    bool m_scrollbars{false};
    //! paint the drawing's extents as a band on the scrollbars (Appearance/ScrollBarContentBand)
    bool m_scrollBarContentBand{LC_ScrollModel::kContentBandDefault};
    bool m_cursorHiding{false};
    bool m_selectCursorHiding{false};
    bool m_invertZoomDirection{false};
    bool m_invertHorizontalScroll {false};
    bool m_invertVerticalScroll {false};
    bool m_allowScrollAndMoveAdjustByKeys{false};

    struct AutoPanData;
    std::unique_ptr<AutoPanData> m_panData;
    struct UCSHighlightData;
    std::unique_ptr<UCSHighlightData> m_ucsHighlightData;
    LC_ActionContext* m_actionContext {nullptr};

    void showEntityPropertiesDialog(RS_Entity *entity) const;
    void editAction(RS_Entity &entity) const;
    bool scrollContentExtents(RS_Vector& wcsMin, RS_Vector& wcsMax) const;
    void keepScrollbarsOnDrawingSide() const;
    LC_ScrollViewportKey rebaseScrollIfStale();
    LC_ScrollModel::State computeAxisState(bool isHorizontal, bool hasContent, const RS_Vector& ucsMin,
                                           const RS_Vector& ucsMax, const RS_Vector& factor, int ox, int oy,
                                           int width, int height) const;
    void driveScrollAxis(LC_ScrollModel::State& axisState, int value,
                         const std::function<int(double)>& applyViewStart, int LC_ScrollViewportKey::* keyField);
    void scheduleScrollResync();

    // Scrollbar state. The bars only display the viewport; they are updated under
    // QSignalBlocker and the per-axis snapshot maps bar values back to offsets.
    //! Re-entry guard: true while adjustOffsetControls() updates the bars, or while a
    //! scrollbar slot is driving the viewport (in which case no re-sync happens, so the
    //! range stays frozen). GUI-thread-only, like QWidget/QScrollBar themselves: this is
    //! a plain bool, not a mutex, and gives no thread safety at all -- it only prevents
    //! this class's own re-entrant calls on the one (GUI) thread it is ever touched from.
    bool m_scrollSyncing{false};
    LC_ScrollModel::State m_hScroll;
    LC_ScrollModel::State m_vScroll;
    //! the viewport state m_hScroll/m_vScroll were last built or rebased from
    LC_ScrollViewportKey m_scrollKey;
    //! a resync after a discrete bar step is queued (scheduleScrollResync())
    bool m_scrollResyncPending{false};
};

#endif
