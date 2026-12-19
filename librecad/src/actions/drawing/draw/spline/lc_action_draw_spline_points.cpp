/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2014 Dongxu Li (dongxuli2011@gmail.com)
** Copyright (C) 2014 Pavel Krejcir (pavel@pamsoft.cz)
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

#include "lc_action_draw_spline_points.h"

#include <initializer_list>

#include "lc_splinepoints.h"
#include "rs_commandevent.h"
#include "rs_commands.h"
#include "rs_document.h"

struct LC_ActionDrawSplinePoints::ActionData {
    /**
    * Spline data defined so far.
    */
    LC_SplinePointsData data;

    /**
    * Spline used.
    */
    std::unique_ptr<LC_SplinePoints> spline;

    /**
    * Point history (for undo)
    */
    std::vector<RS_Vector> undoBuffer;
};

LC_ActionDrawSplinePoints::LC_ActionDrawSplinePoints(LC_ActionContext* actionContext)
    : LC_ActionDrawSpline("ActionDrawSplinePoints", actionContext, RS2::ActionDrawSplinePoints), m_actionData(std::make_unique<ActionData>()) {
}

LC_ActionDrawSplinePoints::~LC_ActionDrawSplinePoints() = default;

void LC_ActionDrawSplinePoints::reset() {
    m_actionData->spline.reset();
    m_actionData->undoBuffer.clear();
    setStatus(SetStartPoint);
}

void LC_ActionDrawSplinePoints::init(const int status) {
    LC_ActionDrawSpline::init(status);
    reset(); // fixme - review reset, try to make it common with base action
}

void LC_ActionDrawSplinePoints::doTriggerCompletion([[maybe_unused]] bool success) {
    reset();
}

RS_Entity* LC_ActionDrawSplinePoints::doTriggerCreateEntity() {
    if (m_actionData->spline != nullptr) {
        // setPenAndLayerToActive(m_actionData->spline.get());
        const auto spline = new LC_SplinePoints(m_document, m_actionData->spline->getData());
        return spline;
    }
    return nullptr;
}

bool LC_ActionDrawSplinePoints::isInVisualSnapStatus(int status) {
    return (status == SetStartPoint) || (status == SetNextPoint);
}

void LC_ActionDrawSplinePoints::onMouseMoveEvent(const int status, const LC_MouseEvent* e) {
    const RS_Vector mouse = e->snapPoint;
    switch (status) {
        case SetStartPoint:
            trySnapToRelZeroCoordinateEvent(e);
            break;
        case SetNextPoint: {
            auto* clone = dynamic_cast<LC_SplinePoints*>(m_actionData->spline->clone());

            if (m_showRefEntitiesOnPreview) {
                for (const auto& v : clone->getPoints()) {
                    previewRefPoint(v);
                }
                previewRefSelectablePoint(mouse);
            }

            clone->addPoint(mouse);
            clone->update();
            previewEntity(clone);
            break;
        }
        default:
            break;
    }
}

void LC_ActionDrawSplinePoints::onMouseLeftButtonRelease([[maybe_unused]] int status, [[maybe_unused]] const LC_MouseEvent* e) {
    fireCoordinateEventForSnap(e);
}

void LC_ActionDrawSplinePoints::onMouseRightButtonRelease(const int status, [[maybe_unused]] const LC_MouseEvent* e) {
    if (status == SetNextPoint && (m_actionData->spline.get() != nullptr)) {
        trigger();
    }
    initPrevious(status);
}

void LC_ActionDrawSplinePoints::onCoordinateEvent(const int status, [[maybe_unused]] bool isZero, const RS_Vector& coord) {
    const auto splinePoints = m_actionData->spline.get();
    switch (status) {
        case SetStartPoint: {
            m_actionData->undoBuffer.clear();
            if (splinePoints == nullptr) {
                m_actionData->spline = std::make_unique<LC_SplinePoints>(m_document, m_actionData->data);
                m_actionData->spline->addPoint(coord);

                if (m_showRefEntitiesOnPreview) {
                    previewRefPoint(coord);
                }
            }
            setStatus(SetNextPoint);
            addSnappedPointToVisualSnap(coord);
            moveRelativeZero(coord);
            updateActionPrompt();
            break;
        }
        case SetNextPoint: {
            addSnappedPointToVisualSnap(coord);
            moveRelativeZero(coord);
            if (splinePoints != nullptr && splinePoints->addPoint(coord)) {
                m_actionData->undoBuffer.clear();
                splinePoints->update();
                drawPreview();
                drawSnapper();
            }
            updateActionPrompt();
            break;
        }
        default:
            break;
    }
}

QString LC_ActionDrawSplinePoints::prepareCommand(RS_CommandEvent* e) const {
    // Keep the spelling for cmdToAction, which prioritizes exact user aliases.
    return e->getCommand().trimmed();
}

