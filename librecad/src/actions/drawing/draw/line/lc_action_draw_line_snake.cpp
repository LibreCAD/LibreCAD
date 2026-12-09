/****************************************************************************
**
* Action that creates a set of lines, with support of angle and "snake" mode

Copyright (C) 2024 LibreCAD.org
Copyright (C) 2024 sand1024

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
**********************************************************************/
#include "lc_action_draw_line_snake.h"

#include <QMouseEvent>

#include "lc_line_snake_options_filler.h"
#include "lc_line_snake_options_widget.h"
#include "lc_linemath.h"
#include "rs_commands.h"
#include "rs_document.h"


LC_ActionDrawLineSnake::LC_ActionDrawLineSnake(LC_ActionContext* actionContext, const RS2::ActionType actionType)
    : LC_AbstractActionDrawLine("ActionDrawSnakeLine", actionContext, actionType), m_actionData(new ActionData{}) {
    switch (actionType) {
        case RS2::ActionDrawSnakeLine: {
            m_primaryDirection = Direction::DIRECTION_POINT;
            break;
        }
        case RS2::ActionDrawSnakeLineX: {
            m_primaryDirection = Direction::DIRECTION_X;
            break;
        }
        case RS2::ActionDrawSnakeLineY: {
            m_primaryDirection = Direction::DIRECTION_Y;
            break;
        }
        default: {
            m_primaryDirection = Direction::DIRECTION_POINT;
            break;
        }
    }
    m_direction = m_primaryDirection;
}

LC_ActionDrawLineSnake::~LC_ActionDrawLineSnake() = default;

bool LC_ActionDrawLineSnake::doProcessCommand(const int status, const QString& command) {
    const bool handled = LC_AbstractActionDrawLine::doProcessCommand(status, command);
    if (handled) {
        updateHistoryState();
    }
    return handled;
}

void LC_ActionDrawLineSnake::setSetAngleDirectionState() {
    LC_AbstractActionDrawLine::setSetAngleDirectionState();
    updateHistoryState();
}

void LC_ActionDrawLineSnake::setSetPointDirectionState() {
    LC_AbstractActionDrawLine::setSetPointDirectionState();
    updateHistoryState();
}

void LC_ActionDrawLineSnake::setSetXDirectionState() {
    LC_AbstractActionDrawLine::setSetXDirectionState();
    updateHistoryState();
}

void LC_ActionDrawLineSnake::setSetYDirectionState() {
    LC_AbstractActionDrawLine::setSetYDirectionState();
    updateHistoryState();
}

void LC_ActionDrawLineSnake::doSaveOptions() {
    save("Angle", m_angleDegrees);
    save("AngleRelative", m_angleIsRelative);
}

void LC_ActionDrawLineSnake::doLoadOptions() {
   m_angleDegrees = loadDouble("Angle", 0.0);
   m_angleIsRelative = loadBool("AngleRelative", false);
}

size_t LC_ActionDrawLineSnake::ActionData::index(const int offset /*= 0*/) const {
    return static_cast<size_t>(std::max(0, historyIndex + offset));
}

void LC_ActionDrawLineSnake::init(const int status) {
    if (status >= 0) {
        resetPoints();
        // restore primary direction of action
        m_direction = m_primaryDirection;
    }
    LC_AbstractActionWithPreview::init(status);
}

void LC_ActionDrawLineSnake::resetPoints() {
    m_actionData.reset(new ActionData{});
}

/**
 * create line segment based on points data
 */
bool LC_ActionDrawLineSnake::doTriggerEntitiesPrepare(LC_DocumentModificationBatch& ctx) {
    auto* line = new RS_Line(m_document, m_actionData->data);
    ctx += line;
    return true;
}

