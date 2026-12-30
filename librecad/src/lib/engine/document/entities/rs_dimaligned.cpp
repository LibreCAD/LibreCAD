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

#include "rs_dimaligned.h"

#include <iostream>
#include <algorithm>
#include <cfenv>
#include <cfloat>
#include <limits>
#include <memory>
#include <stdexcept>
#include <typeinfo>
#include <unordered_set>

#include "rs_dimlinear.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_point.h"
#include "rs_mtext.h"
#include "lc_dimarrowblockpoly.h"
#include "lc_arrow_box.h"
#include "lc_arrow_circle.h"
#include "lc_arrow_datum.h"
#include "lc_arrow_dot.h"
#include "lc_arrow_headclosed.h"
#include "lc_arrow_headclosed2.h"
#include "lc_arrow_headclosed_blank.h"
#include "lc_arrow_headopen.h"
#include "lc_arrow_integral.h"
#include "lc_arrow_none.h"
#include "lc_arrow_tick.h"
#include "rs_constructionline.h"
#include "rs_debug.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_settings.h"
#include "rs_units.h"

/**
 * Constructor with initialization.
 *
 * @para extensionPoint1 Definition point. Startpoint of the
 *         first extension line.
 * @para extensionPoint2 Definition point. Startpoint of the
 *         second extension line.
 */
RS_DimAlignedData::RS_DimAlignedData(const RS_Vector& extensionPoint1, const RS_Vector& extensionPoint2) : extensionPoint1(extensionPoint1),
    extensionPoint2(extensionPoint2) {
}

RS_DimAlignedData::RS_DimAlignedData(const RS_DimAlignedData& other) : extensionPoint1{other.extensionPoint1},
                                                                       extensionPoint2{other.extensionPoint2} {
}

std::ostream& operator <<(std::ostream& os, const RS_DimAlignedData& dd) {
    os << "(" << dd.extensionPoint1 << "/" << dd.extensionPoint1 << ")";
    return os;
}

/**
 * Constructor.
 *
 * @para parent Parent Entity Container.
 * @para d Common dimension geometrical data.
 * @para ed Extended geometrical data for aligned dimension.
 */
RS_DimAligned::RS_DimAligned(RS_EntityContainer* parent, const RS_DimensionData& d, const RS_DimAlignedData& ed)
    : RS_Dimension(parent, d), m_dimAlignedData(ed) {
}

RS_DimAligned::RS_DimAligned(const RS_DimAligned& other)
    : RS_Dimension(other), m_dimAlignedData(other.m_dimAlignedData) {
}

RS_Entity* RS_DimAligned::clone() const {
    const auto d = new RS_DimAligned(*this);
    return d;
}

RS_DimAligned::RS_DimAligned(const RS_DimAligned& other, bool copyChildren)
    : RS_Dimension(other, copyChildren), m_dimAlignedData(other.m_dimAlignedData) {}

std::unique_ptr<RS_DimAligned> RS_DimAligned::cloneRetainedTranslated(const RS_Vector& offset) const {
    RetainedDimensionBudget budget;
    return cloneRetainedTranslated(offset, budget);
}

std::unique_ptr<RS_DimAligned> RS_DimAligned::cloneRetainedTranslated(
        const RS_Vector& offset, RetainedDimensionBudget& budget) const {
    auto result = cloneRetainedTranslatedCommon(*this, offset, budget);
    return std::unique_ptr<RS_DimAligned>(static_cast<RS_DimAligned*>(result.release()));
}

