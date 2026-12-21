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

#include "rs_dimlinear.h"
#include "rs_dimaligned.h"

#include<iostream>

#include "rs_constructionline.h"
#include "rs_debug.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_settings.h"

RS_DimLinearData::RS_DimLinearData() : extensionPoint1(false), extensionPoint2(false) {
}

RS_DimLinearData::RS_DimLinearData(const RS_DimLinearData& other) : extensionPoint1{other.extensionPoint1},
                                                                    extensionPoint2{other.extensionPoint2}, angle{other.angle},
                                                                    obliqueAngle{other.obliqueAngle} {
}

RS_DimLinearData::RS_DimLinearData(const RS_Vector& extensionPoint1, const RS_Vector& extensionPoint2, const double angle,
                                   const double oblique) : extensionPoint1(extensionPoint1), extensionPoint2(extensionPoint2), angle(angle),
                                                           obliqueAngle(oblique) {
}

RS_DimLinearData::~RS_DimLinearData() = default;

std::ostream& operator <<(std::ostream& os, const RS_DimLinearData& dd) {
    os << "(" << dd.extensionPoint1 << "," << dd.extensionPoint1 << ',' << dd.angle << ',' << dd.obliqueAngle << ',' << ")";
    return os;
}

/**
 * Constructor.
 *
 * @para parent Parent Entity Container.
 * @para d Common dimension geometrical data.
 * @para ed Extended geometrical data for linear dimension.
 */
RS_DimLinear::RS_DimLinear(RS_EntityContainer* parent, const RS_DimensionData& d, const RS_DimLinearData& ed)
    : RS_Dimension(parent, d), m_dimLinearData(ed) {
}

RS_DimLinear::RS_DimLinear(const RS_DimLinear& entity)
    : RS_Dimension(entity), m_dimLinearData(entity.m_dimLinearData) {
}

RS_DimLinear::RS_DimLinear(const RS_DimLinear& entity, bool copyChildren)
    : RS_Dimension(entity, copyChildren), m_dimLinearData(entity.m_dimLinearData) {}

std::unique_ptr<RS_DimLinear> RS_DimLinear::cloneRetainedTranslated(const RS_Vector& offset) const {
    RetainedDimensionBudget budget;
    return cloneRetainedTranslated(offset, budget);
}

std::unique_ptr<RS_DimLinear> RS_DimLinear::cloneRetainedTranslated(
        const RS_Vector& offset, RetainedDimensionBudget& budget) const {
    auto result = RS_DimAligned::cloneRetainedTranslatedCommon(*this, offset, budget);
    return std::unique_ptr<RS_DimLinear>(static_cast<RS_DimLinear*>(result.release()));
}

RS_Entity* RS_DimLinear::clone() const {
    auto* d = new RS_DimLinear(*this);
    return d;
}

RS_VectorSolutions RS_DimLinear::getRefPoints() const {
    return RS_VectorSolutions({
        m_dimLinearData.extensionPoint1,
        m_dimLinearData.extensionPoint2,
        m_dimGenericData.definitionPoint,
        m_dimGenericData.middleOfText
    });
}

void RS_DimLinear::setAngle(const double a) {
    m_dimLinearData.angle = RS_Math::correctAngle(a);
}

/**
 * Updates the sub entities of this dimension. Called when the
 * text or the position, alignment, .. changes.
 *
 */