void LC_ActionDrawLineSnake::doSetStartPoint(const RS_Vector& start) {
    m_actionData->startOffset = 0;
    m_actionData->data.startpoint = start;
    addHistory(HA_SetStartpoint, start, start, m_actionData->startOffset);

    //  adjust state and direction of action based on primary direction.
    // this is needef for horizontal/vertical line actions
    if (m_primaryDirection == DIRECTION_POINT) {
        if (m_direction == DIRECTION_POINT) {
            setStatus(SetPoint);
        }
        else {
            setStatus(SetDistance);
        }
    }
    else {
        m_direction = m_primaryDirection;
        setStatus(SetDistance);
    }
    updateHistoryState();
    addSnappedPointToVisualSnap(start);
    moveRelativeZero(start);
    updateActionPrompt();
}

bool LC_ActionDrawLineSnake::doCheckMayDrawPreview([[maybe_unused]] const LC_MouseEvent* e, const int status) {
    return status != SetStartPoint; // can draw preview if at least start point is set
}

void LC_ActionDrawLineSnake::doPreparePreviewEntities([[maybe_unused]] const LC_MouseEvent* e, RS_Vector& snap, QList<RS_Entity*>& list,
                                                      const int status) {
    RS_Vector possibleEndPoint;
    QString directionName = "";
    switch (status) {
        case SetDirection:
            possibleEndPoint = snap;
            break;
        case SetPoint:
            possibleEndPoint = snap;
            directionName = tr("Point");
            break;
        case SetAngle: // draw line in direction specified by angle
            possibleEndPoint = calculateAngleEndpoint(snap);
            directionName = tr("Angle");
            break;
        case SetDistance: {
            switch (m_direction) {
                case DIRECTION_Y: {
                    // draw horizontal line segment, y-axis is fixed
                    possibleEndPoint = restrictVertical(m_actionData->data.startpoint, snap);
                    directionName = tr("Y");
                    break;
                }
                case DIRECTION_X: {
                    // draw vertical line segment, x-axis is fixed
                    possibleEndPoint = restrictHorizontal(m_actionData->data.startpoint, snap);
                    directionName = tr("X");
                    break;
                }
                case DIRECTION_POINT: {
                    // free draw mode
                    possibleEndPoint = snap;
                    break;
                }
                case DIRECTION_ANGLE: {
                    // draw segment in direction defined by angle
                    possibleEndPoint = calculateAngleEndpoint(snap);
                    break;
                }
                default:
                    break;
            }
            break;
        }
        default:
            break;
    }
    createEntities(possibleEndPoint, list);
    if (!directionName.isEmpty()) {
        appendInfoCursorEntityCreationMessage(tr("Direction:") + directionName);
    }
    if (m_showRefEntitiesOnPreview) {
        createRefPoint(m_actionData->data.startpoint, list);
        createRefSelectablePoint(possibleEndPoint, list);
    }
}

RS_Vector LC_ActionDrawLineSnake::doGetRelativeZeroAfterTrigger() {
    return m_actionData->history.at(m_actionData->index()).currPt; // move relative end point to last point
}

void LC_ActionDrawLineSnake::createEntities(const RS_Vector& potentialEndPoint, QList<RS_Entity*>& entitiesList) const {
    auto* line = new RS_Line(m_actionData->data.startpoint, potentialEndPoint);
    entitiesList << line;
}

bool LC_ActionDrawLineSnake::doUpdateAngleByInteractiveInput(const QString& tag, const double angleRad) {
    if (tag == "angle") {
        setAngleDegrees(RS_Math::rad2deg(angleRad));
        return true;
    }
    return false;
}

bool LC_ActionDrawLineSnake::isInVisualSnapStatus(int status) {
    return (status == SetStartPoint) || (status == SetPoint) || (status == SetDistance) || (status == SetAngle);
}

bool LC_ActionDrawLineSnake::isStartPointValid() const {
    return m_actionData->data.startpoint.valid;
}

const RS_Vector& LC_ActionDrawLineSnake::getStartPointForAngleSnap() const {
    return m_actionData->data.startpoint;
}

