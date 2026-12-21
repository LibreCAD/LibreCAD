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

#include "rs_dimension.h"

#include <QRegularExpression>
#include <QLocale>

#include "lc_dimarc.h"
#include "lc_align.h"
#include "lc_dimarrowregistry.h"
#include "lc_linemath.h"
#include "muParser.h"
#include "rs_arc.h"
#include "rs_graphicview.h"
#include "rs_information.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "rs_pen.h"
#include "rs_settings.h"
#include "rs_units.h"

class LC_ArrowHeadOpen;

QString RS_Dimension::getMeasuredValueText() const {
    const auto measurement = getMeasuredValue();
    if (!measurement) return {};
    double value = *measurement;
    if (rtti() == RS2::EntityDimAngular) value = RS_Math::rad2deg(value);
    if (!std::isfinite(value)) return {};
    if (value == 0.0) value = 0.0;
    return QLocale::c().toString(value, 'g', QLocale::FloatingPointShortest);
}

QString RS_Dimension::getFormattedValueText() const {
    const RS_MText* primary = nullptr;
    const RS_MText* symbol = nullptr;
    for (const RS_Entity* entity : *this) {
        if (entity == nullptr || entity->rtti() != RS2::EntityMText) continue;
        const auto* text = static_cast<const RS_MText*>(entity);
        if (primary == nullptr) primary = text;
        else if (symbol == nullptr) symbol = text;
        else return {};
    }
    if (primary == nullptr) return {};
    const QString value = RS_MText::toPlainLine(primary->getText());
    if (value.isEmpty()) return {};
    if (symbol != nullptr) {
        const auto* arc = dynamic_cast<const LC_DimArc*>(this);
        if (arc == nullptr || arc->getArcSymbol() != 1 || symbol->getText() != QStringLiteral("∩")) return {};
        return QStringLiteral("∩ ") + value;
    }
    return value;
}

namespace {
    // Issue #1953: Use calculations in custom Dimension text #1953
    // Evaluate a single expression
    // If the expression is not valid, the input expression is returned
    QString evaluateFunction(const QString& expression, double dimValue) {
        // the minimum expression must contain "{<>}", minimum size = 4
        if (expression.size() < 4) {
            return expression;
        }
        // Assuming front/end "{}"
        QString expr = expression.mid(1, expression.size() - 2);
        const QString variable("a");
        expr.replace("<>", variable);
        try {
            mu::Parser p;

#ifdef _UNICODE
            p.DefineVar(variable.toStdWString(), &dimValue);
            p.SetExpr(expr.toStdWString());
#else
            p.DefineVar(variable.toStdString(), &dimValue); p.SetExpr(expr.toStdString());
#endif

            const double functionValue = p.Eval();
            return QString::number(functionValue);
        }
        catch (...) {
            return expression;
        }
    }

    /**
     * @brief functionalText evaluate expressions of dimension value
     * @param dimText   functional expressions of dimension value:
     *                  must be specified within curly brackets {};
     *                  must be valid expressions:
     *                  {<>*<>} will be replaced by the value squared x^2
     *                  {exp(<>) * <>} will be replaced by the function value of x*exp(x)
     *                  {sin(<>) + 1} will be replaced by the value sin(x) + 1
     * @param dimValue the dimension value used to evaluate the expression
     * @return the text with functional expressions evaluated
     */
    QString functionalText(const QString& dimText, const double dimValue) {
        // matching "{*<>*<>*}"
        static const QRegularExpression re{R"({([^{}<>]*(<>)[^{}<>]*)*})"};
        const QRegularExpressionMatch match = re.match(dimText);
        if (!match.hasMatch()) {
            return dimText;
        }

        QString ret = dimText;
        for (int i = 0; i <= match.lastCapturedIndex(); ++i) {
            QString captured = match.captured(i);
            QString functionValue = evaluateFunction(captured, dimValue);
            ret.replace(captured, functionValue);
        }
        return ret;
    }
}

RS_DimensionData::RS_DimensionData(const RS_DimensionData& other) : RS_Flags(other), definitionPoint(other.definitionPoint),
                                                                    middleOfText(other.middleOfText), valign(other.valign),
                                                                    halign(other.halign), lineSpacingStyle(other.lineSpacingStyle),
                                                                    lineSpacingFactor(other.lineSpacingFactor), text(other.text),
                                                                    style(other.style), angle(other.angle),
                                                                    horizontalAxisDirection(other.horizontalAxisDirection),
                                                                    autoText{other.autoText}, flipArrow1{other.flipArrow1},
                                                                    flipArrow2{other.flipArrow2} {
    if (other.m_dimStyleOverride != nullptr) {
        m_dimStyleOverride.reset(other.m_dimStyleOverride->getCopy());
    }
    else {
        m_dimStyleOverride.reset();
    }
}

RS_DimensionData::RS_DimensionData() : definitionPoint(false), middleOfText(false), text(""), style("") {
    m_dimStyleOverride.reset();
}

/**
 * Constructor with initialization.
 *

 * @param definitionPoint Definition point.
 * @param middleOfText Middle point of dimension text.
 * @param valign Vertical alignment.
 * @param halign Horizontal alignment.
 * @param lineSpacingStyle Line spacing style.
 * @param lineSpacingFactor Line spacing factor.
 * @param text Text string entered explicitly by user or null
 *         or "<>" for the actual measurement or " " (one blank space).
 *         for suppressing the text.
 * @param style Dimension style name.
 * @param angle Rotation angle of dimension text away from
 *         default orientation.
 * @param hdir
 * @param autoTextLocation
 * @param dsOverride
 * @param flipArr1
 * @param flipArr2
 */
RS_DimensionData::RS_DimensionData(const RS_Vector& definitionPoint, const RS_Vector& middleOfText, const RS_MTextData::VAlign valign,
                                   const RS_MTextData::HAlign halign, const RS_MTextData::MTextLineSpacingStyle lineSpacingStyle,
                                   const double lineSpacingFactor, const QString& text, const QString& style, const double angle,
                                   const double hdir, const bool autoTextLocation, LC_DimStyle* dsOverride, const bool flipArr1,
                                   const bool flipArr2) : definitionPoint(definitionPoint), middleOfText(middleOfText), valign(valign),
                                                          halign(halign), lineSpacingStyle(lineSpacingStyle),
                                                          lineSpacingFactor(lineSpacingFactor), text(text), style(style), angle(angle),
                                                          horizontalAxisDirection(hdir), autoText{autoTextLocation}, flipArrow1{flipArr1},
                                                          flipArrow2{flipArr2} {
    m_dimStyleOverride.reset(dsOverride);
}