std::unique_ptr<RS_Dimension> RS_DimAligned::cloneRetainedTranslatedCommon(
        const RS_Dimension& source, const RS_Vector& offset, RetainedDimensionBudget& budget) {
#if defined(__FAST_MATH__) || defined(_M_FP_FAST) || \
    (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0) || \
    !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
    return {};
#endif
#if defined(FE_TONEAREST)
    if (!std::numeric_limits<double>::is_iec559 || std::numeric_limits<double>::radix != 2 ||
        std::numeric_limits<double>::digits != 53 || std::fegetround() != FE_TONEAREST) return {};
#else
    return {};
#endif
    if ((typeid(source) != typeid(RS_DimAligned) && typeid(source) != typeid(RS_DimLinear)) || !source.isOwner() || !offset.valid || offset.z != 0. ||
        !std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z) || source.size() > 65536) return {};
    try {
        auto remaining = budget;
        if (remaining.dimensions == 0) return {};
        const std::size_t nodeLimit = std::min(std::size_t{65536}, remaining.nodes);
        const std::size_t vertexLimit = std::min(std::size_t{65536}, remaining.arrowVertices);
        const std::size_t styleLimit = std::min(std::size_t{1048576}, remaining.styleUnits);
        if (source.size() > nodeLimit) return {};
        // Detaching must not resurrect an entity whose source ancestor is in
        // the undo list. Bound the walk and reject parent cycles explicitly.
        std::unordered_set<const RS_Entity*> ancestors;
        for (const RS_Entity* ancestor=&source; ancestor; ancestor=ancestor->getParent()) {
            if (ancestors.size()>=256 || !ancestors.insert(ancestor).second ||
                ancestor->getFlag(RS2::FlagDeleted)) return {};
        }
        const auto admit = [](const RS_Entity& e) {
            return !e.getFlag(RS2::FlagDeleted) && !e.getLayer(false) && e.getDrwExtData().empty() &&
                e.reactorHandles().empty() && !e.materialHandle() && !e.plotStyleHandle() && !e.shadowHandle() &&
                !e.fullVisualStyleHandle() && !e.faceVisualStyleHandle() && !e.edgeVisualStyleHandle() &&
                !e.xDictHandle() && !e.sourceHandle() && !e.ownerLineage() && e.userDefVarCount() == 0;
        };
        if (!admit(source) || !std::isfinite(source.m_dimGenericData.angle) ||
            !std::isfinite(source.m_dimGenericData.horizontalAxisDirection) ||
            !std::isfinite(source.m_dimGenericData.lineSpacingFactor) || !std::isfinite(source.m_dimMeasurement)) return {};
        // LC_DimStyle::copyTo copies these eleven QString fields; its cached
        // TextPattern objects are not copied, and it has no dynamic vectors.
        // Charge all copied code units before the override's deep copy.
        std::size_t remainingStyleUnits=styleLimit;
        const auto chargeString=[&](const QString& value) {
            const auto count=static_cast<std::size_t>(value.size());
            if (count>remainingStyleUnits) return false;
            remainingStyleUnits-=count; return true;
        };
        if (!chargeString(source.m_dimGenericData.text)||!chargeString(source.m_dimGenericData.style)) return {};
        if (const auto* style=source.getDimStyleOverride()) {
            if (!style->trySnapshotRawResourceNames(remainingStyleUnits)) return {};
        }
        const auto lo = source.getMin(), hi = source.getMax();
        if (!lo.valid || !hi.valid || !std::isfinite(lo.x) || !std::isfinite(lo.y) ||
            !std::isfinite(hi.x) || !std::isfinite(hi.y) || lo.x > hi.x || lo.y > hi.y) return {};
        double scale = std::max(hi.x-lo.x, hi.y-lo.y);
        if (!std::isfinite(scale)) return {};
        const auto isArrow = [](const RS_Entity& e) {
            const auto& t=typeid(e);
            return t==typeid(LC_ArrowBox) || t==typeid(LC_ArrowCircle) || t==typeid(LC_ArrowDatum) ||
                t==typeid(LC_ArrowDot) || t==typeid(LC_ArrowHeadClosed) || t==typeid(LC_ArrowHeadClosed2) ||
                t==typeid(LC_ArrowHeadClosedBlank) || t==typeid(LC_ArrowHeadOpen) ||
                t==typeid(LC_ArrowIntegral) || t==typeid(LC_ArrowNone) || t==typeid(LC_ArrowTick);
        };
        std::size_t remainingVertices=vertexLimit;
        std::size_t remainingNodes=nodeLimit-source.size();
        const auto scanTextFeatures = [&](const RS_MText& text) {
            struct Item { const RS_Entity* entity; unsigned depth; };
            std::vector<Item> pending;
            std::unordered_set<const RS_Entity*> seen;
            if (!text.isOwner() || text.size()>remainingNodes) return false;
            seen.insert(&text);
            for (const auto* child:text) pending.push_back({child,1});
            while (!pending.empty()) {
                const auto item=pending.back(); pending.pop_back();
                if (!item.entity || item.depth>256 || !remainingNodes || !seen.insert(item.entity).second) return false;
                --remainingNodes;
                const auto& t=typeid(*item.entity);
                if (t==typeid(RS_Line)) {
                    const auto& line=static_cast<const RS_Line&>(*item.entity);
                    const auto a=line.getStartpoint(), b=line.getEndpoint();
                    const double dx=std::abs(b.x-a.x), dy=std::abs(b.y-a.y);
                    if (!a.valid||!b.valid||!std::isfinite(dx)||!std::isfinite(dy)) return false;
                    scale=std::min(scale,std::max(dx,dy));
                } else if (t==typeid(RS_Arc)) {
                    const double radius=static_cast<const RS_Arc&>(*item.entity).getRadius();
                    if (!std::isfinite(radius)||radius<0.) return false;
                    scale=std::min(scale,radius);
                } else if (t==typeid(RS_Circle)) {
                    const double radius=static_cast<const RS_Circle&>(*item.entity).getRadius();
                    if (!std::isfinite(radius)||radius<0.) return false;
                    scale=std::min(scale,radius);
                } else if (t==typeid(RS_Point)) scale=0.;
                if (const auto* c=dynamic_cast<const RS_EntityContainer*>(item.entity)) {
                    if (!c->isOwner() || pending.size()>remainingNodes || c->size()>remainingNodes-pending.size()) return false;
                    for (const auto* child:*c) pending.push_back({child,item.depth+1});
                }
            }
            return true;
        };
        std::unordered_set<const RS_Entity*> directChildren;
        for (const auto* child : source) {
            if (!child || !directChildren.insert(child).second ||
                child->getParent() != &source || !admit(*child)) return {};
            const auto& type = typeid(*child);
            if (type == typeid(RS_Line)) {
                const auto& line = static_cast<const RS_Line&>(*child);
                const auto a=line.getStartpoint(), b=line.getEndpoint();
                const double dx=std::abs(b.x-a.x), dy=std::abs(b.y-a.y);
                if (!a.valid || !b.valid || !std::isfinite(dx) || !std::isfinite(dy)) return {};
                scale=std::min(scale,std::max(dx,dy));
            } else if (type == typeid(RS_Arc)) {
                const double radius=static_cast<const RS_Arc&>(*child).getRadius();
                if (!std::isfinite(radius) || radius<0.) return {};
                scale=std::min(scale,radius);
            } else if (type == typeid(RS_Circle)) {
                const double radius=static_cast<const RS_Circle&>(*child).getRadius();
                if (!std::isfinite(radius) || radius<0.) return {};
                scale=std::min(scale,radius);
            } else if (type == typeid(RS_Point)) scale=0.;
            else if (isArrow(*child)) {
                const auto* arrow=dynamic_cast<const LC_DimArrowPoly*>(child);
                if (!arrow || !std::isfinite(arrow->getArrowSize()) || arrow->getArrowSize()<0. ||
                    !std::isfinite(arrow->getAngle()) || arrow->m_vertices.size()>16 ||
                    arrow->m_vertices.size()>remainingVertices) return {};
                remainingVertices-=arrow->m_vertices.size();
                scale=std::min(scale,arrow->getArrowSize());
                // Built-ins have at most seven vertices. Bound every distinct
                // retained arrow anchor separation so highly nonuniform prior
                // transforms cannot hide tiny edges behind nominal size.
                std::vector<RS_Vector> anchors=arrow->m_vertices;
                anchors.push_back(arrow->m_position); anchors.push_back(arrow->m_dimLinePoint);
                for (const auto& a:anchors)
                    if (!a.valid||!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)) return {};
                for (std::size_t i=0;i<anchors.size();++i) for (std::size_t j=i+1;j<anchors.size();++j) {
                    const auto& a=anchors[i]; const auto& b=anchors[j];
                    if (a.x==b.x&&a.y==b.y&&a.z==b.z) continue;
                    const double dx=std::abs(a.x-b.x),dy=std::abs(a.y-b.y);
                    if (!std::isfinite(dx)||!std::isfinite(dy)) return {};
                    scale=std::min(scale,std::max(dx,dy));
                }
                if (type==typeid(LC_ArrowCircle)) scale=std::min(scale,arrow->getArrowSize()*.25);
                if (type==typeid(LC_ArrowDot)) scale=std::min(scale,arrow->getArrowSize()*.1);
            } else if (type == typeid(RS_MText)) {
                if (!scanTextFeatures(static_cast<const RS_MText&>(*child))) return {};
            } else return {};
        }
        // Definition points can intentionally be stale relative to the cache.
        // Include their separations so a wide display cannot hide distortion
        // of a tiny measured span.
        const auto definition=source.getDefinitionPoint(), text=source.getMiddleOfText();
        const auto* aligned = dynamic_cast<const RS_DimAligned*>(&source);
        const auto* linear = dynamic_cast<const RS_DimLinear*>(&source);
        if (linear && (!std::isfinite(linear->getAngle()) || !std::isfinite(linear->getOblique()))) return {};
        const auto first=aligned ? aligned->getExtensionPoint1() : linear->getExtensionPoint1();
        const auto second=aligned ? aligned->getExtensionPoint2() : linear->getExtensionPoint2();
        const RS_Vector points[]{definition,text,first,second};
        for (const auto& p:points)
            if (!p.valid||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return {};
        for (std::size_t i=0;i<4;++i) for (std::size_t j=i+1;j<4;++j) {
            const auto& a=points[i]; const auto& b=points[j];
            if (a.x==b.x&&a.y==b.y&&a.z==b.z) continue;
            const double dx=std::abs(a.x-b.x),dy=std::abs(a.y-b.y);
            if (!std::isfinite(dx)||!std::isfinite(dy)) return {};
            scale=std::min(scale,std::max(dx,dy));
        }
        const double bound=256.*std::numeric_limits<double>::epsilon()*scale;
        const auto added=[&](double x,double d) {
            const double sum=x+d, b=sum-x;
            if (!std::isfinite(sum)||!std::isfinite(b)) return false;
            const double err=(x-(sum-b))+(d-b);
            return std::isfinite(err)&&std::abs(err)<=bound;
        };
        const auto point=[&](const RS_Vector& v) {
            return v.valid&&std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&added(v.x,offset.x)&&added(v.y,offset.y);
        };
        const auto bounds=[&](const RS_Entity& e) {
            const auto a=e.getMin(),b=e.getMax();
            if (!a.valid && !b.valid) return true;
            return point(a)&&point(b)&&a.x<=b.x&&a.y<=b.y&&
                (a.x==b.x||a.x+offset.x!=b.x+offset.x)&&
                (a.y==b.y||a.y+offset.y!=b.y+offset.y);
        };
        if (!point(definition)||!point(text)||!point(first)||!point(second)||!bounds(source)) return {};
        for (std::size_t i=0;i<4;++i) for (std::size_t j=i+1;j<4;++j) {
            const auto& a=points[i]; const auto& b=points[j];
            if ((a.x!=b.x||a.y!=b.y||a.z!=b.z) &&
                a.x+offset.x==b.x+offset.x && a.y+offset.y==b.y+offset.y && a.z==b.z) return {};
        }
        const bool identity=offset.x==0. && offset.y==0.;
        std::unique_ptr<RS_Dimension> result;
        if (aligned) result.reset(new RS_DimAligned(*aligned,false));
        else result.reset(new RS_DimLinear(*linear,false));
        // Ordinary LC_DimStyle copies currently use their default merge
        // modes. Retained staging also preserves each source mode, without
        // changing normal dimension/style copy semantics elsewhere.
        if (const auto* before=source.getDimStyleOverride()) {
            auto* after=result->getDimStyleOverride();
            if (!after) return {};
            const auto copyMode=[](const LC_DimStyle::ModificationAware* from,
                                   LC_DimStyle::ModificationAware* to) {
                to->setModifyCheckMode(from->getModifyCheckMode());
            };
            copyMode(before->angularFormat(),after->angularFormat());
            copyMode(before->arrowhead(),after->arrowhead());
            copyMode(before->arc(),after->arc());
            copyMode(before->dimensionLine(),after->dimensionLine());
            copyMode(before->extensionLine(),after->extensionLine());
            copyMode(before->leader(),after->leader());
            copyMode(before->latteralTolerance(),after->latteralTolerance());
            copyMode(before->mleader(),after->mleader());
            copyMode(before->radial(),after->radial());
            copyMode(before->roundOff(),after->roundOff());
            copyMode(before->scaling(),after->scaling());
            copyMode(before->text(),after->text());
            copyMode(before->linearFormat(),after->linearFormat());
            copyMode(before->fractions(),after->fractions());
            copyMode(before->zerosSuppression(),after->zerosSuppression());
        }
        result->setParent(nullptr);
        if (!identity) {
            result->setDefinitionPoint(definition+offset); result->setMiddleOfText(text+offset);
            if (aligned) {
                auto& typed = static_cast<RS_DimAligned&>(*result);
                typed.setExtensionPoint1(first+offset); typed.setExtensionPoint2(second+offset);
            } else {
                auto& typed = static_cast<RS_DimLinear&>(*result);
                typed.setExtensionPoint1(first+offset); typed.setExtensionPoint2(second+offset);
            }
        }
        const bool autoBorders=result->getAutoUpdateBorders();
        result->setAutoUpdateBorders(false);
        RS_MText::RetainedGlyphBudget glyphBudget{remaining.glyphNodes, remaining.glyphTextUnits,
            remaining.glyphPreviewBytes, remaining.glyphLookupWork};
        for (const auto* child : source) {
            if (!bounds(*child)) return {};
            const auto& type=typeid(*child);
            std::unique_ptr<RS_Entity> clone;
            if (type==typeid(RS_MText)) {
                clone=static_cast<const RS_MText*>(child)->cloneWithOwnedGlyphSourcesTranslated(offset,bound,glyphBudget);
            } else {
                clone.reset(child->clone());
                if (!clone) return {};
                const auto& clonedEntity = *clone;
                if (typeid(clonedEntity) != type) return {};
                if (type==typeid(RS_Line)) {
                    if (!clone->getMin().valid || !clone->getMax().valid) return {};
                    auto& line=static_cast<RS_Line&>(*clone);
                    if (!point(line.getStartpoint())||!point(line.getEndpoint())||!std::isfinite(line.getLength())||line.getLength()<0.) return {};
                    if (!identity) line.move(offset);
                } else if (type==typeid(RS_Arc)) {
                    if (!clone->getMin().valid || !clone->getMax().valid) return {};
                    auto& arc=static_cast<RS_Arc&>(*clone);
                    if (!point(arc.m_data.center)||!point(arc.m_startPoint)||!point(arc.m_endPoint)||
                        !point(arc.m_middlePoint)||!std::isfinite(arc.m_data.radius)||arc.m_data.radius<0.||
                    !std::isfinite(arc.m_data.angle1)||!std::isfinite(arc.m_data.angle2)||
                    !std::isfinite(arc.m_data.startAngleDegrees)||!std::isfinite(arc.m_data.otherAngleDegrees)||
                    !std::isfinite(arc.m_data.angularLength)||!std::isfinite(arc.getLength())) return {};
                    if (!identity) {
                        arc.m_data.center+=offset; arc.m_startPoint+=offset; arc.m_endPoint+=offset;
                        arc.m_middlePoint+=offset; arc.moveBorders(offset);
                    }
                } else if (type==typeid(RS_Circle)) {
                    if (!clone->getMin().valid || !clone->getMax().valid) return {};
                    auto& circle=static_cast<RS_Circle&>(*clone);
                    if (!point(circle.getCenter()) || !std::isfinite(circle.getRadius())) return {};
                    if (!identity) circle.move(offset);
                } else if (type==typeid(RS_Point)) {
                    auto& pt=static_cast<RS_Point&>(*clone);
                    const auto pos=pt.getPos(), lo=pt.getMin(), hi=pt.getMax();
                    if (!point(pos) || !lo.valid || !hi.valid || lo.x!=pos.x || lo.y!=pos.y || lo.z!=pos.z ||
                        hi.x!=pos.x || hi.y!=pos.y || hi.z!=pos.z) return {};
                    if (!identity) pt.move(offset);
                } else if (isArrow(*clone)) {
                    auto& arrow=static_cast<LC_DimArrowPoly&>(*clone);
                    if (!point(arrow.m_position)||!point(arrow.m_dimLinePoint)) return {};
                    struct ArrowPoint { RS_Vector before, after; };
                    std::vector<ArrowPoint> points;
                    points.reserve(arrow.m_vertices.size()+2);
                    points.push_back({arrow.m_position,arrow.m_position+offset});
                    points.push_back({arrow.m_dimLinePoint,arrow.m_dimLinePoint+offset});
                    for (const auto& vertex:arrow.m_vertices) {
                        if (!point(vertex)) return {};
                        points.push_back({vertex,vertex+offset});
                    }
                    const auto less=[](const ArrowPoint& a,const ArrowPoint& b) {
                        if (a.after.x!=b.after.x) return a.after.x<b.after.x;
                        if (a.after.y!=b.after.y) return a.after.y<b.after.y;
                        return a.after.z<b.after.z;
                    };
                    std::sort(points.begin(),points.end(),less);
                    for (std::size_t i=1;i<points.size();++i) {
                        const auto& a=points[i-1]; const auto& b=points[i];
                        if (a.after.x==b.after.x&&a.after.y==b.after.y&&a.after.z==b.after.z&&
                            (a.before.x!=b.before.x||a.before.y!=b.before.y||a.before.z!=b.before.z)) return {};
                    }
                    if (!identity) {
                        arrow.m_position+=offset; arrow.m_dimLinePoint+=offset;
                        for (auto& vertex:arrow.m_vertices) vertex+=offset;
                        if (arrow.getMin().valid && arrow.getMax().valid) arrow.moveBorders(offset);
                    }
                } else return {};
            }
            if (!clone) return {};
            clone->setParent(result.get()); result->addEntity(clone.get()); clone.release();
        }
        result->setAutoUpdateBorders(autoBorders);
        if (!identity) result->moveBorders(offset);
        --remaining.dimensions;
        remaining.nodes -= nodeLimit - remainingNodes;
        remaining.arrowVertices -= vertexLimit - remainingVertices;
        remaining.styleUnits -= styleLimit - remainingStyleUnits;
        remaining.glyphNodes = glyphBudget.nodes;
        remaining.glyphTextUnits = glyphBudget.textUnits;
        remaining.glyphPreviewBytes = glyphBudget.previewBytes;
        remaining.glyphLookupWork = glyphBudget.lookupWork;
        budget = remaining;
        return result;
    } catch (const std::bad_alloc&) { return {}; }
      catch (const std::length_error&) { return {}; }
}