void LC_ActionDrawLineSnake::doBack(const LC_MouseEvent* e, const int status) {
    e->originalEvent->accept();
    switch (status) {
        case SetStartPoint:
            finishAction();
            break;
        case SetPoint:
        case SetDistance:
        case SetDirection:
        case SetAngle: // skip last operations
            setStatus(SetStartPoint);
            m_actionData->data.startpoint = RS_Vector(false);
            updateOptions();
            break;
        default:
            finishAction();
    }
}

/*
 * Check whether line from start point to provided point is non-zero length
 */
bool LC_ActionDrawLineSnake::isNonZeroLine(const RS_Vector& possiblePoint) const {
    return LC_LineMath::isNonZeroLineLength(m_actionData->data.startpoint, possiblePoint);
}

void LC_ActionDrawLineSnake::onCoordinateEvent(const int status, [[maybe_unused]] const bool isZero, const RS_Vector& coord) {
    switch (status) {
        case SetDistance: {
            switch (m_direction) {
                case DIRECTION_Y: {
                    // draw horizontal segment, fix start point y coordinate
                    const RS_Vector possiblePoint = restrictVertical(m_actionData->data.startpoint, coord);
                    if (isNonZeroLine(possiblePoint)) {
                        m_actionData->data.endpoint = possiblePoint;
                        completeLineSegment(false);
                    }
                    break;
                }
                case DIRECTION_X: {
                    // draw vertical segment, fix start point x coordinate
                    const RS_Vector possiblePoint = restrictHorizontal(m_actionData->data.startpoint, coord);
                    if (isNonZeroLine(possiblePoint)) {
                        m_actionData->data.endpoint = possiblePoint;
                        completeLineSegment(false);
                    }
                    break;
                }
                case DIRECTION_ANGLE: {
                    // draw segment in given angle direction
                    const RS_Vector possiblePoint = calculateAngleEndpoint(coord);
                    if (isNonZeroLine(possiblePoint)) {
                        m_actionData->data.endpoint = possiblePoint;
                        completeLineSegment(false);
                    }
                    break;
                }
                default:
                    break;
            }
            break;
        }
        case SetDirection:
        case SetPoint: {
            if (isNonZeroLine(coord)) {
                // refuse zero length lines
                m_actionData->data.endpoint = coord;
                completeLineSegment(false);
            }
            break;
        }
        case SetStartPoint: {
            doSetStartPoint(coord);
            break;
        }
        case SetAngle: {
            if (isZero) {
                setAngleValueDegrees(0);
                updateOptions();
                // ask for distance after angle entering
                setStatus(SetDistance);
            }
            else {
                // draw segment in direction specified by angle
                const RS_Vector possiblePoint = calculateAngleEndpoint(coord);
                if (isNonZeroLine(possiblePoint)) {
                    m_actionData->data.endpoint = possiblePoint;
                    completeLineSegment(false);
                }
            }
            break;
        }
        default:
            break;
    }
}

/**
 * Completes current line segment, invokes trigger and based on direction set new status for action
 * @param close if true, line should be closed
 */
void LC_ActionDrawLineSnake::completeLineSegment(const bool close) {
    ++m_actionData->startOffset;
    if (!close) {
        addHistory(HA_SetEndpoint, m_actionData->data.startpoint, m_actionData->data.endpoint, m_actionData->startOffset);
    }
    trigger();
    m_actionData->data.startpoint = m_actionData->data.endpoint;

    switch (m_direction) {
        case DIRECTION_X: {
            // switch direction (snake)
            m_direction = DIRECTION_Y;
            setStatus(SetDistance);
            break;
        }
        case DIRECTION_Y: {
            // switch direction (snake)
            m_direction = DIRECTION_X;
            setStatus(SetDistance);
            break;
        }
        case DIRECTION_POINT:
            // stay in free direction
            m_direction = DIRECTION_POINT;
            setStatus(SetPoint);
            break;
        case DIRECTION_ANGLE:
            // stay in angle mode
            m_direction = DIRECTION_ANGLE;
            // by handle status differently for relative and absolute mode
            if (m_angleIsRelative) {
                setStatus(SetDistance);
            }
            else {
                setStatus(SetAngle);
            }
            break;
        default:
            setStatus(SetDirection);
            break;
    }
    updateHistoryState();
    updateOptions();
    updateActionPrompt();
}

