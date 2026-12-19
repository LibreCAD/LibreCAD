/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2025 LibreCAD.org
 * Copyright (C) 2025 sand1024
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#ifndef LC_DIMARROWBLOCK_H
#define LC_DIMARROWBLOCK_H

#include <memory>
#include <vector>

#include "rs_atomicentity.h"

class LC_DimArrow: public RS_AtomicEntity{
public:
    LC_DimArrow(RS_EntityContainer* parent, const RS_Vector &pos, double angle, double size);
    RS2::EntityType rtti() const override {return RS2::EntityDimArrowBlock;}
    // The primitives (SOLID/LINE/...) a file format writer saves this arrow
    // as, in world coordinates, matching draw() as closely as each kind of
    // arrow allows. Empty (the default) for any kind not yet given one.
    virtual std::vector<std::unique_ptr<RS_Entity>> exportPrimitives() const {
        return {};
    }

    void move(const RS_Vector& offset) override;
    void rotate(const RS_Vector& center, double angle) override;
    void rotate(const RS_Vector& center, const RS_Vector& angleVector) override;
    void scale(const RS_Vector& center, const RS_Vector& factor) override;
    void mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) override;
    void calculateBorders() override;
    double getAngle() const {return m_angle;}
    void setAngle(const double angle) {m_angle = angle;}
    double getArrowSize() const {return m_arrowSize;}
    RS_Vector getPosition() const {return m_position;}
    RS_Vector getDimLinePoint () const {return m_dimLinePoint;}
protected:
    void setDistPtr(double* dist, double value) const;
    virtual void doMove(const RS_Vector& offset);
    virtual void doRotate(const RS_Vector& center, const RS_Vector& angleVector);
    virtual void doScale(const RS_Vector& center, const RS_Vector& factor);
    virtual void doMirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2);
    virtual void doCalculateBorders();
    void setDimLinePoint(const RS_Vector& pos);
    void positionDimLinePointFromZero(const RS_Vector &angleVector);
    RS_Vector doGetNearestPointOnEntity(const RS_Vector& coord, bool onEntity, double* dist, RS_Entity** entity) const override;
    double doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, RS2::ResolveLevel level, double solidDist) const override;
    RS_Vector doGetNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** entity) const override;
    RS_Vector doGetNearestCenter(const RS_Vector& coord, double* dist, RS_Entity** centerEntity) const override;
    RS_Vector doGetNearestMiddle(const RS_Vector& coord, double* dist, int middlePoints) const override;
    RS_Vector doGetNearestDist(double distance, const RS_Vector& coord, double* dist) const override;
private:
    friend class RS_DimAligned;
    RS_Vector m_position;
    double m_angle {0.0};
    double m_arrowSize {0.0};
    RS_Vector m_dimLinePoint;
};

#endif