void RS_DimLinear::doUpdateDim() {
    RS_DEBUG->print("RS_DimLinear::update");
    const double dimscale = getGeneralScale();
    const double dimexo = getExtensionLineOffset() * dimscale;
    const double dimexe = getExtensionLineExtension() * dimscale;

    // direction of dimension line
    const RS_Vector dirDim = RS_Vector::polar(100.0, m_dimLinearData.angle);

    // construction line for dimension line
    const RS_ConstructionLine dimLine(m_dimGenericData.definitionPoint, m_dimGenericData.definitionPoint + dirDim);

    const RS_Vector dimP1 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint1);
    const RS_Vector dimP2 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint2);

    const auto extLineStyle = m_dimStyleTransient->extensionLine();
    const bool showExtLine1 = extLineStyle->suppressFirstLine() == LC_DimStyle::ExtensionLine::DONT_SUPPRESS;
    const bool showExtLine2 = extLineStyle->suppressSecondLine() == LC_DimStyle::ExtensionLine::DONT_SUPPRESS;

    const auto dimLineStyle = m_dimStyleTransient->dimensionLine();

    const bool showDimLine1 = dimLineStyle->suppressFirstLine() == LC_DimStyle::DimensionLine::DONT_SUPPRESS;
    const bool showArrow1 = showExtLine1 && showDimLine1;
    const bool showDimLine2 = dimLineStyle->suppressSecondLine() == LC_DimStyle::DimensionLine::DONT_SUPPRESS;
    const bool showArrow2 = showExtLine2 && showDimLine2;

    // Definitive dimension line:
    createDimensionLine(dimP1, dimP2, showArrow1, showArrow2, showDimLine1, showDimLine2, m_dimGenericData.autoText);

    double extAngle1, extAngle2;

    const double extensionLine1Length = (m_dimLinearData.extensionPoint1 - dimP1).magnitude();
    const bool extensionLine1NonZero = extensionLine1Length < 1e-6;
    const bool extensionLine2NonZero = (m_dimLinearData.extensionPoint2 - dimP2).magnitude() < 1e-6;

    if (extensionLine1NonZero) {
        if (extensionLine2NonZero) {
            //boot extension points are in dimension line only rotate 90
            extAngle2 = m_dimLinearData.angle + M_PI_2;
        }
        else {
            //first extension point are in dimension line use second
            extAngle2 = m_dimLinearData.extensionPoint2.angleTo(dimP2);
        }
        extAngle1 = extAngle2;
    }
    else {
        //first extension point not are in dimension line use it
        extAngle1 = m_dimLinearData.extensionPoint1.angleTo(dimP1);
        if (extensionLine2NonZero) {
            extAngle2 = extAngle1;
        }
        else {
            extAngle2 = m_dimLinearData.extensionPoint2.angleTo(dimP2);
        }
    }

    RS_Vector vDimexo1, vDimexo2;
    if (getFixedLengthOn()) {
        const double dimfxl = getFixedLength() * dimscale;
        double extLength = extensionLine1Length;
        if (extLength - dimexo > dimfxl) {
            vDimexo1.setPolar(extLength - dimfxl, extAngle1);
        }
        extLength = (m_dimLinearData.extensionPoint2 - dimP2).magnitude();
        if (extLength - dimexo > dimfxl) {
            vDimexo2.setPolar(extLength - dimfxl, extAngle2);
        }
    }
    else {
        vDimexo1.setPolar(dimexo, extAngle1);
        vDimexo2.setPolar(dimexo, extAngle2);
    }

    // extension lines:

    if (showExtLine1) {
        const RS_Vector vDimexe1 = RS_Vector::polar(dimexe, extAngle1);
        addDimExtensionLine(m_dimLinearData.extensionPoint1 + vDimexo1, dimP1 + vDimexe1, true);
    }

    if (showExtLine2) {
        const RS_Vector vDimexe2 = RS_Vector::polar(dimexe, extAngle2);
        addDimExtensionLine(m_dimLinearData.extensionPoint2 + vDimexo2, dimP2 + vDimexe2, false);
    }
}

/**
 * @return Automatically created label for the default
 * measurement of this dimension.
 */
std::optional<double> RS_DimLinear::getMeasuredValue() const {
    if (!validMeasurementPoint(m_dimGenericData.definitionPoint) || !validMeasurementPoint(m_dimLinearData.extensionPoint1) ||
        !validMeasurementPoint(m_dimLinearData.extensionPoint2) || !std::isfinite(m_dimLinearData.angle)) return std::nullopt;
    const RS_Vector delta = m_dimLinearData.extensionPoint2 - m_dimLinearData.extensionPoint1;
    return finiteMeasurement(std::abs(delta.x * std::cos(m_dimLinearData.angle) + delta.y * std::sin(m_dimLinearData.angle)));
}

QString RS_DimLinear::getMeasuredLabel()  {
    // direction of dimension line
    const RS_Vector dirDim = RS_Vector::polar(100.0, m_dimLinearData.angle);

    // construction line for dimension line
    const RS_ConstructionLine dimLine(nullptr,
                                      RS_ConstructionLineData(m_dimGenericData.definitionPoint, m_dimGenericData.definitionPoint + dirDim));

    const RS_Vector dimP1 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint1);
    const RS_Vector dimP2 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint2);

    // Definitive dimension line:
    const double distance = dimP1.distanceTo(dimP2);
    m_dimMeasurement = distance; // fixme - or it should be converted value - dist?

    const double dist = prepareLabelLinearDistance(distance);
    QString distanceLabel = createLinearMeasuredLabel(dist);
    return distanceLabel;
}

bool RS_DimLinear::hasEndpointsWithinWindow(const RS_Vector& v1, const RS_Vector& v2) const {
    return m_dimLinearData.extensionPoint1.isInWindow(v1, v2) || m_dimLinearData.extensionPoint2.isInWindow(v1, v2);
}

void RS_DimLinear::move(const RS_Vector& offset) {
    RS_Dimension::move(offset);

    m_dimLinearData.extensionPoint1.move(offset);
    m_dimLinearData.extensionPoint2.move(offset);
    update();
}