std::ostream& operator <<(std::ostream& os, const RS_DimensionData& dd) {
    os << "(" << dd.definitionPoint << ',' << dd.middleOfText << ',' << dd.valign << ',' << dd.halign << ',' << dd.lineSpacingStyle << ','
        << dd.lineSpacingFactor << ',' << dd.text.toLatin1().data() << ',' << dd.style.toLatin1().data() << ',' << dd.angle << ")";
    return os;
}

/**
 * Constructor.
 */
RS_Dimension::RS_Dimension(RS_EntityContainer* parent, const RS_DimensionData& d)
    : RS_EntityContainer(parent), m_dimGenericData(std::move(d)) {
}

RS_Dimension::RS_Dimension(const RS_Dimension& entity) : RS_Dimension(entity, true) {}

RS_Dimension::RS_Dimension(const RS_Dimension& entity, bool copyChildren)
    : RS_EntityContainer(entity, copyChildren), m_dimGenericData(entity.getGenericData()), m_dimMeasurement(entity.m_dimMeasurement) {
    if (!copyChildren) return;
    // Arrow clones rebuild their shape; retain each component's drawing properties.
    for (unsigned i = 0; i < count(); ++i) {
        RS_Entity* copy = entityAt(i);
        const RS_Entity* source = entity.entityAt(i);
        if (copy == nullptr || copy == source) {
            continue;
        }
        copy->setPen(source->getPen(false));
        copy->setLayer(source->getLayer(false));
        copy->setFlags(source->getFlags() & ~RS2::FlagsTransient);
    }
}

RS_Vector RS_Dimension::doGetNearestRef(const RS_Vector& coord, double* dist) const {
    // override the RS_EntityContainer method
    // use RS_Entity instead for refpoint dragging
    return RS_Entity::doGetNearestRef(coord, dist);
}

RS_Vector RS_Dimension::doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const {
    // override the RS_EntityContainer method
    // use RS_Entity instead for refpoint dragging
    return RS_Entity::doGetNearestSelectedRef(coord, dist);
}

/**
 * @return Dimension text. Either a text the user defined or
 *         the measured text.
 *
 * @param resolve false: return plain value. true: return measured
 *      label if appropriate.
 * @see getMeasuredLabel
 */
QString RS_Dimension::getLabel(const bool resolve) {
    if (!resolve) {
        return m_dimGenericData.text;
    }

    QString ret = "";

    // One space suppresses the text:
    if (m_dimGenericData.text == " ") {
        ret.clear();
    }

    // No text prints actual measurement:
    else if (m_dimGenericData.text.isEmpty()) {
        ret = getMeasuredLabel();
    }

    // Others print the text (<> is replaced by the measurement)
    else {
        const QString measuredStr = getMeasuredLabel();
        bool okay = false;
        const double measured = measuredStr.toDouble(&okay);

        // Issue #1953: support expressions of measured
        // {<>*<>} for the squared value
        // {sqrt(<>)} for the square root
        if (okay) {
            ret = functionalText(m_dimGenericData.text, measured);
        }
        ret = ret.replace(QString("<>"), measuredStr);
    }

    return ret;
}

/**
 * Sets a new text for the label.
 */
void RS_Dimension::setLabel(const QString& l) {
    m_dimGenericData.text = l;
}

/**
 * Find intersections between a line and an EntityContainer.  Solutions are
 * sorted along the line before returning.
 *
 * @param l
 * @param c
 * @param infiniteLine Treat the line as infinitely long in both directions.
 */
RS_VectorSolutions RS_Dimension::getIntersectionsLineContainer(const RS_Line* l, const RS_EntityContainer* c, const bool infiniteLine) {
    RS_VectorSolutions solutionsInitial;
    RS_VectorSolutions solutionsFiltered;
    constexpr double tol = 1.0e-4; // fixme - sand - options for tolerance?

    // Find all intersections, including those beyond limits of container
    // entities.
    for (const RS_Entity* e : *c) {
        solutionsInitial.push_back(RS_Information::getIntersection(l, e, false));
    }

    // Filter solutions based on whether they are actually on any entities.
    for (const RS_Vector& vp : solutionsInitial) {
        for (const RS_Entity* e : *c) {
            if (e->isConstruction(true) || e->isPointOnEntity(vp, tol)) {
                // the intersection is at least on the container, now check the line:
                if (infiniteLine) {
                    // The line is treated as infinitely long so we don't need to
                    // check if the intersection is on the line.
                    solutionsFiltered.push_back(vp);
                    break;
                }
                if (l->isConstruction(true) || l->isPointOnEntity(vp, tol)) {
                    solutionsFiltered.push_back(vp);
                    break;
                }
            }
        }
    }

    /**
     * We cannot sort the solutions in place because getVector() returns a
     * const vector, so first construct a copy:
     */
    std::vector<RS_Vector> solutionsSorted(solutionsFiltered.getVector());
    std::sort(solutionsSorted.begin(), solutionsSorted.end(), [l](const RS_Vector& lhs, const RS_Vector& rhs) {
        return l->getProjectionValueAlongLine(lhs) < l->getProjectionValueAlongLine(rhs);
    });

    return RS_VectorSolutions(solutionsSorted);
}

RS_Pen RS_Dimension::getPenForText() const {
    RS_Pen result(getTextColor(), RS2::WidthByBlock, RS2::SolidLine);
    return result;
}

RS_Pen RS_Dimension::getPenExtensionLine(const bool first) const {
    const QString name = first ? m_dimStyleTransient->extensionLine()->lineTypeFirstRaw()
                               : m_dimStyleTransient->extensionLine()->lineTypeSecondRaw();
    RS_Pen result(getExtensionLineColor(), getExtensionLineWidth(), /*RS2::LineByBlock*/ RS2::LineByBlock);
    // Carries a custom name (setLineTypeName derives the same enum
    // lineTypeFirst()/lineTypeSecond() would give; the style's own raw
    // string and enum are always kept in sync) so it survives a save.
    result.setLineTypeName(name);
    return result;
}

RS_Pen RS_Dimension::getPenDimensionLine() const {
    RS_Pen result(getDimensionLineColor(), getDimensionLineWidth(), /*RS2::LineByBlock*/ RS2::LineByBlock);
    result.setLineTypeName(m_dimStyleTransient->dimensionLine()->lineTypeName());
    return result;
}