RS_VectorSolutions RS_DimAligned::getRefPoints() const {
    return RS_VectorSolutions({
        m_dimAlignedData.extensionPoint1,
        m_dimAlignedData.extensionPoint2,
        m_dimGenericData.definitionPoint,
        m_dimGenericData.middleOfText
    });
}

/**
 * @return Automatically created label for the default
 * measurement of this dimension.
 */
std::optional<double> RS_DimAligned::getMeasuredValue() const {
    if (!validMeasurementPoint(m_dimAlignedData.extensionPoint1) || !validMeasurementPoint(m_dimAlignedData.extensionPoint2)) return std::nullopt;
    return finiteMeasurement(m_dimAlignedData.extensionPoint1.distanceTo(m_dimAlignedData.extensionPoint2));
}

QString RS_DimAligned::getMeasuredLabel() {
    const double distance = m_dimAlignedData.extensionPoint1.distanceTo(m_dimAlignedData.extensionPoint2);
    m_dimMeasurement = distance;
    const double dist = prepareLabelLinearDistance(distance);
    QString distanceLabel = createLinearMeasuredLabel(dist);
    return distanceLabel;
}

const RS_DimAlignedData& RS_DimAligned::getEData() const {
    return m_dimAlignedData;
}

const RS_Vector& RS_DimAligned::getExtensionPoint1() const {
    return m_dimAlignedData.extensionPoint1;
}

