/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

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
 ******************************************************************************/
#include "lc_action_spline_append_point.h"

#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "rs_entity.h"
#include "rs_spline.h"

namespace {
// Appending a 4th control point breaks parabola identity, so the
// operation converts the parabola to a generic quadratic LC_SplinePoints.
const EntityTypeList g_enTypeList = {RS2::EntitySpline, RS2::EntitySplinePoints,
                                     RS2::EntityParabola};
}

LC_ActionSplineAppendPoint::LC_ActionSplineAppendPoint(LC_ActionContext *actionContext)
    :LC_ActionSplineModifyBase("ActionDrawSplinePointAppend",actionContext, RS2::ActionDrawSplinePointAppend) {
}

void LC_ActionSplineAppendPoint::doTriggerOther() {
    moveRelativeZero(m_vertexPoint);
}

void LC_ActionSplineAppendPoint::onMouseMove(RS_Vector mouse, const int status, const LC_MouseEvent* e) {
    switch (status) {
        case SetEntity: {
            const auto entity = catchEntityByEvent(e, g_enTypeList);
            if (entity != nullptr){
                if (mayModifySplineEntity(entity)) {
                    highlightHoverWithRefPoints(entity, true);
                }
            }
            break;
        }
        case SetBeforeControlPoint:{
            double dist;
            mouse = getRelZeroAwarePoint(e, mouse);
            const RS_Vector nearestPoint = m_entityToModify->getNearestEndpoint(mouse, nullptr, &dist);
            if (nearestPoint.valid) {
                const bool appendToStart = nearestPoint == m_entityToModify->getStartpoint();
                previewRefSelectablePoint(mouse);
                const RS_Entity *previewUpdatedEntity = createModifiedSplineEntity(m_entityToModify, mouse, appendToStart);
                if (previewUpdatedEntity != nullptr) {
                    previewEntity(previewUpdatedEntity);
                }
            }
            break;
        }
        case SetControlPoint:{
            previewRefSelectablePoint(mouse);
            bool appendMode = m_directionFromStart;
            if (e->isShift){
                double dist;
                const RS_Vector nearestPoint = m_entityToModify->getNearestEndpoint(mouse, nullptr, &dist);
                appendMode = nearestPoint == m_entityToModify->getStartpoint();
            }
            const RS_Entity *previewUpdatedEntity = createModifiedSplineEntity(m_entityToModify, mouse, appendMode);
            if (previewUpdatedEntity != nullptr) {
                previewEntity(previewUpdatedEntity);
            }
            break;
        }
        default:
            break;
    }
}

void LC_ActionSplineAppendPoint::setEntityToModify(RS_Entity* entity) {
    m_entityToModify = entity;
    select(m_entityToModify);
    redrawDrawing();
    setStatus(SetBeforeControlPoint);
}

void LC_ActionSplineAppendPoint::onMouseLeftButtonRelease(const int status, const LC_MouseEvent* e) {
    switch (status){
        case SetEntity:{
            const auto entity = catchEntityByEvent(e, g_enTypeList);
            if (entity != nullptr && mayModifySplineEntity(entity)){
                setEntityToModify(entity);
            }
            break;
        }
        case SetBeforeControlPoint: {
            RS_Vector mouse = e->snapPoint;
            mouse = getRelZeroAwarePoint(e, mouse);
            double dist;
            const RS_Vector nearestPoint = m_entityToModify->getNearestRef(mouse, &dist);
            if (nearestPoint.valid){
                m_directionFromStart = nearestPoint == m_entityToModify->getStartpoint();
                fireCoordinateEvent(mouse);
            }
            break;
        }
        case SetControlPoint:{
            const RS_Vector mouse = e->snapPoint;
            if (e->isShift){
                double dist;
                const RS_Vector nearestPoint = m_entityToModify->getNearestEndpoint(mouse, nullptr, &dist);
                if (nearestPoint.valid) {
                    m_directionFromStart = nearestPoint == m_entityToModify->getStartpoint();
                }
            }
            fireCoordinateEvent(mouse);
            break;
        }
        default:
            break;
    }
}