RS_MText* RS_Dimension::createDimText(const RS_Vector& textPos, const double textHeight, const double textAngle) {
    const RS_MTextData data = createDimTextData(textPos, textHeight, textAngle);
    return addDimText(data);
}

RS_MText* RS_Dimension::addDimText(const RS_MTextData& textData) {
    const auto mtext = new RS_MText(this, textData);
    addDimComponentEntity(mtext, getPenForText());
    mtext->update();
    return mtext;
}

RS_MTextData RS_Dimension::createDimTextData(const RS_Vector& textPos, const double textHeight, const double textAngle) {
    auto textData = RS_MTextData(textPos, textHeight, 30.0, RS_MTextData::VAMiddle, RS_MTextData::HACenter, RS_MTextData::LeftToRight,
                                 RS_MTextData::Exact, 1.0, getLabel(), getTextStyle(), textAngle);
    return textData;
}

/**
 * Creates a horizontal-text dimensioning line (line with one, two or no arrows
 * and "inside horizontal" text).
 *
 * @param p1
 * @param p2
 * @param showArrow1
 * @param showArrow2
 * @param showLine1
 * @param showLine2
 * @param forceAutoText Automatically reposition the text label.
 */
void RS_Dimension::createHorizontalTextDimensionLine(const RS_Vector& p1, const RS_Vector& p2, bool showArrow1, bool showArrow2,
                                                     bool showLine1, bool showLine2, bool forceAutoText) {
    double dimscale = getGeneralScale();
    double dimtxt = getTextHeight() * dimscale;
    double dimgap = getDimensionLineGap() * dimscale;
    // double dimOffset = getVerticalDistanceToDimLine() * dimscale;

    bool drawFrameAroundText = std::signbit(dimgap);
    if (drawFrameAroundText) {
        dimgap = -dimgap;
    }

    // length of dimension line:
    double distance = p1.distanceTo(p2);
    // arrow size:
    double arrowSize = getArrowSize() * dimscale;

    RS_Pen dimensionLinePen = getPenDimensionLine();

    // Create dimension line:
    auto dimensionLine = std::make_unique<RS_Line>(this, p1, p2);
    RS_Line* dimensionLineInside1{nullptr};
    RS_Line* dimensionLineInside2{nullptr};
    RS_Line* dimensionLineOutside1{nullptr};
    RS_Line* dimensionLineOutside2{nullptr};
    dimensionLine->setPen(dimensionLinePen);
    dimensionLine->setLayer(nullptr);

    // Text label:

    RS_Vector textPos;
    double textAngle = 0.0;
    bool autoText = !m_dimGenericData.middleOfText.valid || forceAutoText;

    if (autoText) {
        textPos = dimensionLine->getMiddlePoint();

        //// the next update should still be able to adjust this
        ////   auto text position. leave it invalid
        m_dimGenericData.middleOfText = textPos;
    }
    else {
        textPos = m_dimGenericData.middleOfText;
    }

    auto* text = createDimText(textPos, dimtxt, textAngle);

    // evaluate intersection between dim line and text
    double textIntersectionLength = 0.0;
    double w = (text->getUsedTextWidth() / 2) + dimgap;
    double h = (text->getUsedTextHeight() / 2) + dimgap;

    // textCorner variables correspond to the corners of the text bounding box
    // if the text were to be positioned in the center of the dimensionLine.
    RS_Vector textCorner1 = dimensionLine->getMiddlePoint() - RS_Vector{w, h};
    RS_Vector textCorner2 = dimensionLine->getMiddlePoint() + RS_Vector{w, h};
    RS_EntityContainer c;
    c.addRectangle(textCorner1, textCorner2);

    // treat line as infinitely long in both directions
    RS_VectorSolutions sol1 = getIntersectionsLineContainer(dimensionLine.get(), &c, true);
    textIntersectionLength = sol1.get(0).distanceTo(sol1.get(1));

    // determine if we should use outside arrows
    bool outsideArrows = (textIntersectionLength + (3 * arrowSize)) > distance;

    // add arrows
    // arrow angles:
    double arrowAngle1 = outsideArrows ? dimensionLine->getAngle1() : dimensionLine->getAngle2();
    double arrowAngle2 = outsideArrows ? dimensionLine->getAngle2() : dimensionLine->getAngle1();
    const bool showArrows = arrowSize > 1e-6 * p1.distanceTo(p2);
    if (outsideArrows) {
        // extend dimension line outside arrows
        if (showArrows) {
            auto dir = RS_Vector::polar(arrowSize * 2, dimensionLine->getAngle1());

            dimensionLineOutside1 = new RS_Line{this, p1 - dir, p1};
            dimensionLineOutside1->setPen(dimensionLinePen);

            dimensionLineOutside2 = new RS_Line{this, p2 + dir, p2};
            dimensionLineOutside2->setPen(dimensionLinePen);
        }

        // move text to the side if it won't fit either
        if (textIntersectionLength > distance && autoText) {
            double dist = (textIntersectionLength + distance) / 2.0 + (arrowSize * 2);
            RS_Vector distH = RS_Vector::polar(dist, arrowAngle1);
            text->move(distH);
            textPos = text->getInsertionPoint();
            m_dimGenericData.middleOfText = textPos;
        }
    }
    double dimtsz = getTickSize() * dimscale;
    LC_DimArrowRegistry dimArrowRegistry;
    auto arrowStyle = m_dimStyleTransient->arrowhead();
    [[maybe_unused]]bool firstArrowIsObliqueOrArch = false;
    [[maybe_unused]]bool secondArrowIsObliqueOrArch = false;

    if (dimtsz < 0.01) {
        //display arrow
        if (showArrows) {
            if (showArrow1) {
                auto firstArrowName = arrowStyle->obtainFirstArrowName();
                auto arrow = dimArrowRegistry.createArrowBlock(this, firstArrowName, p1, arrowAngle1, arrowSize);
                addArrow(arrow.first, dimensionLinePen);
                firstArrowIsObliqueOrArch = dimArrowRegistry.isObliqueOrArchArrow(firstArrowName);
            }

            if (showArrow2) {
                auto secondArrowName = arrowStyle->obtainSecondArrowName();
                auto arrow = dimArrowRegistry.createArrowBlock(this, secondArrowName, p2, arrowAngle2, arrowSize);
                addArrow(arrow.first, dimensionLinePen);
                secondArrowIsObliqueOrArch = dimArrowRegistry.isObliqueOrArchArrow(secondArrowName);
            }
        }
    }
    else {
        if (showArrow1) {
            // tick 1
            auto arrow = dimArrowRegistry.createArrowBlock(this,
                LC_DimArrowRegistry::ArrowInfo::ARROW_TYPE_OBLIQUE, p1, arrowAngle1,
                                                           arrowSize);
            addArrow(arrow.first, dimensionLinePen);
            firstArrowIsObliqueOrArch = true;
        }
        if (showArrow2) {
            // tick 2:
            auto arrow = dimArrowRegistry.createArrowBlock(this,
                LC_DimArrowRegistry::ArrowInfo::ARROW_TYPE_OBLIQUE, p2, arrowAngle2,
                                                           arrowSize);
            addArrow(arrow.first, dimensionLinePen);
            secondArrowIsObliqueOrArch = true;
        }
    }

    /*
      bool displayArrows = dimtsz < 0.01 && showArrows;
      if (displayArrows) {
          //display arrow
          // Arrows:
          RS_SolidData sd{};

          if (arrow1) {
              // arrow 1
              auto arrow = new RS_Solid(this, sd);
              arrow->shapeArrow(p1,arrowAngle1, arrowSize);
              addDimComponentEntity(arrow, dimensionLinePen);
          }

          if (arrow2) {
              // arrow 2:
              auto arrow = new RS_Solid(this, sd);
              arrow->shapeArrow(p2,arrowAngle2, arrowSize);
              addDimComponentEntity(arrow, dimensionLinePen);
          }
      }
      else {
          //display ticks
          RS_Vector tickVector = RS_Vector::polar(dimtsz, arrowAngle1 + M_PI * 0.25); //tick is 45 degree away
          if (arrow1) {
              // tick 1
              addDimComponentLine(p1 - tickVector, p1 + tickVector, dimensionLinePen);
          }
          if (arrow2) {// tick 2:
              addDimComponentLine(p2 - tickVector, p2 + tickVector, dimensionLinePen);
          }
      }

      */

    if (drawFrameAroundText) {
        addBoundsAroundText(dimgap, text);
    }

    // calculate split dimension lines
    bool splitDimensionLine = false;
    // if (!outsideArrows) {
    w = (text->getUsedTextWidth() / 2) + dimgap;
    h = (text->getUsedTextHeight() / 2) + dimgap;
    RS_Vector s1 = text->getInsertionPoint() - RS_Vector{w, h};
    RS_Vector s2 = text->getInsertionPoint() + RS_Vector{w, h};
    c.clear();
    c.addRectangle(s1, s2);
    sol1 = getIntersectionsLineContainer(dimensionLine.get(), &c);
    if (sol1.size() > 1) {
        // the text bounding box intersects dimensionLine on two sides
        splitDimensionLine = true;
        s1 = sol1.get(0);
        s2 = sol1.get(1);
    }
    else if (sol1.size() == 1) {
        // the text bounding box intersects dimensionLine on one side
        splitDimensionLine = true;
        if (RS_Information::isPointInsideContour(p1, &c)) {
            // the dimension line begins inside the text bounds
            s1 = p1;
            s2 = sol1.get(0);
        }
        else {
            // the dimension line ends inside the text bounds
            s1 = sol1.get(0);
            s2 = p2;
        }
    }
    else {
        // the text bounding box does not intersect with dimensionLine, but we
        // should still check if dimensionLine endpoints are completely inside
        // the bounding box.
        if (RS_Information::isPointInsideContour(p1, &c)) {
            splitDimensionLine = true;
            s1 = p1;
            s2 = p2;
        }
    }

    if (splitDimensionLine) {
        if (showLine1) {
            dimensionLineInside1 = new RS_Line{this, p1, s1};
        }
        if (showLine2) {
            dimensionLineInside2 = new RS_Line{this, s2, p2};
        }
    }

    // finally, add the dimension line(s) and text to the drawing
    if (outsideArrows && dimensionLineOutside1 != nullptr) {
        if (showLine1) {
            addDimComponentEntity(dimensionLineOutside1, dimensionLinePen);
        }
        else {
            delete dimensionLineOutside1;
        }
        if (showLine2) {
            addDimComponentEntity(dimensionLineOutside2, dimensionLinePen);
        }
        else {
            delete dimensionLineOutside2;
        }
    }

    if (splitDimensionLine) {
        auto dimLine = m_dimStyleTransient->dimensionLine();
        if (outsideArrows) {
            if (dimLine->drawPolicyForOutsideText() == LC_DimStyle::DimensionLine::DRAW_EVEN_IF_ARROWHEADS_ARE_OUTSIDE) {
                addDimComponentEntity(dimensionLineInside1, dimensionLinePen);
                addDimComponentEntity(dimensionLineInside2, dimensionLinePen);
            }
            else {
                delete dimensionLineInside1;
                delete dimensionLineInside2;
            }
        }
        else {
            addDimComponentEntity(dimensionLineInside1, dimensionLinePen);
            addDimComponentEntity(dimensionLineInside2, dimensionLinePen);
        }
    }
    else {
        addDimComponentEntity(dimensionLine.release(), dimensionLinePen);
    }
}