const RS_Vector& RS_DimAligned::getExtensionPoint2() const {
    return m_dimAlignedData.extensionPoint2;
}

void RS_DimAligned::setExtensionPoint1(const RS_Vector& extensionPoint1) {
    m_dimAlignedData.extensionPoint1 = extensionPoint1;
}

void RS_DimAligned::setExtensionPoint2(const RS_Vector& extensionPoint2) {
    m_dimAlignedData.extensionPoint2 = extensionPoint2;
}

/**
 * Updates the sub entities of this dimension. Called when the
 * text or the position, alignment, .. changes.
 *
 */
void RS_DimAligned::doUpdateDim() {
    RS_DEBUG->print("RS_DimAligned::update");

    const double dimscale = getGeneralScale();
    double dimexo = getExtensionLineOffset() * dimscale;
    const double dimexe = getExtensionLineExtension() * dimscale;
    // text height (DIMTXT)
    //double dimtxt = getTextHeight();
    // text distance to line (DIMGAP)
    //double dimgap = getDimensionLineGap();

    // Angle from extension endpoints towards dimension line
    const double extAngle = m_dimAlignedData.extensionPoint2.angleTo(m_dimGenericData.definitionPoint);
    // extension lines length
    const double extLength = m_dimAlignedData.extensionPoint2.distanceTo(m_dimGenericData.definitionPoint);

    if (getFixedLengthOn()) {
        const double dimfxl = getFixedLength() * dimscale;
        if (extLength - dimexo > dimfxl) {
            dimexo = extLength - dimfxl;
        }
    }

    const RS_Vector extLineOffsetVector = RS_Vector::polar(dimexo, extAngle);
    const RS_Vector extLineExtensionVector = RS_Vector::polar(dimexe, extAngle);
    const RS_Vector extLineDirectionVector = RS_Vector::polar(1.0, extAngle);

    const auto extensionLineLengthVector = extLineDirectionVector * extLength;
    const auto dimLineStart = m_dimAlignedData.extensionPoint1 + extensionLineLengthVector;
    const auto dimLineEnd = m_dimAlignedData.extensionPoint2 + extensionLineLengthVector;

    // Extension lines
    const auto extensionLineStyle = m_dimStyleTransient->extensionLine();
    const bool showExtLine1 = extensionLineStyle->suppressFirstLine() == LC_DimStyle::ExtensionLine::DONT_SUPPRESS;
    if (showExtLine1) {
        addDimExtensionLine(m_dimAlignedData.extensionPoint1 + extLineOffsetVector, dimLineStart + extLineExtensionVector, true);
    }
    const bool showExtLine2 = extensionLineStyle->suppressSecondLine() == LC_DimStyle::ExtensionLine::DONT_SUPPRESS;
    if (showExtLine2) {
        addDimExtensionLine(m_dimAlignedData.extensionPoint2 + extLineOffsetVector, dimLineEnd + extLineExtensionVector, false);
    }

    // Dimension line:
    const auto dimLineStyle = m_dimStyleTransient->dimensionLine();

    const bool showDimLine1 = dimLineStyle->suppressFirstLine() == LC_DimStyle::DimensionLine::DONT_SUPPRESS;
    const bool showArrow1 = showExtLine1 && showDimLine1;
    const bool showDimLine2 = dimLineStyle->suppressSecondLine() == LC_DimStyle::DimensionLine::DONT_SUPPRESS;
    const bool showArrow2 = showExtLine2 && showDimLine2;

    createDimensionLine(dimLineStart, dimLineEnd, showArrow1, showArrow2, showDimLine1, showDimLine2, m_dimGenericData.autoText);
}

