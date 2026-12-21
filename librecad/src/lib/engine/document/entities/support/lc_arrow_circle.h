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

#ifndef LC_CIRCLEARROW_H
#define LC_CIRCLEARROW_H

#include "lc_dimarrowblockpoly.h"

class LC_ArrowCircle : public LC_DimArrowPoly{
public:
    enum CircleArrowSubtype {
        DOT, DOT_BLANK, ORIGIN_INDICATOR, ORIGIN_INDICATOR2
    };
    LC_ArrowCircle(RS_EntityContainer* container, const RS_Vector& point, double dirAngle, double size, CircleArrowSubtype subType);
    RS_Entity* clone() const override;
    void draw(RS_Painter* painter) override;
    CircleArrowSubtype getSubType() const {return m_subType;}
protected:
    void createVertexes(double size);
    void doCalculateBorders() override;
private:
    CircleArrowSubtype m_subType;
};

#endif
