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

#ifndef LC_ACTIONCIRCLEDIMBASE_H
#define LC_ACTIONCIRCLEDIMBASE_H

#include "rs_actiondimension.h"

class RS_Dimension;

class LC_ActionCircleDimBase:public RS_ActionDimension {
    Q_OBJECT
public:
    void updateActionPrompt() override;
    QStringList getAvailableCommands() override;
    double getUcsAngleDegrees() const;
    void setUcsAngleDegrees(double ucsRelAngleDegrees);
    bool isAngleIsFree() const;
    void setAngleIsFree(bool angleIsFree);
    double getCurrentAngle() const;
protected:

    enum Status {
        SetEntity = InitialActionStatus,     /**< Choose entity. */
        SetPos,      /**< Choose point. */
        SetText        /**< Setting text label in the command line. */
    };

    /** Chosen entity (arc / circle) */
    RS_Entity *m_entity = nullptr;
    /** Last status before entering text. */
    Status m_lastStatus = SetEntity;
    /** Chosen position */
    std::unique_ptr<RS_Vector> m_position;

    double m_ucsBasisAngleDegrees = 0;
    bool m_angleIsFree = false;
    bool m_alternateAngle = false;
    double m_currentAngle = 0.0;

    LC_ActionCircleDimBase(const char* name, LC_ActionContext *actionContext, RS2::EntityType dimType, RS2::ActionType actionType);
    ~LC_ActionCircleDimBase() override;
    void doInitWithContextEntity(RS_Entity* contextEntity, const RS_Vector& clickPos) override;
    void onMouseLeftButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseRightButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseMoveEvent(int status, const LC_MouseEvent* e) override;
    bool isInVisualSnapStatus(int status) override;
    void setDimSourceEntity(RS_Entity* en, bool controlPressed, const RS_Vector& pos);
    bool isExpectingText() const override { return getStatus() == SetText; }
    bool doProcessCommand(int status, const QString &c) override;
    void onCoordinateEvent(int status, bool isZero, const RS_Vector &coord) override;
    virtual RS_Vector preparePreview(RS_Entity *en, RS_Vector &position, bool forcePosition) = 0;
    virtual RS_Dimension* createDim(RS_EntityContainer *parent) const = 0;
    RS_Entity* doTriggerCreateEntity() override;
    void doTriggerCompletion(bool success) override;
};

#endif