void RS_DimAligned::getDimPoints(RS_Vector& dimP1, RS_Vector& dimP2) const {
    const double extAngle = m_dimAlignedData.extensionPoint2.angleTo(m_dimGenericData.definitionPoint);
    const RS_Vector e1 = RS_Vector::polar(1.0, extAngle);
    const double extLength = m_dimAlignedData.extensionPoint2.distanceTo(m_dimGenericData.definitionPoint);
    dimP1 = m_dimAlignedData.extensionPoint1 + e1 * extLength;
    dimP2 = m_dimAlignedData.extensionPoint2 + e1 * extLength;
}

double RS_DimAligned::doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, const RS2::ResolveLevel level,
                                           const double solidDist) const {
    return RS_EntityContainer::doGetDistanceToPoint(coord, entity, level, solidDist);
}

void RS_DimAligned::updateDimPoint() {
    // temporary construction line
    const RS_ConstructionLine tmpLine(nullptr, RS_ConstructionLineData(m_dimAlignedData.extensionPoint1, m_dimAlignedData.extensionPoint2));

    const RS_Vector tmpP1 = tmpLine.getNearestPointOnEntity(m_dimGenericData.definitionPoint);
    m_dimGenericData.definitionPoint += m_dimAlignedData.extensionPoint2 - tmpP1;
}