void RS_Dimension::determineTextAreaBounds(RS_VectorSolutions& sol, const RS_MText* text, const double dimGap) {
    const double w = (text->getUsedTextWidth() / 2) + dimGap;
    const double h = (text->getUsedTextHeight() / 2) + dimGap;

    sol.push_back({-w, -h});
    sol.push_back({-w, h});
    sol.push_back({w, h});
    sol.push_back({w, -h});

    double ofsx = 0.0;
    double ofsy = 0.0;

    switch (text->getHAlign()) {
        case RS_MTextData::HALeft:
            ofsx = w;
            break;
        case RS_MTextData::HARight:
            ofsx = -w;
            break;
        default: ;
    }

    switch (text->getVAlign()) {
        case RS_MTextData::VABottom:
            ofsy = h;
            break;
        case RS_MTextData::VATop:
            ofsy = -h;
            break;
        default: ;
    }

    sol.move(RS_Vector(ofsx, ofsy, 0.0));
    sol.rotate(RS_Vector(0, 0, 0), text->getAngle());
    sol.move(text->getInsertionPoint());
}

void RS_Dimension::addBoundsAroundText(const double dimgap, const RS_MText* text) {
    RS_VectorSolutions sol(4);
    determineTextAreaBounds(sol, text, dimgap);
    addDimDimensionLine(sol[0], sol[1]);
    addDimDimensionLine(sol[1], sol[2]);
    addDimDimensionLine(sol[2], sol[3]);
    addDimDimensionLine(sol[3], sol[0]);
}