bool LC_ActionDrawLineSnake::doProceedCommand([[maybe_unused]] int status, const QString& command) {
    bool result = true;
    if (checkCommand("close", command)) {
        close();
        updateActionPrompt();
    }
    else if (checkCommand("undo", command)) {
        undo();
    }
    else if (checkCommand("polyline", command) || checkCommand("pl", command)) {
        // Issue #2608: polyline() may switch to another action and destroy *this*;
        // only touch this/members afterwards when it did NOT switch.
        if (!polyline()) {
            updateActionPrompt();
        }
    }
    else if (checkCommand("redo", command)) {
        redo();
    }
    else if (checkCommand("anglerel", command)) {
        // line to angle related to previous segment
        setSetAngleState(true);
        updateOptions();
    }
    else if (checkCommand("start", command)) {
        setNewStartPointState();
    }
    else {
        result = false;
    }
    return result;
}

bool LC_ActionDrawLineSnake::doProcessCommandValue(const int status, const QString& c) {
    // Leave coordinate input to the event handler, not the scalar evaluator.
    if (c.contains(',') || c.contains('<')) {
        return false;
    }
    bool result = true;
    switch (status) {
        case SetDistance: {
            // processing entered distance value
            bool ok = false;
            const double distance = RS_Math::eval(c, &ok);
            if (ok && LC_LineMath::isMeaningful(distance)) {
                switch (m_direction) {
                    case DIRECTION_X: {
                        // the value is for x coordinate adjustment
                        const RS_Vector ucsStart = toUCS(m_actionData->data.startpoint);
                        const auto ucsEndPoint = RS_Vector(ucsStart.x + distance, ucsStart.y);
                        m_actionData->data.endpoint = toWorld(ucsEndPoint);
                        completeLineSegment(false);
                        break;
                    }
                    case DIRECTION_Y: {
                        // the value is for y coordinate adjustment
                        const RS_Vector ucsStart = toUCS(m_actionData->data.startpoint);
                        const auto ucsEndPoint = RS_Vector(ucsStart.x, ucsStart.y + +distance);
                        m_actionData->data.endpoint = toWorld(ucsEndPoint);
                        //                        pPoints->data.endpoint.x = pPoints->data.startpoint.x;
                        //                        pPoints->data.endpoint.y = pPoints->data.startpoint.y + distance;
                        completeLineSegment(false);
                        break;
                    }
                    case DIRECTION_ANGLE: {
                        // the value is for coordinates adjustment in direction specified by angle
                        calculateAngleSegment(distance);
                        completeLineSegment(false);
                        break;
                    }
                    default:
                        result = false;
                        break;
                }
            }
            else {
                result = false;
            }
            break;
        }
        case SetAngle: {
            // entering angle value
            result = processAngleValueInput(c);
            updateOptions();
            break;
        }
        default:
            result = false;
            break;
    }
    return result;
}

QStringList LC_ActionDrawLineSnake::getAvailableCommands() {
    QStringList cmd;
    // "pl" has no entry in the command dictionary when it reads the same in the
    // command language: command() would report "Command not found" and give "".
    cmd += RS_Commands::localizedCommand("pl", "draw polyline");
    if (m_actionData->index() + 1 < m_actionData->history.size()) {
        cmd += command("redo");
    }

    switch (getStatus()) {
        case SetDistance:
        case SetDirection:
            cmd += command("x");
            cmd += command("y");
            cmd += command("p");
            cmd += command("angle");
            cmd += command("anglerel");
            break;
        case SetPoint:
            cmd += command("x");
            cmd += command("y");
            cmd += command("angle");
            cmd += command("anglerel");

            if (m_actionData->historyIndex >= 1) {
                cmd += command("undo");
            }
            if (m_actionData->startOffset >= 2) {
                cmd += command("close");
            }
            break;
        default:
            break;
    }

    return cmd;
}