bool RS_DimAligned::hasEndpointsWithinWindow(const RS_Vector& v1, const RS_Vector& v2) const {
    return m_dimAlignedData.extensionPoint1.isInWindow(v1, v2) || m_dimAlignedData.extensionPoint2.isInWindow(v1, v2);
}

void RS_DimAligned::move(const RS_Vector& offset) {
    RS_Dimension::move(offset);

    m_dimAlignedData.extensionPoint1.move(offset);
    m_dimAlignedData.extensionPoint2.move(offset);
    update();
}

void RS_DimAligned::rotate(const RS_Vector& center, const double angle) {
    rotate(center, RS_Vector(angle));
}

void RS_DimAligned::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    RS_Dimension::rotate(center, angleVector);
    m_dimAlignedData.extensionPoint1.rotate(center, angleVector);
    m_dimAlignedData.extensionPoint2.rotate(center, angleVector);
    update();
}

void RS_DimAligned::scale(const RS_Vector& center, const RS_Vector& factor) {
    RS_Dimension::scale(center, factor);

    m_dimAlignedData.extensionPoint1.scale(center, factor);
    m_dimAlignedData.extensionPoint2.scale(center, factor);
    update();
}

void RS_DimAligned::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    RS_Dimension::mirror(axisPoint1, axisPoint2);

    m_dimAlignedData.extensionPoint1.mirror(axisPoint1, axisPoint2);
    m_dimAlignedData.extensionPoint2.mirror(axisPoint1, axisPoint2);
    update();
}

