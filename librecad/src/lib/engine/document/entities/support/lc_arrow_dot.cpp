/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 sand1024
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

#include "lc_arrow_dot.h"

#include <cmath>

#include "rs_painter.h"

LC_ArrowDot::LC_ArrowDot(RS_EntityContainer* container, const RS_Vector& point, const double dirAngle, const double size, const DotArrowSubtype subType):
    LC_DimArrowPoly(container, point, dirAngle, size),
    m_subType{subType}{
    createVertexes(size);
}

RS_Entity* LC_ArrowDot::clone() const {
    return new LC_ArrowDot(*this);
}

void LC_ArrowDot::draw(RS_Painter* painter) {
    const double arrowSize = getArrowSize();

    switch (m_subType) {
        case BLANK: {
            painter->drawCircleWCS(vertexAt(2), arrowSize*0.25);
            break;
        }
        case SMALL: {
            painter->drawFilledCircleWCS(vertexAt(2), arrowSize*0.1);
            break;
        }
    }
    painter->drawLineWCS(vertexAt(0), vertexAt(1));
}

void LC_ArrowDot::doCalculateBorders() {
    LC_DimArrowPoly::doCalculateBorders();
    const RS_Vector center = vertexAt(2);
    const double radius = std::abs(getArrowSize()) * (m_subType == BLANK ? 0.25 : 0.1);
    m_minV = RS_Vector::minimum(m_minV, {center.x - radius, center.y - radius, center.z});
    m_maxV = RS_Vector::maximum(m_maxV, {center.x + radius, center.y + radius, center.z});
}

void LC_ArrowDot::createVertexes(const double size) {
    initVertexes(6);

    double radius = (m_subType == BLANK) ? size * 0.25 : size * 0.1;

    setVertex(0, {-size,0}); // dimline end
    setVertex(1, {-radius,0}); // connection line
    setVertex(2, {0,0}); // center
    // just boundary points used for nearest point only
    setVertex(3, {-size + radius+radius,radius});
    setVertex(4, {-size +radius+radius,-radius});
    setVertex(5, {radius,0});

    positionFromZero();
    calculateBorders();
}