void LC_ActionDrawLineSnake::updateActionPrompt() {
    QString msg = "pl";

    if (m_actionData->startOffset >= 2) {
        msg += "/";
        msg += command("close");
    }
    if (m_actionData->index() + 1 < m_actionData->history.size()) {
        if (msg.size() > 0) {
            msg += "/";
        }
        msg += command("redo");
    }
    bool hasHistory = m_actionData->historyIndex >= 1;
    if (hasHistory) {
        if (msg.size() > 0) {
            msg += "/";
        }
        msg += command("undo");
    }

    switch (getStatus()) {
        case SetStartPoint:
            updatePromptTRCancel(tr("Specify first point"),MOD_SHIFT_RELATIVE_ZERO);
            break;
        case SetDirection:
            msg += "/";
            msg += command("p");
            msg += "/";
            msg += command("angle");
            msg += "/";
            msg += command("anglerel");
            updatePromptTRBack(tr("Specify direction (x or y) or [%1]").arg(msg));
            break;
        case SetDistance: {
            bool toX = m_direction == DIRECTION_X;
            bool toY = m_direction == DIRECTION_Y;
            msg += "/";
            msg += command("p");
            msg += "/";
            msg += command("angle");
            msg += "/";
            msg += command("anglerel");
            if (toX) {
                msg += "/";
                msg += command("y");
                updatePromptTRBack(tr("Specify distance (%1) or [%2]").arg(tr("X"), msg));
            }
            else if (toY) {
                msg += "/";
                msg += command("x");
                updatePromptTRBack(tr("Specify distance (%1) or [%2]").arg(tr("Y"), msg));
            }
            else if (m_direction == DIRECTION_ANGLE) {
                msg += "/";
                msg += command("x");
                QString angleStr = RS_Math::doubleToString(m_angleDegrees, 1);
                updatePromptTRBack(tr("Specify distance (%1 deg) or [%2]").arg(angleStr, msg), MOD_SHIFT_MIRROR_ANGLE);
            }
            break;
        }
        case SetAngle: {
            msg += "/";
            msg += command("x");
            msg += "/";
            msg += command("y");
            msg += "/";
            msg += command("p");
            msg += "/";
            msg += command("angle");
            msg += "/";
            msg += command("anglerel");
            updatePromptTRBack(tr("Specify angle or [%1]").arg(msg));
            break;
        }
        case SetPoint: {
            msg += "/";
            msg += command("x");
            msg += "/";
            msg += command("y");
            msg += "/";
            msg += command("angle");
            msg += "/";
            msg += command("anglerel");
            updatePromptTRBack(tr("Specify point or [%1]").arg(msg), MOD_SHIFT_ANGLE_SNAP);
            break;
        }
        default:
            updatePrompt();
            break;
    }
}

void LC_ActionDrawLineSnake::next() {
    addHistory(HA_Next, m_actionData->data.startpoint, m_actionData->data.endpoint, m_actionData->startOffset);
    setStatus(SetDirection);
    updateHistoryState();
}

