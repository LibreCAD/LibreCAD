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

#include "rs_actionzoomwindow.h"

#include <cmath>
#include <optional>

#include <QKeyEvent>
#include <QMouseEvent>

#include "lc_graphicviewport.h"
#include "rs_debug.h"
#include "rs_preview.h"

struct RS_ActionZoomWindow::ActionData {
    bool snapping{false};
    std::optional<QPointF> cursor;
    RS_Vector v1;
    RS_Vector v2;
};

/**
 * Default constructor.
 *
 * @param actionContext
 * @param keepAspectRatio Keep the aspect ratio. true: the factors
 *          in x and y will stay the same. false Exactly the chosen
 *          area will be fit to the viewport.
 */
RS_ActionZoomWindow::RS_ActionZoomWindow(LC_ActionContext* actionContext, const bool keepAspectRatio)
    : RS_PreviewActionInterface("Zoom Window", actionContext, RS2::ActionZoomWindow), m_actionData(std::make_unique<ActionData>()),
      m_keepAspectRatio(keepAspectRatio) {
}

RS_ActionZoomWindow::~RS_ActionZoomWindow() = default;

void RS_ActionZoomWindow::init(const int status) {
    RS_DEBUG->print("RS_ActionZoomWindow::init()");

    RS_PreviewActionInterface::init(status);
    m_actionData.reset(new ActionData{});
    deleteSnapper();
}

bool RS_ActionZoomWindow::isSnapExpected() {
    return m_actionData && m_actionData->snapping;
}

RS_Vector RS_ActionZoomWindow::windowCorner(QMouseEvent* event) {
    m_actionData->cursor = event->position();
    const bool snapping = isControl(event);
    if (m_actionData->snapping && !snapping) {
        deleteInfoCursor();
    }
    m_actionData->snapping = snapping;
    if (m_actionData->snapping) {
        return snapPoint(event);
    }
    deleteSnapper();
    return snapFree(event);
}

void RS_ActionZoomWindow::keyPressEvent(QKeyEvent* e) {
    RS_PreviewActionInterface::keyPressEvent(e);
    refreshSnap(e);
}

void RS_ActionZoomWindow::keyReleaseEvent(QKeyEvent* e) {
    RS_PreviewActionInterface::keyReleaseEvent(e);
    refreshSnap(e);
}

void RS_ActionZoomWindow::refreshSnap(QKeyEvent* event) {
    if (!m_actionData->cursor || event->isAutoRepeat() ||
        (event->key() != Qt::Key_Control && event->key() != Qt::Key_Meta)) {
        return;
    }

    // The pointer can stay still while either of the two snap modifiers changes.
    auto modifiers = event->modifiers();
    const auto key = event->key() == Qt::Key_Control ? Qt::ControlModifier : Qt::MetaModifier;
    modifiers.setFlag(key, event->type() == QEvent::KeyPress);
    const auto pos = *m_actionData->cursor;
    const auto buttons = getStatus() == SetSecondCorner ? Qt::LeftButton : Qt::NoButton;
    QMouseEvent move(QEvent::MouseMove, pos, pos, Qt::NoButton, buttons, modifiers);
    if (isControl(&move) != m_actionData->snapping) {
        mouseMoveEvent(&move);
    }
}

void RS_ActionZoomWindow::doTrigger() {
    RS_DEBUG->print("RS_ActionZoomWindow::trigger()");
    if (m_actionData->v1.valid && m_actionData->v2.valid) {
        // Use the same axes as the preview and measure the drag in screen pixels.
        const RS_Vector point1 = toUCS(m_actionData->v1);
        const RS_Vector point2 = toUCS(m_actionData->v2);
        const RS_Vector delta = point2 - point1;
        if (std::abs(delta.x) >= RS_TOLERANCE && std::abs(delta.y) >= RS_TOLERANCE &&
            std::hypot(m_viewport->toGuiDX(delta.x), m_viewport->toGuiDY(delta.y)) > 5.) {
            m_viewport->zoomWindow(point1, point2, m_keepAspectRatio);
        }
    }
    init(SetFirstCorner);
}

void RS_ActionZoomWindow::mouseMoveEvent(QMouseEvent* e) {
    deletePreview();
    const auto snap = windowCorner(e);
    if (getStatus() == SetSecondCorner && m_actionData->v1.valid) {
        m_actionData->v2 = snap;

        const RS_Vector worldCorner1 = m_actionData->v1;
        const RS_Vector worldCorner3 = m_actionData->v2;

        RS_Vector worldCorner2, worldCorner4;
        calcRectCorners(worldCorner1, worldCorner3, worldCorner2, worldCorner4);

        m_preview->addRectangle(worldCorner1, worldCorner2, worldCorner3, worldCorner4);
    }
    drawPreview();
}

void RS_ActionZoomWindow::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        switch (getStatus()) {
            case SetFirstCorner:
                m_actionData->v1 = windowCorner(e);
                setStatus(SetSecondCorner);
                break;

            default:
                break;
        }
    }

    RS_DEBUG->print("RS_ActionZoomWindow::mousePressEvent(): %f %f", m_actionData->v1.x, m_actionData->v1.y);
}

void RS_ActionZoomWindow::onMouseLeftButtonRelease(const int status, const LC_MouseEvent* e) {
    RS_DEBUG->print("RS_ActionZoomWindow::mouseReleaseEvent()");
    if (status == SetSecondCorner) {
        m_actionData->v2 = e->isControl ? e->snapPoint : e->graphPoint;
        trigger();
    }
}

void RS_ActionZoomWindow::onMouseRightButtonRelease(const int status, [[maybe_unused]] const LC_MouseEvent* e) {
    RS_DEBUG->print("RS_ActionZoomWindow::mouseReleaseEvent()");
    if (status == SetSecondCorner) {
        deletePreview();
    }
    initPrevious(status);
}

void RS_ActionZoomWindow::updateActionPrompt() {
    RS_DEBUG->print("RS_ActionZoomWindow::updateMouseButtonHints()");

    switch (getStatus()) {
        case SetFirstCorner:
            updatePromptTRCancel(tr("Specify first edge"), MOD_CTRL(tr("Snap to drawing")));
            break;
        case SetSecondCorner:
            updatePromptTRBack(tr("Specify second edge"), MOD_CTRL(tr("Snap to drawing")));
            break;
        default:
            updatePrompt();
            break;
    }
}

RS2::CursorType RS_ActionZoomWindow::doGetMouseCursor([[maybe_unused]] int status) {
    return RS2::MagnifierCursor;
}