void RS_Dimension::addArrow(RS_Entity* arrow, const RS_Pen& dimensionPen) {
    addDimComponentEntity(arrow, dimensionPen);
    if (arrow->rtti() == RS2::EntityInsert) {
        arrow->update();
    }
}

namespace {
bool isDirectionalArrow(const QString& name) {
    LC_DimArrowRegistry::ArrowInfo info;
    // A custom block can represent an arbitrary symbol. Leave its direction to the user.
    if (!LC_DimArrowRegistry::getArrowInfoByBlockName(name, info)) {
        return false;
    }
    switch (info.type) {
        case ARROWHEAD_CLOSED_FILLED:
        case ARROWHEAD_OPEN:
        case ARROWHEAD_RIGHT_ANGLE:
        case ARROWHEAD_OPEN_30:
        case ARROWHEAD_CLOSED:
        case ARROWHEAD_CLOSED_BLANK:
        case ARROWHEAD_DATUM_TRIANGLE_FILLED:
        case ARROWHEAD_DATUM_TRIANGLE:
            return true;
        default:
            return false;
    }
}

struct AlignedFit {
    bool textOutside;
    bool arrowsOutside;
};

AlignedFit fitAlignedDimension(const LC_DimStyle::Text& text, RS2::EntityType type,
                               double distance, double textSpan, double arrowSpan) {
    using Text = LC_DimStyle::Text;
    const bool forced = text.extLinesRelativePlacement() == Text::PLACE_ALWAYS_INSIDE;
    // DIMTIX has the opposite text-placement rule for a diameter.
    if (forced && type == RS2::EntityDimDiametric) {
        return {true, arrowSpan > distance};
    }
    if (textSpan + arrowSpan <= distance) {
        return {false, false};
    }
    if (forced) {
        return {false, true};
    }
    const bool textFits = textSpan <= distance;
    const bool arrowsFit = arrowSpan <= distance;
    switch (text.unsufficientSpacePolicy()) {
        case Text::OUTSIDE_EXT_LINES:
            return {true, true};
        case Text::ARROW_FIRST_THEN_TEXT:
            return {!textFits, true};
        case Text::TEXT_FIRST_THEN_ARROW:
            return {true, !arrowsFit};
        case Text::EITHER_TEXT_OR_ARROW:
            // If either item fits alone, keep the one that uses more of the available span.
            if (textFits && arrowsFit) {
                return {textSpan < arrowSpan, textSpan >= arrowSpan};
            }
            return {!textFits, !arrowsFit};
    }
    return {!textFits, !arrowsFit};
}
}

/**
 * Creates an aligned-text dimensioning line (line with one, two or no arrows
 * and aligned text).
 *
 * @param p1
 * @param p2
 * @param showArrow1
 * @param showArrow2
 * @param showLine1
 * @param showLine2
 * @param forceAutoText Automatically reposition the text label.
 */
void RS_Dimension::createAlignedTextDimensionLine(const RS_Vector& p1, const RS_Vector& p2, bool showArrow1, bool showArrow2,
                                                  [[maybe_unused]] bool showLine1, [[maybe_unused]] bool showLine2, bool forceAutoText) {
    const double dimscale = getGeneralScale();
    const double dimtxt = getTextHeight() * dimscale;
    double dimgap = getDimensionLineGap() * dimscale;

    const bool drawFrameAroundText = std::signbit(dimgap);
    if (drawFrameAroundText) {
        dimgap = -dimgap;
    }

    const double distance = p1.distanceTo(p2);
    const double dimAngle1 = p1.angleTo(p2);
    const double dimAngle2 = p2.angleTo(p1);
    const double dimtsz = getTickSize() * dimscale;
    const bool useTicks = dimtsz >= 0.01;
    const double arrowSize = useTicks ? dimtsz : getArrowSize() * dimscale;
    const auto* arrowStyle = m_dimStyleTransient->arrowhead();
    const auto tickName = LC_DimArrowRegistry::ArrowInfo::ARROW_TYPE_OBLIQUE;
    const QString firstName = useTicks ? tickName : arrowStyle->obtainFirstArrowName();
    const QString secondName = useTicks ? tickName : arrowStyle->obtainSecondArrowName();
    const bool directional1 = showArrow1 && isDirectionalArrow(firstName);
    const bool directional2 = showArrow2 && isDirectionalArrow(secondName);

    const RS_Pen dimensionPen = getPenDimensionLine();
    auto* dimensionLine = addDimComponentLine(p1, p2, dimensionPen);

    bool corrected = false;
    const double textAngle = RS_Math::makeAngleReadable(dimAngle1, true, &corrected);
    const bool autoText = !m_dimGenericData.middleOfText.valid || forceAutoText;
    RS_Vector textPos = m_dimGenericData.middleOfText;
    if (autoText) {
        const double normal = dimAngle1 + (corrected ? -M_PI_2 : M_PI_2);
        const double offset = getVerticalDistanceToDimLine() * dimscale + dimtxt / 2.;
        textPos = (p1 + p2) * 0.5 + RS_Vector::polar(offset, normal);
        m_dimGenericData.middleOfText = textPos;
    }

    auto* text = createDimText(textPos, dimtxt, textAngle);
    const double usedTextWidth = text->getUsedTextWidth();
    const double textSpan = autoText && usedTextWidth > 0. ? usedTextWidth + 2. * dimgap : 0.;
    // Preserve the existing clearance of 2.5 arrow sizes for a pair of heads.
    const double arrowSpan = (directional1 + directional2) * 1.25 * arrowSize;
    const auto* textStyle = m_dimStyleTransient->text();
    const auto fit = fitAlignedDimension(*textStyle, rtti(), distance, textSpan, arrowSpan);
    if (fit.textOutside && textSpan > 0.) {
        text->move(RS_Vector::polar((usedTextWidth + distance) / 2. + dimgap, textAngle));
    }

    if (drawFrameAroundText) {
        addBoundsAroundText(dimgap, text);
    }

    const bool suppress = fit.arrowsOutside && arrowStyle->isSuppressArrows() &&
        textStyle->extLinesRelativePlacement() == LC_DimStyle::Text::PLACE_ALWAYS_INSIDE;
    LC_DimArrowRegistry registry;
    const double obliqueExtent = m_dimStyleTransient->dimensionLine()->distanceBeyondExtLinesForObliqueStroke() * dimscale;
    const auto addEnd = [&](const RS_Vector& tip, double inward, double outward, const QString& name,
                            bool directional, bool flipped) {
        if (suppress && directional) {
            return tip;
        }
        // A manual flip reverses this end's automatic direction without changing the stored flag.
        const bool outside = (fit.arrowsOutside && directional) != (flipped && !useTicks);
        const auto arrow = registry.createArrowBlock(this, name, tip, outside ? inward : outward, arrowSize);
        addArrow(arrow.first, dimensionPen);
        if (LC_LineMath::isMeaningful(obliqueExtent) && registry.isObliqueOrArchArrow(name)) {
            addDimComponentLine(tip, tip + RS_Vector::polar(obliqueExtent, outward), dimensionPen);
        }
        const double inset = outside ? -2.0 : 1.0 - arrow.second;
        return tip + RS_Vector::polar(inset * arrowSize, inward);
    };
    if (showArrow1) {
        dimensionLine->setStartpoint(addEnd(p1, dimAngle1, dimAngle2, firstName, directional1, isFlipArrow1()));
    }
    if (showArrow2) {
        dimensionLine->setEndpoint(addEnd(p2, dimAngle2, dimAngle1, secondName, directional2, isFlipArrow2()));
    }
}