void RS_DimAligned::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    //e->calculateBorders();
    if (getMin().isInWindow(firstCorner, secondCorner) && getMax().isInWindow(firstCorner, secondCorner)) {
        move(offset);
    }
    else {
        //RS_Vector v = data.definitionPoint - edata.extensionPoint2;
        const double len = m_dimAlignedData.extensionPoint2.distanceTo(m_dimGenericData.definitionPoint);
        const double ang1 = m_dimAlignedData.extensionPoint1.angleTo(m_dimAlignedData.extensionPoint2) + M_PI_2;

        if (m_dimAlignedData.extensionPoint1.isInWindow(firstCorner, secondCorner)) {
            m_dimAlignedData.extensionPoint1.move(offset);
        }
        if (m_dimAlignedData.extensionPoint2.isInWindow(firstCorner, secondCorner)) {
            m_dimAlignedData.extensionPoint2.move(offset);
        }

        double ang2 = m_dimAlignedData.extensionPoint1.angleTo(m_dimAlignedData.extensionPoint2) + M_PI_2;

        double diff = RS_Math::getAngleDifference(ang1, ang2);
        if (diff > M_PI) {
            diff -= 2 * M_PI;
        }

        if (fabs(diff) > M_PI_2) {
            ang2 = RS_Math::correctAngle(ang2 + M_PI);
        }

        const RS_Vector v = RS_Vector::polar(len, ang2);
        m_dimGenericData.definitionPoint = m_dimAlignedData.extensionPoint2 + v;
    }
    updateDim(true);
}