void LC_ActionSplineAppendPoint::onCoordinateEvent(const int status, [[maybe_unused]]bool isZero, const RS_Vector &pos) {
    switch (status){
        case SetBeforeControlPoint:{
            m_vertexPoint = pos;
            addSnappedPointToVisualSnap(pos);
            trigger();
            setStatus(SetControlPoint);
            break;
        }
        case SetControlPoint:{
            m_vertexPoint = pos;
            addSnappedPointToVisualSnap(pos);
            trigger();
            break;
        }
        default:
            break;
    }
}

// todo - sand - should we allow append to closed splines?
bool LC_ActionSplineAppendPoint::mayModifySplineEntity(RS_Entity *e) {
    switch (e->rtti()) {
        case RS2::EntitySplinePoints: {
//            auto *splinePoints = dynamic_cast<LC_SplinePoints *>(e);
//            return !splinePoints->isClosed();
            return true;
        }
        case RS2::EntitySpline: {
//            auto *spline = dynamic_cast<RS_Spline *>(e);
//            return !spline->isClosed();
            return true;
        }
        case RS2::EntityParabola:
            return true;
        default:
            return false;
    }
}

RS_Entity *LC_ActionSplineAppendPoint::createModifiedSplineEntity(RS_Entity *e, const RS_Vector controlPoint, const bool fromStart) {
    RS_Entity* result = nullptr;
    switch (e->rtti()){
        case RS2::EntitySplinePoints:{
            auto* splinePoints = dynamic_cast<LC_SplinePoints *>(e); // not sure this check is actually needed there
            if (splinePoints == nullptr) {
                break;
            }
            auto* clone = static_cast<LC_SplinePoints*>(e->clone());
            LC_SplinePointsData &data = clone->getData();
            const bool hasSplinePoints = !data.splinePoints.empty(); // handle spline point data magic :(
            if (fromStart){
                if (hasSplinePoints) {
                    data.splinePoints.insert(data.splinePoints.begin(), controlPoint);
                }
                else {
                    data.controlPoints.insert(data.controlPoints.begin(), controlPoint);
                }
            }
            else{
                if (hasSplinePoints){
                    data.splinePoints.push_back(controlPoint);
                }
                else {
                    data.controlPoints.push_back(controlPoint);
                }
            }

            clone->update();
            result = clone;
            break;
        }
        case RS2::EntitySpline:{
            const auto* spline = static_cast<RS_Spline *>(e);
            if (spline == nullptr) {
                break;
            }
            RS_SplineData data = spline->getData();
            if (fromStart){
                data.controlPoints.insert(data.controlPoints.begin(), controlPoint);
            }
            else{
                data.controlPoints.push_back(controlPoint);
            }
            data.knotslist.clear();
            auto* modifiedSpline= new RS_Spline(nullptr, data);
            modifiedSpline->update();
            result = modifiedSpline;
            break;
        }
        case RS2::EntityParabola:{
          // Adding a 4th control point makes the curve no longer a
          // mathematical parabola. Convert to a generic quadratic
          // LC_SplinePoints (control-point representation) and append.
          auto *parabola = dynamic_cast<LC_Parabola *>(e);
          if (parabola == nullptr) {
              break;
          }
          const auto &cps = parabola->getData().m_controlPoints;
          LC_SplinePointsData newData;
          newData.useControlPoints = true;
          newData.closed = false;
          newData.controlPoints = {cps.cbegin(), cps.cend()};
          if (fromStart) {
            newData.controlPoints.insert(newData.controlPoints.begin(),
                                         controlPoint);
          } else {
            newData.controlPoints.push_back(controlPoint);
          }
          auto *splinePoints = new LC_SplinePoints(nullptr, newData);
          splinePoints->setLayer(parabola->getLayer());
          splinePoints->setPen(parabola->getPen(false));
          splinePoints->update();
          result = splinePoints;
          break;
        }
        default:
            break;

    }
    return result;
}

void LC_ActionSplineAppendPoint::updateActionPrompt() {
    switch (getStatus()){
        case SetEntity:{
            updatePromptTRCancel(tr("Select spline or spline points entity"));
            break;
        }
        case SetBeforeControlPoint: {
            updatePromptTRCancel(tr("Specify first control point"),MOD_SHIFT_RELATIVE_ZERO);
            break;
        }
        case SetControlPoint: {
            updatePromptTRCancel(tr("Specify control point"), MOD_SHIFT_LC(tr("Append to alternative Endpoint")));
            break;
        }
        default:
            break;
    }
}