/**
 * Creates a dimensioning line (line with one, two or no arrows and a text).
 *
 * @param dimLineStart
 * @param dimLineEnd
 * @param showArrow1
 * @param showArrow2
 * @param showLine1
 * @param showLine2
 * @param forceAutoText Automatically reposition the text label.
 */
void RS_Dimension::createDimensionLine(const RS_Vector& dimLineStart, const RS_Vector& dimLineEnd, const bool showArrow1,
                                       const bool showArrow2, const bool showLine1, const bool showLine2, const bool forceAutoText) {
    if (getInsideHorizontalText()) {
        createHorizontalTextDimensionLine(dimLineStart, dimLineEnd, showArrow1, showArrow2, showLine1, showLine2, forceAutoText);
    }
    else {
        createAlignedTextDimensionLine(dimLineStart, dimLineEnd, showArrow1, showArrow2, showLine1, showLine2, forceAutoText);
    }
}

/**
 * @return general factor for linear dimensions. $DIMLFAC
 */
double RS_Dimension::getGeneralFactor() const {
    return m_dimStyleTransient->scaling()->linearFactor();
    // return getGraphicVariable("$DIMLFAC", 1.0, 40);
}

/**
 * @return General scale for dimensions (DIMSCALE)
 */
double RS_Dimension::getGeneralScale() const {
    return m_dimStyleTransient->scaling()->scale();
    // return getGraphicVariable("$DIMSCALE", 1.0, 40);
}

/**
 * @return arrow size in drawing units - $DIMASZ
 */
double RS_Dimension::getArrowSize() const {
    return m_dimStyleTransient->arrowhead()->size();
    // return getGraphicVariable("$DIMASZ", 2.5, 40);
}

/**
 * @return tick size in drawing units - $DIMTSZ
 */
double RS_Dimension::getTickSize() const {
    return m_dimStyleTransient->arrowhead()->tickSize();
    // return getGraphicVariable("$DIMTSZ", 0., 40);
}

/**
 * @return extension line overlength in drawing units. definition line definition (DIMEXE)
 */
double RS_Dimension::getExtensionLineExtension() const {
    return m_dimStyleTransient->extensionLine()->distanceBeyondDimLine();
    // return getGraphicVariable("$DIMEXE", 1.25, 40);
}

/**
 * @return extension line offset from entities in drawing units. // distance from entities (DIMEXO)
 */
double RS_Dimension::getExtensionLineOffset() const {
    return m_dimStyleTransient->extensionLine()->distanceFromOriginPoint();

    // return getGraphicVariable("$DIMEXO", 0.625, 40);
}

/**
 * @return extension line gap to text in drawing units. // text distance to line (DIMGAP)
 */
double RS_Dimension::getDimensionLineGap() const {
    return m_dimStyleTransient->dimensionLine()->lineGap();
    // return getGraphicVariable("$DIMGAP", 0.625, 40);
}

double RS_Dimension::getVerticalDistanceToDimLine() const {
    const auto text = m_dimStyleTransient->text();
    if (text->verticalPositioning() != LC_DimStyle::Text::CENTER_BETWEEN_EXT_LINES) {
        return text->verticalDistanceToDimLine();
    }
    return m_dimStyleTransient->dimensionLine()->lineGap();
    // return getGraphicVariable("$DIMGAP", 0.625, 40);
}

/**
 * @return Dimension labels text height. // text height (DIMTXT)
 */
double RS_Dimension::getTextHeight() const {
    return m_dimStyleTransient->text()->height();
    // return getGraphicVariable("$DIMTXT", 2.5, 40);
}

/**
 * @return Dimension labels alignment text true= horizontal, false= aligned. - $DIMTIH
 */
bool RS_Dimension::getInsideHorizontalText() const {
    const auto orientationPolicy = m_dimStyleTransient->text()->orientationInside();
    return orientationPolicy == LC_DimStyle::Text::TextOrientationPolicy::DRAW_HORIZONTALLY;

    // int v = getGraphicVariableInt("$DIMTIH", 1);
    // if (v > 0) {
    //     addGraphicVariable("$DIMTIH", 1, 70);
    //     getGraphicVariableInt("$DIMTIH", 1);
    //     return true;
    // }
    // return false;
}

/**
 * @return Dimension fixed length for extension lines true= fixed, false= not fixed - $DIMFXLON
 */
bool RS_Dimension::getFixedLengthOn() const {
    return m_dimStyleTransient->extensionLine()->hasFixedLength();
    // int v = getGraphicVariableInt("$DIMFXLON", 0);
    // if (v == 1) {
    // addGraphicVariable("$DIMFXLON", 1, 70);
    // getGraphicVariableInt("$DIMFXLON", 0);
    // return true;
    // }
    // return false;
}

/**
 * @return Dimension fixed length for extension lines.
 */
double RS_Dimension::getFixedLength() const {
    return m_dimStyleTransient->extensionLine()->fixedLength();
    // return getGraphicVariable("$DIMFXL", 1.0, 40);
}

/**
 * @return extension line Width.
 */
RS2::LineWidth RS_Dimension::getExtensionLineWidth() const {
    return m_dimStyleTransient->extensionLine()->lineWidth();
    // return RS2::intToLineWidth(getGraphicVariableInt("$DIMLWE", -2)); //default -2 (RS2::WidthByBlock)
}

/**
 * @return dimension line Width.
 */
RS2::LineWidth RS_Dimension::getDimensionLineWidth() const {
    return m_dimStyleTransient->dimensionLine()->lineWidth();
    // return RS2::intToLineWidth(getGraphicVariableInt("$DIMLWD", -2)); //default -2 (RS2::WidthByBlock)
}