// in-action undo
void LC_ActionDrawLineSnake::undo() {
    if (mayUndo()) {
        History h(m_actionData->history.at(m_actionData->index()));

        --m_actionData->historyIndex;
        deletePreview();

        if (h.histAct != HA_Polyline) {
            moveRelativeZero(h.prevPt);
        }

        switch (h.histAct) {
            case HA_SetStartpoint:
                break;

            case HA_Polyline:
            case HA_SetEndpoint:
            case HA_Close:
                // Issue #2608: undo via the document stack directly.
                // switchToAction() would launch a one-shot ActionEditUndo that
                // finishes in init() and makes LC_EventHandler destroy *this*
                // while undo() is still on the stack, so the m_actionData access
                // below would be a use-after-free.
                m_document->undo(); // fixme - sand  - merge - rework undo!
                redrawDrawing();
                m_actionData->data.startpoint = h.prevPt;
                break;

            case HA_Next:
                m_actionData->data.startpoint = h.prevPt;
                break;
        }

        if (m_actionData->historyIndex >= 0) {
            const History& previous = m_actionData->history.at(m_actionData->index());
            m_direction = previous.directionAfter;
            setStatus(previous.statusAfter);
            m_actionData->startOffset = previous.startOffset;
        }
        else {
            m_direction = h.directionBefore;
            setStatus(h.statusBefore);
            m_actionData->startOffset = 0;
        }
        updateOptions();
    }
    else {
        commandMessage(tr("Cannot undo: Begin of history reached"));
    }
}

bool LC_ActionDrawLineSnake::mayUndo() const {
    return 0 <= m_actionData->historyIndex;
}

void LC_ActionDrawLineSnake::redo() {
    if (mayRedo()) {
        ++m_actionData->historyIndex;
        const History h(m_actionData->history.at(m_actionData->index()));
        deletePreview();
        if (h.histAct != HA_Polyline) {
            moveRelativeZero(h.currPt);
            m_actionData->data.startpoint = h.currPt;
            m_actionData->startOffset = h.startOffset;
        }
        switch (h.histAct) {
            case HA_SetStartpoint:
                break;

            case HA_Polyline:
            case HA_SetEndpoint:
                // Issue #2608: redo via the document stack directly; see undo()
                // above for why switchToAction(RS2::ActionEditRedo) is unsafe
                // here (it destroys *this* while redo() is still on the stack).
                m_document->redo(); // fixme - sand - merge - rework undo
                redrawDrawing();
                break;

            case HA_Close:
                m_document->redo(); // fixme - sand - merge - rework undo
                redrawDrawing();
                break;

            case HA_Next:
                break;
        }
        m_direction = h.directionAfter;
        setStatus(h.statusAfter);
        updateOptions();
    }
    else {
        commandMessage(tr("Cannot redo: End of history reached"));
    }
}

void LC_ActionDrawLineSnake::addHistory(const LC_ActionDrawLineSnake::HistoryAction a, const RS_Vector& p, const RS_Vector& c,
                                        const int s) const {
    if (m_actionData->historyIndex < -1) {
        m_actionData->historyIndex = -1;
    }
    const auto offset = m_actionData->historyIndex + 1;
    if (offset == 0) {
        // MSVC-specific workaround
        m_actionData->history.erase(m_actionData->history.begin(), m_actionData->history.end());
    }
    else {
        m_actionData->history.erase(m_actionData->history.begin() + offset, m_actionData->history.end());
    }
    m_actionData->history.push_back(History(a, p, c, s, m_direction, getStatus()));
    m_actionData->historyIndex = static_cast<int>(m_actionData->history.size() - 1);
}

void LC_ActionDrawLineSnake::updateHistoryState() const {
    if (m_actionData->historyIndex >= 0) {
        History& history = m_actionData->history.at(m_actionData->index());
        history.directionAfter = m_direction;
        history.statusAfter = getStatus();
    }
}

// closing sequence of lines
void LC_ActionDrawLineSnake::close() {
    if (mayClose()) {
        const History h(m_actionData->history.at(m_actionData->index(-m_actionData->startOffset)));
        if (LC_LineMath::isNonZeroLineLength(m_actionData->data.startpoint, h.currPt)) {
            m_actionData->data.endpoint = h.currPt;
            addHistory(HA_Close, m_actionData->data.startpoint, m_actionData->data.endpoint, m_actionData->startOffset);
            completeLineSegment(true);
        }
    }
    else {
        commandMessage(tr("Cannot close sequence of lines: Not enough entities defined yet, or already closed."));
    }
}