void RS_DimLinear::rotate(const RS_Vector& center, const double angle) {
    const RS_Vector angleVector(angle);
    RS_Dimension::rotate(center, angleVector);
    m_dimLinearData.extensionPoint1.rotate(center, angleVector);
    m_dimLinearData.extensionPoint2.rotate(center, angleVector);
    m_dimLinearData.angle = RS_Math::correctAngle(m_dimLinearData.angle + angle);
    update();
}

void RS_DimLinear::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    RS_Dimension::rotate(center, angleVector);
    m_dimLinearData.extensionPoint1.rotate(center, angleVector);
    m_dimLinearData.extensionPoint2.rotate(center, angleVector);
    m_dimLinearData.angle = RS_Math::correctAngle(m_dimLinearData.angle + angleVector.angle());
    update();
}

void RS_DimLinear::scale(const RS_Vector& center, const RS_Vector& factor) {
    RS_Dimension::scale(center, factor);
    m_dimLinearData.extensionPoint1.scale(center, factor);
    m_dimLinearData.extensionPoint2.scale(center, factor);
    update();
}

void RS_DimLinear::getDimPoints(RS_Vector& dimP1, RS_Vector& dimP2) const {
    const RS_Vector dirDim = RS_Vector::polar(100.0, m_dimLinearData.angle);

    // construction line for dimension line
    const RS_ConstructionLine dimLine(
        nullptr, RS_ConstructionLineData(m_dimGenericData.definitionPoint, m_dimGenericData.definitionPoint + dirDim));

    dimP1 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint1);
    dimP2 = dimLine.getNearestPointOnEntity(m_dimLinearData.extensionPoint2);
}

void RS_DimLinear::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    RS_Dimension::mirror(axisPoint1, axisPoint2);
    m_dimLinearData.extensionPoint1.mirror(axisPoint1, axisPoint2);
    m_dimLinearData.extensionPoint2.mirror(axisPoint1, axisPoint2);

    RS_Vector vec;
    vec.setPolar(1.0, m_dimLinearData.angle);
    vec.mirror(RS_Vector(0.0, 0.0), axisPoint2 - axisPoint1);
    m_dimLinearData.angle = vec.angle();

    update();
}

void RS_DimLinear::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    //e->calculateBorders();
    if (getMin().isInWindow(firstCorner, secondCorner) && getMax().isInWindow(firstCorner, secondCorner)) {
        move(offset);
    }
    else {
        //RS_Vector v = data.definitionPoint - edata.extensionPoint2;
        //double len = edata.extensionPoint2.distanceTo(data.definitionPoint);
        //double ang1 = edata.extensionPoint1.angleTo(edata.extensionPoint2)
        //              + M_PI_2;

        if (m_dimLinearData.extensionPoint1.isInWindow(firstCorner, secondCorner)) {
            m_dimLinearData.extensionPoint1.move(offset);
        }
        if (m_dimLinearData.extensionPoint2.isInWindow(firstCorner, secondCorner)) {
            m_dimLinearData.extensionPoint2.move(offset);
        }

        /*
        double ang2 = edata.extensionPoint1.angleTo(edata.extensionPoint2)
       + M_PI_2;

        double diff = RS_Math::getAngleDifference(ang1, ang2);
        if (diff>M_PI) {
            diff-=2*M_PI;
        }

  if (fabs(diff)>M_PI_2) {
            ang2 = RS_Math::correctAngle(ang2+M_PI);
        }

        RS_Vector v;
        v.setPolar(len, ang2);
        data.definitionPoint = edata.extensionPoint2 + v;
                */
    }
    updateDim(true);
}

void RS_DimLinear::moveRef(const RS_Vector& ref, const RS_Vector& offset) {
    if (ref.distanceTo(m_dimGenericData.definitionPoint) < 1.0e-4) {
        m_dimGenericData.definitionPoint += offset;
        updateDim(true);
    }
    else if (ref.distanceTo(m_dimGenericData.middleOfText) < 1.0e-4) {
        m_dimGenericData.middleOfText += offset;
        updateDim(false);
    }
    else if (ref.distanceTo(m_dimLinearData.extensionPoint1) < 1.0e-4) {
        m_dimLinearData.extensionPoint1 += offset;
        updateDim(true);
    }
    else if (ref.distanceTo(m_dimLinearData.extensionPoint2) < 1.0e-4) {
        m_dimLinearData.extensionPoint2 += offset;
        updateDim(true);
    }
}

/**
 * Dumps the point's data to stdout.
 */
std::ostream& operator <<(std::ostream& os, const RS_DimLinear& d) {
    os << " DimLinear: " << d.getGenericData() << "\n" << d.getEData() << "\n";
    return os;
}