RS2::LineType RS_Dimension::getExtensionLineTypeFirst() const {
    const RS2::LineType result = m_dimStyleTransient->extensionLine()->lineTypeFirst();
    return result;
}

RS2::LineType RS_Dimension::getExtensionLineTypeSecond() const {
    const RS2::LineType result = m_dimStyleTransient->extensionLine()->lineTypeSecond();
    return result;
}

RS2::LineType RS_Dimension::getDimensionLineType() const {
    const RS2::LineType result = m_dimStyleTransient->dimensionLine()->lineType();
    return result;
}

/**
 * @return dimension line Color.
 */
RS_Color RS_Dimension::getDimensionLineColor() const {
    // fixme - sand - temporary debug code
    return m_dimStyleTransient->dimensionLine()->color();

    // return LC_ColorNumbers::numberToColor(getGraphicVariableInt("$DIMCLRD", 0));
}

/**
 * @return extension line Color.
 */
RS_Color RS_Dimension::getExtensionLineColor() const {
    // fixme - sand - temporary debug code
    return m_dimStyleTransient->extensionLine()->color();
    // return LC_ColorNumbers::numberToColor(getGraphicVariableInt("$DIMCLRE", 0));
}

/**
 * @return dimension text Color.
 */
RS_Color RS_Dimension::getTextColor() const {
    return m_dimStyleTransient->text()->color();
    // return LC_ColorNumbers::numberToColor(getGraphicVariableInt("$DIMCLRT", 0));
}

/**
 * @return text style for dimensions.
 */
QString RS_Dimension::getTextStyle() const {
    return m_dimStyleTransient->text()->style();
    // return getGraphicVariableString("$DIMTXSTY", "standard");
}

RS2::LinearFormat RS_Dimension::getDimLinearFormat() const {
    return m_dimStyleTransient->linearFormat()->format();
    // return getGraphicVariableInt("$DIMLUNIT", 2);
}

int RS_Dimension::getDimDecimalPlaces() const {
    return m_dimStyleTransient->linearFormat()->decimalPlaces();
    // return getGraphicVariableInt("$DIMDEC", 4);
}

int RS_Dimension::getDimTrailingZerosSuppressionMode() const {
    return m_dimStyleTransient->zerosSuppression()->linearRaw();
    // return getGraphicVariableInt("$DIMZIN", 1);
}

int RS_Dimension::getDimDecimalFormatSeparatorChar() const {
    return m_dimStyleTransient->linearFormat()->decimalFormatSeparatorChar();
    // return getGraphicVariableInt(QStringLiteral("$DIMDSEP"), 0);
}

/**
 * @return the given graphic variable or the default value given in mm
 * converted to the graphic unit.
 * If the variable is not found it is added with the given default
 * value converted to the local unit.
 */
double RS_Dimension::getGraphicVariable(const QString& key, const double defMM, const int code) const {
    double v = getGraphicVariableDouble(key, RS_MINDOUBLE);
    if (v <= RS_MINDOUBLE) {
        addGraphicVariable(key, RS_Units::convert(defMM, RS2::Millimeter, getGraphicUnit()), code);
        v = getGraphicVariableDouble(key, 1.0);
    }
    return v;
}

/**
 * Removes zeros from angle string.
 *
 * @param angle The string representing angle.
 * @param zeros Zeros suppression (0 none, 1 suppress leading, 2 suppress trailing, 3 both)
 * Decimal separator are '.'
 *
 * @ret String with the formatted angle.
 */
QString RS_Dimension::stripZerosAngle(QString angle, const int zeros) {
    if (zeros == 0) {
        //do nothing
        return angle;
    }
    if (((zeros & 2) != 0) && (angle.contains(QString('.')) || angle.contains(QString(',')))) {
        qsizetype end = angle.size() - 1;
        const QChar format = angle[end--]; //stores & skip format char
        while (end > 0 && angle[end] == QChar('0')) {
            // locate first 0 from end
            end--;
        }
        if (angle[end] == QChar('.')) {
            end--;
        }
        angle.truncate(end + 1);
        angle.append(format);
    }
    if ((zeros & 1) != 0) {
        if (angle[0] == QChar('0') && angle[1] == QChar('.')) {
            angle = angle.remove(0, 1);
        }
    }
    return angle;
}

/**
 * Removes zeros from linear string.
 *
 * @param linear The string representing linear measure.
 * @param zeros Zeros suppression (see dimzin)
 *
 * @ret String with the formatted linear measure.
 */
QString RS_Dimension::stripZerosLinear(QString linear, const int zeros) {
    // fixme - sand - rework this method
    //do nothing
    if (zeros == 1) {
        return linear;
    }

    // return at least 1 character in string
    if (linear.size() <= 1) {
        return linear;
    }

    // if removing of trailing zeroes is needed
    if (((zeros & 8) != 0) && (linear.contains(QString('.')) || linear.contains(QString(',')))) {
        // search index
        qsizetype i = linear.size() - 1;
        // locate first 0 in row from right
        while (i > 0 && linear[i] == QChar('0')) {
            i--;
        }
        // strip decimal point
        if ((linear[i] == QChar('.') || linear[i] == QChar(',')) && i > 0) {
            i--;
        }
        // strip zeros. Leave at least one character at the beginning
        linear = linear.remove(i + 1, linear.size() - i);
    }
    // if removing of initial zeroes is needed
    if ((zeros & 4) != 0) {
        qsizetype i = 0;
        // locate last 0 in row from left
        while (i < linear.size() - 1 && linear[i] == QChar('0')) {
            i++;
        }
        linear = linear.remove(0, i);
    }
    return linear;
}

void RS_Dimension::move(const RS_Vector& offset) {
    m_dimGenericData.definitionPoint.move(offset);
    m_dimGenericData.middleOfText.move(offset);
}

void RS_Dimension::rotate(const RS_Vector& center, const double angle) {
    const RS_Vector angleVector(angle);
    m_dimGenericData.definitionPoint.rotate(center, angleVector);
    m_dimGenericData.middleOfText.rotate(center, angleVector);
    m_dimGenericData.angle = RS_Math::correctAngle(m_dimGenericData.angle + angle);
}

void RS_Dimension::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    m_dimGenericData.definitionPoint.rotate(center, angleVector);
    m_dimGenericData.middleOfText.rotate(center, angleVector);
    m_dimGenericData.angle = RS_Math::correctAngle(m_dimGenericData.angle + angleVector.angle());
}