// creation of polyline. This will end line drawing sequence
bool LC_ActionDrawLineSnake::polyline(){
    // fixme - add support of alternative way of polyline based on selected entities (so only drawn lines will be converted to polyline, without others found
    RS_Entity* en = catchEntity(m_actionData->data.endpoint, RS2::EntityLine, RS2::ResolveNone);
    if (en != nullptr) {
        finishAction();
        addHistory(HA_Polyline, m_actionData->data.startpoint, m_actionData->data.endpoint, m_actionData->startOffset);
        // fixme - sand - files - direct action creation
        // Issue #2608: switchToAction(ActionPolylineSegment) DESTROYS *this*: the
        // segment action is a one-shot that finishes inside init() and does not
        // support a predecessor, so LC_EventHandler resets m_currentAction and the
        // only remaining ref to this action dies. It must be the LAST statement and
        // the caller must not touch this/members afterwards (signalled by the true
        // return).
        switchToAction(RS2::ActionPolylineSegment, en);
        return true;
    }
    return false;
}

bool LC_ActionDrawLineSnake::mayClose() const {
    return 1 < m_actionData->startOffset && 0 <= m_actionData->historyIndex - m_actionData->startOffset;
}

bool LC_ActionDrawLineSnake::mayRedo() const {
    return m_actionData->history.size() > m_actionData->index() + 1;
}

bool LC_ActionDrawLineSnake::mayStart() {
    return getStatus() == SetDistance || getStatus() == SetPoint;
}

double LC_ActionDrawLineSnake::defineActualSegmentAngle(const double relativeAngleRad) const {
    const size_t currentIndex = m_actionData->index(); // this should be start point of current line
    double ucsBasisAngle = relativeAngleRad;
    if (currentIndex > 0) {
        const History h(m_actionData->history.at(currentIndex));

        if (h.histAct == HA_SetEndpoint) {
            // this is start of previous line segment
            const RS_Vector previousSegmentStart = h.prevPt;
            const RS_Vector previousSegmentEnd = h.currPt;

            const RS_Vector line = previousSegmentEnd - previousSegmentStart;
            const double previousSegmentAngle = line.angle();

            ucsBasisAngle = relativeAngleRad + toUCSBasisAngle(previousSegmentAngle);
        }
    }
    const double result = toWorldAngleFromUCSBasis(ucsBasisAngle);
    return result;
}

RS_Vector LC_ActionDrawLineSnake::calculateAngleEndpoint(const RS_Vector& snap) const {
    double ucsBasisAngleToUse = m_angleDegrees;
    if (m_alternativeActionMode) {
        ucsBasisAngleToUse = 180 - m_angleDegrees;
    }

    double wcsAngle;
    if (m_angleIsRelative) {
        const double angleRadians = RS_Math::deg2rad(ucsBasisAngleToUse);
        wcsAngle = defineActualSegmentAngle(angleRadians);
    }
    else {
        wcsAngle = toWorldAngleFromUCSBasisDegrees(ucsBasisAngleToUse);
    }
    const RS_Vector possibleEndPoint = LC_LineMath::calculateEndpointForAngleDirection(wcsAngle, m_actionData->data.startpoint, snap);
    return possibleEndPoint;
}

void LC_ActionDrawLineSnake::calculateAngleSegment(const double distance) const {
    double wcsAngle;
    if (m_angleIsRelative) {
        const double angleRadians = RS_Math::deg2rad(m_angleDegrees);
        wcsAngle = defineActualSegmentAngle(angleRadians);
    }
    else {
        wcsAngle = toWorldAngleFromUCSBasisDegrees(m_angleDegrees);
    }
    m_actionData->data.endpoint = m_actionData->data.startpoint.relative(distance, wcsAngle);
}

LC_ActionOptionsWidget* LC_ActionDrawLineSnake::createOptionsWidget() {
    return new LC_LineSnakeOptionsWidget();
}

LC_ActionOptionsPropertiesFiller* LC_ActionDrawLineSnake::createOptionsFiller() {
    return new LC_LineSnakeOptionsFiller();
}