bool LC_ActionDrawSplinePoints::doProcessCommand(const int status, const QString& input) {
    if (status != SetNextPoint || !m_actionData->spline) {
        return false;
    }

    // Respect user aliases. The command language can change after the command
    // table was built, so also try the current catalog for unrecognized input.
    const auto action = RS_COMMANDS->cmdToAction(input, false);
    const auto matches = [&](RS2::ActionType type, const char* disambiguation, std::initializer_list<const char*> names) {
        if (action != RS2::ActionNone) {
            return action == type;
        }
        for (const char* name : names) {
            if (input.compare(QLatin1String(name), Qt::CaseInsensitive) != 0 &&
                RS_Commands::matchesLocalizedCommand(input, name, disambiguation)) {
                return true;
            }
        }
        return false;
    };

    const auto count = m_actionData->spline->getPoints().size();
    if (matches(RS2::ActionEditKillAllActions, "kill all actions", {"kill", "ki", "k"})) {
        if (count < 3) {
            return false;
        }
        trigger();
        finish();
        return true;
    }
    if (count > 1 && matches(RS2::ActionEditUndo, "undo cycle", {"undo", "un", "u"})) {
        undo();
    }
    else if (!m_actionData->undoBuffer.empty() && matches(RS2::ActionEditRedo, "redo cycle", {"redo", "rd", "r"})) {
        redo();
    }
    else if (count > 2 && (RS_Commands::matchesLocalizedCommand(input, "close") ||
                           RS_Commands::matchesLocalizedCommand(input, "c", "close"))) {
        setClosed(!isClosed());
    }
    else {
        return false;
    }
    updateActionPrompt();
    return true;
}

QStringList LC_ActionDrawSplinePoints::getAvailableCommands() {
    QStringList choices;
    if (getStatus() == SetNextPoint && m_actionData->spline) {
        const auto count = m_actionData->spline->getPoints().size();
        if (count > 1) {
            choices += RS_Commands::localizedCommand("undo", "undo cycle");
        }
        if (!m_actionData->undoBuffer.empty()) {
            choices += RS_Commands::localizedCommand("redo", "redo cycle");
        }
        if (count > 2) {
            choices += RS_Commands::localizedCommand("close");
            choices += RS_Commands::localizedCommand("kill", "kill all actions");
        }
    }
    return choices;
}

void LC_ActionDrawSplinePoints::updateActionPrompt() {
    switch (getStatus()) {
        case SetStartPoint:
            updatePromptTRCancel(tr("Specify first control point"), MOD_SHIFT_RELATIVE_ZERO);
            break;
        case SetNextPoint: {
            const auto choices = getAvailableCommands();
            if (!choices.isEmpty()) {
                updatePrompt(tr("Specify next control point or [%1]").arg(choices.join('/')), tr("Back"));
            }
            else {
                updatePromptTRBack(tr("Specify next control point"));
            }
            break;
        }
        default:
            updatePrompt();
            break;
    }
}

/*
void RS_ActionDrawSplinePoints::close() {
 if (history.size()>2 && start.valid) {
        //data.endpoint = start;
        //trigger();
                if (spline) {
                        RS_CoordinateEvent e(spline->getStartpoint());
                        coordinateEvent(&e);
                }
                trigger();
        setStatus(SetStartpoint);
        graphicView->moveRelativeZero(start);
    } else {
        RS_DIALOGFACTORY->commandMessage(
            tr("Cannot close sequence of lines: "
               "Not enough entities defined yet."));
    }
}
*/

void LC_ActionDrawSplinePoints::undo() {
    if (m_actionData->spline == nullptr) {
        commandMessage(tr("Cannot undo: Not enough entities defined yet."));
        return;
    }

    const auto& splinePts = m_actionData->spline->getData().splinePoints;
    const size_t nPoints = splinePts.size();
    if (nPoints > 1) {
        m_actionData->undoBuffer.push_back(splinePts.back());
        m_actionData->spline->removeLastPoint();
        m_actionData->spline->update();
        moveRelativeZero(splinePts.back());
        redrawDrawing();
        drawPreview();
    }
    else {
        commandMessage(tr("Cannot undo: Not enough entities defined yet."));
    }
}

void LC_ActionDrawSplinePoints::redo() {
    if (!m_actionData->undoBuffer.empty()) {
        const RS_Vector v = m_actionData->undoBuffer.back();
        m_actionData->spline->addPoint(v);
        m_actionData->undoBuffer.pop_back();
        m_actionData->spline->update();
        moveRelativeZero(v);
        redrawDrawing();
        drawPreview();
    }
}

void LC_ActionDrawSplinePoints::setClosed(const bool c) {
    m_actionData->data.closed = c;
    if (m_actionData->spline != nullptr) {
        m_actionData->spline->setClosed(c);
    }
}

bool LC_ActionDrawSplinePoints::isClosed() {
    return m_actionData->data.closed;
}