void RS_Dimension::scale(const RS_Vector& center, const RS_Vector& factor) {
    m_dimGenericData.definitionPoint.scale(center, factor);
    m_dimGenericData.middleOfText.scale(center, factor);
}

void RS_Dimension::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    m_dimGenericData.definitionPoint.mirror(axisPoint1, axisPoint2);
    m_dimGenericData.middleOfText.mirror(axisPoint1, axisPoint2);
}

void RS_Dimension::update() {
    clear();
    if (isDeleted()) {
        return;
    }
    resolveEffectiveDimStyleAndUpdateDim();
    calculateBorders();
}

LC_DimStyle* RS_Dimension::getGlobalDimStyle() const {
    const auto dimStyleName = getStyle();
    const auto graphic = getGraphic();
    if (graphic != nullptr) {
        const auto globalDimStyle = graphic->getResolvedDimStyle(dimStyleName, rtti());
        return globalDimStyle;
    }
    return nullptr;
}

LC_DimStyle* RS_Dimension::getEffectiveDimStyle() const {
    // During import, dimensions may be parented under a temporary container
    // (e.g. RS_FilterDXFRW::m_dummyContainer) with no path to an RS_Graphic.
    // Never call into RS_Graphic with a null this — that is a hard SIGSEGV.
    RS_Graphic* graphic = getGraphic();
    if (graphic == nullptr) {
        return nullptr;
    }
    return graphic->getEffectiveDimStyle(getStyle(), rtti(), getDimStyleOverride());
}

// note:: copy should be deleted!
LC_DimStyle* RS_Dimension::getEffectiveCachedDimStyle() {
    if (m_dimStyleTransient == nullptr) {
        RS_Graphic* graphic = getGraphic();
        if (graphic == nullptr) {
            return nullptr;
        }
        m_dimStyleTransient = graphic->getEffectiveDimStyleForEdit(
            getStyle(), rtti(), getDimStyleOverride());
        // fixme - delete copy!
    }
    return m_dimStyleTransient;
}

// fixme - review how copies of dimstyle are created and removed
LC_DimStyle* RS_Dimension::getEffectiveDimStyleOverride() {
    RS_Graphic* graphic = getGraphic();
    if (graphic == nullptr) {
        return getDimStyleOverride();
    }
    const auto dimStyleName = getStyle();
    auto styleOverride = getDimStyleOverride();
    const bool hasStyleOverride = styleOverride != nullptr;
    const auto style = graphic->getEffectiveDimStyle(dimStyleName, rtti(), styleOverride);
    setDimStyleOverride(style);
    if (hasStyleOverride) {
        delete style; // delete a copy of style that was created for override, as another copy is created and set in setDimStyleOverride
    }
    styleOverride = getDimStyleOverride(); // can't reuse previous value as not it's merged with global style, should get it again
    return styleOverride;
}

void RS_Dimension::clearCachedDimStyle() {
    delete m_dimStyleTransient;
    m_dimStyleTransient = nullptr;
}

void RS_Dimension::resolveEffectiveDimStyleAndUpdateDim() {
    m_dimStyleTransient = getEffectiveDimStyle();
    if (m_dimStyleTransient != nullptr) {
        // it might be null during reading of file of example
        doUpdateDim();
        if (getDimStyleOverride() != nullptr) {
            delete m_dimStyleTransient; // delete a copy of style that was created for override
        }
    }
    // fixme - sand - review possiblity of more effective caching of resolved dim styles!
    // todo - potentially, m_dimStyleTransient may be cached for a longer period of time - until style override will be edited or if
    // editing of styles will be occured. However, it will be necessary to clear it properly on such editing events!
    m_dimStyleTransient = nullptr;
}

void RS_Dimension::updateDim(const bool autoText) {
    m_dimGenericData.autoText = autoText;
    clear();
    if (isDeleted()) {
        return;
    }
    resolveEffectiveDimStyleAndUpdateDim();
    calculateBorders();
}

void RS_Dimension::addDimComponentEntity(RS_Entity* en, const RS_Pen& pen) {
    if (en != nullptr) {
        en->setPen(pen);
        en->setLayer(nullptr);
        addEntity(en);
    }
}

RS_Line* RS_Dimension::addDimExtensionLine(const RS_Vector& start, const RS_Vector& end, const bool first) {
    return addDimComponentLine(start, end, getPenExtensionLine(first));
}

RS_Line* RS_Dimension::addDimDimensionLine(const RS_Vector& start, const RS_Vector& end) {
    return addDimComponentLine(start, end, getPenDimensionLine());
}

RS_Arc* RS_Dimension::addDimArc(const RS_ArcData& arcData) {
    const auto arc = new RS_Arc(this, arcData);
    const RS_Pen pen = getPenDimensionLine();
    addDimComponentEntity(arc, pen);
    return arc;
}

RS_Line* RS_Dimension::addDimComponentLine(RS_Vector start, RS_Vector end, const RS_Pen& pen) {
    const auto line = new RS_Line(this, {start, end});
    line->setPen(pen);
    line->setLayer(nullptr);
    addEntity(line);
    return line;
}

QString RS_Dimension::createLinearMeasuredLabel(const double dist) const {
    const RS_Graphic* graphic = getGraphic();
    QString ret;
    if (graphic != nullptr) {
        // int dimlunit = getDimLinearFormat();
        const int dimdec = getDimDecimalPlaces();
        // RS2::LinearFormat format = graphic->convertLinearFormatDXF2LC(dimlunit); // fixme - sand - move to generic utils!
        const RS2::LinearFormat format = getDimLinearFormat(); // fixme - sand - move to generic utils!

        const int dimzin = getDimTrailingZerosSuppressionMode();
        ret = RS_Units::formatLinear(dist, getGraphicUnit(), format, dimdec, false, dimzin);
        if (format == RS2::Decimal) {
            ret = stripZerosLinear(ret, dimzin);
        }
        //verify if units are decimal and comma separator
        if (format == RS2::Decimal || format == RS2::ArchitecturalMetric) {
            if (getDimDecimalFormatSeparatorChar() == 44) {
                ret.replace(QChar('.'), QChar(','));
            }
        }
    }
    else {
        ret = QString("%1").arg(dist);
    }
    return ret;
}

double RS_Dimension::prepareLabelLinearDistance(const double distance) const {
    double dist = distance * getGeneralFactor();
    if (!LC_GET_ONE_BOOL("Appearance", "UnitlessGrid", true)) {
        dist = RS_Units::convert(dist);
    }
    return dist;
}