void RS_DimAligned::moveRef(const RS_Vector& ref, const RS_Vector& offset) {
    if (ref.distanceTo(m_dimGenericData.definitionPoint) < 1.0e-4) {
        const RS_ConstructionLine l(nullptr, RS_ConstructionLineData(m_dimAlignedData.extensionPoint1, m_dimAlignedData.extensionPoint2));
        const double d = l.getDistanceToPoint(m_dimGenericData.definitionPoint + offset);
        double a = m_dimAlignedData.extensionPoint2.angleTo(m_dimGenericData.definitionPoint);
        const double ad = RS_Math::getAngleDifference(
            a, m_dimAlignedData.extensionPoint2.angleTo(m_dimGenericData.definitionPoint + offset));

        if (fabs(ad) > M_PI_2 && fabs(ad) < 3.0 / 2.0 * M_PI) {
            a = RS_Math::correctAngle(a + M_PI);
        }

        const RS_Vector v = RS_Vector::polar(d, a);
        m_dimGenericData.definitionPoint = m_dimAlignedData.extensionPoint2 + v;
        updateDim(true);
    }
    else if (ref.distanceTo(m_dimGenericData.middleOfText) < 1.0e-4) {
        m_dimGenericData.middleOfText.move(offset);
        updateDim(false);
    }
    else if (ref.distanceTo(m_dimAlignedData.extensionPoint1) < 1.0e-4) {
        const double a1 = m_dimAlignedData.extensionPoint2.angleTo(m_dimAlignedData.extensionPoint1);
        const double a2 = m_dimAlignedData.extensionPoint2.angleTo(m_dimAlignedData.extensionPoint1 + offset);
        const double d1 = m_dimAlignedData.extensionPoint2.distanceTo(m_dimAlignedData.extensionPoint1);
        rotate(m_dimAlignedData.extensionPoint2, a2 - a1);
        if (fabs(d1) > 1.0e-4) {
            const double d2 = m_dimAlignedData.extensionPoint2.distanceTo(m_dimAlignedData.extensionPoint1 + offset);
            scale(m_dimAlignedData.extensionPoint2, RS_Vector(d2 / d1, d2 / d1));
        }
        updateDim(true);
    }
    else if (ref.distanceTo(m_dimAlignedData.extensionPoint2) < 1.0e-4) {
        const double a1 = m_dimAlignedData.extensionPoint1.angleTo(m_dimAlignedData.extensionPoint2);
        const double a2 = m_dimAlignedData.extensionPoint1.angleTo(m_dimAlignedData.extensionPoint2 + offset);
        const double d1 = m_dimAlignedData.extensionPoint1.distanceTo(m_dimAlignedData.extensionPoint2);
        rotate(m_dimAlignedData.extensionPoint1, a2 - a1);
        if (fabs(d1) > 1.0e-4) {
            const double d2 = m_dimAlignedData.extensionPoint1.distanceTo(m_dimAlignedData.extensionPoint2 + offset);
            scale(m_dimAlignedData.extensionPoint1, RS_Vector(d2 / d1, d2 / d1));
        }
        updateDim(true);
    }
}

/**
 * Dumps the point's data to stdout.
 */
std::ostream& operator <<(std::ostream& os, const RS_DimAligned& d) {
    os << " DimAligned: " << d.getGenericData() << "\n" << d.getEData() << "\n";
    return os;
}
