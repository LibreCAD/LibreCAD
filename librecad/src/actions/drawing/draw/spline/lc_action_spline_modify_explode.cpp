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

#include "lc_action_spline_modify_explode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>

#include <boost/multiprecision/cpp_int.hpp>

#include "lc_spline_explode_options_filler.h"
#include "lc_spline_explode_options_widget.h"
#include "lc_splinepoints.h"
#include "lc_parabola.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurvetransform.h"
#include "rs_entity.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_line.h"
#include "rs_pen.h"
#include "rs_polyline.h"
#include "rs_spline.h"

namespace {
    // Parabola is a quadratic Bezier (3 control points), so the base
    // LC_SplinePoints stroking infrastructure handles it directly.
    const EntityTypeList g_enTypeList = {RS2::EntitySpline, RS2::EntityOffsetCurve, RS2::EntitySplinePoints,
                                         RS2::EntityParabola};

    RS_Entity* nativeExplodeOwner(RS_Entity* entity) {
        if (entity != nullptr && entity->getParent() != nullptr &&
            entity->getParent()->rtti() == RS2::EntityOffsetCurve) return entity->getParent();
        return entity;
    }

    bool finitePoint(const RS_Vector& p) {
        return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    bool samePoint(const RS_Vector& a, const RS_Vector& b) {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }

    bool hasNonPlanarDefinition(const RS_Entity* entity) {
        const auto nonPlanar=[](const RS_Vector& point) {
            return !std::isfinite(point.z) || point.z!=0.;
        };
        if (const auto* spline=dynamic_cast<const RS_Spline*>(entity)) {
            const auto& data=spline->getData();
            return std::any_of(data.controlPoints.begin(),data.controlPoints.end(),nonPlanar);
        }
        if (const auto* points=dynamic_cast<const LC_SplinePoints*>(entity)) {
            const auto& data=points->getData();
            if (std::any_of(data.controlPoints.begin(),data.controlPoints.end(),nonPlanar)) return true;
            if (const auto* parabola=dynamic_cast<const LC_Parabola*>(entity)) {
                const auto& controls=parabola->getData().m_controlPoints;
                return std::any_of(controls.begin(),controls.end(),nonPlanar);
            }
        }
        return false;
    }

    // Match the actual RS_Line length calculation and, for each polyline,
    // its sum of child lengths before creating any output or preview.
    bool validStrokeComponents(const std::vector<std::vector<RS_Vector>>& components,
                               bool closed, bool requirePolylineLength) {
        if (components.empty()) return false;
        for (const auto& points : components) {
            if (points.size()<2) return false;
            double total=0.;
            const auto edge=[&](const RS_Vector& a,const RS_Vector& b) {
                if (!finitePoint(a)||!finitePoint(b)||samePoint(a,b)) return false;
                const double length=a.distanceTo(b);
                if (!std::isfinite(length) || !(length>0.)) return false;
                if (requirePolylineLength) {
                    total+=length;
                    if (!std::isfinite(total)) return false;
                }
                return true;
            };
            for (std::size_t i=1;i<points.size();++i)
                if (!edge(points[i-1],points[i])) return false;
            if (closed && !samePoint(points.back(),points.front()) && !edge(points.back(),points.front())) return false;
        }
        return true;
    }

    // Compare the source seam before rounding. Endpoint jets can round the
    // same rational point differently when their local frames differ.
    using Exact = boost::multiprecision::cpp_rational;
    using Homogeneous = std::array<Exact, 4>;
    bool exactEndpoint(const RS_SplineData& d, double t, bool left,
                       std::array<Exact, 3>& point) {
        const auto begin=d.knotslist.begin()+static_cast<std::ptrdiff_t>(d.degree);
        const auto end=d.knotslist.begin()+static_cast<std::ptrdiff_t>(d.controlPoints.size()+1);
        const auto bound=left ? std::lower_bound(begin,end,t) : std::upper_bound(begin,end,t);
        if (bound==begin) return false;
        const std::size_t span=static_cast<std::size_t>(bound-d.knotslist.begin()-1);
        if (span<d.degree || span>=d.controlPoints.size()) return false;
        std::array<Homogeneous, RS_Spline::MaxSupportedDegree+1> work;
        const auto p=d.degree;
        for (std::size_t j=0;j<=p;++j) {
            const auto i=span-p+j;
            const auto& c=d.controlPoints[i]; const Exact w(d.weights[i]);
            work[j]={Exact(c.x)*w,Exact(c.y)*w,Exact(c.z)*w,w};
        }
        const Exact value(t);
        for (std::size_t r=1;r<=p;++r) for (std::size_t j=p;j>=r;--j) {
            const std::size_t i=span-p+j;
            const Exact lo(d.knotslist[i]),hi(d.knotslist[i+p+1-r]);
            if (!(lo<hi)) return false;
            const Exact alpha=(value-lo)/(hi-lo), beta=1-alpha;
            for (std::size_t k=0;k<4;++k)
                work[j][k]=beta*work[j-1][k]+alpha*work[j][k];
            if (j==r) break;
        }
        if (!(work[p][3]>0)) return false;
        for (std::size_t k=0;k<3;++k) point[k]=work[p][k]/work[p][3];
        return true;
    }

    // A full-multiplicity knot separates its adjacent control points. Keep
    // both one-sided limits even when the requested uniform grid misses it.
    bool splineComponents(const RS_Spline& spline, int segments,
                          std::vector<std::vector<RS_Vector>>& output, bool& closed,
                          std::size_t cap) {
        const auto& d = spline.getData();
        if (segments < 1 || static_cast<std::size_t>(segments) >= cap) return false;
        double lo=0., hi=0.;
        if (!spline.getParameterDomain(lo, hi)) return false;
        const double step = (hi-lo)/segments;
        if (!std::isfinite(step) || !(step > 0.)) return false;
        if (!std::all_of(d.knotslist.begin(), d.knotslist.end(), [](double v){return std::isfinite(v);}) ||
            !std::is_sorted(d.knotslist.begin(), d.knotslist.end()) ||
            !std::all_of(d.controlPoints.begin(), d.controlPoints.end(), finitePoint) ||
            !std::all_of(d.weights.begin(), d.weights.end(), [](double v){return std::isfinite(v) && v>0.;})) return false;
        struct Break { double t; RS_Vector left, right; };
        std::vector<Break> breaks;
        const std::size_t p=d.degree;
        for (std::size_t first=0; first<d.knotslist.size();) {
            std::size_t last=first+1;
            while (last<d.knotslist.size() && d.knotslist[last]==d.knotslist[first]) ++last;
            if (last-first > p+1) return false;
            const double t=d.knotslist[first];
            if (t>lo && t<hi && last-first==p+1) {
                if (first==0 || first>=d.controlPoints.size()) return false;
                const auto& left=d.controlPoints[first-1];
                const auto& right=d.controlPoints[first];
                if (!samePoint(left,right)) breaks.push_back({t,left,right});
            }
            first=last;
        }
        std::vector<std::vector<RS_Vector>> staged(1);
        std::size_t vertices=0;
        auto append = [&](const RS_Vector& point) {
            if (!finitePoint(point) || vertices>=cap) return false;
            staged.back().push_back(point); ++vertices; return true;
        };
        if (!append(spline.getPointAt(lo))) return false;
        std::size_t next=0;
        double previous=lo;
        for (int i=1; i<=segments; ++i) {
            const double t=i==segments ? hi : lo+i*step;
            if (!std::isfinite(t) || !(t>previous) || t>hi) return false;
            previous=t;
            bool atBreak=false;
            while (next<breaks.size() && breaks[next].t<=t) {
                const auto& b=breaks[next++];
                if (!append(b.left)) return false;
                staged.emplace_back();
                if (!append(b.right)) return false;
                atBreak = b.t==t;
            }
            if (!atBreak && !append(spline.getPointAt(t))) return false;
        }
        if (next!=breaks.size()) return false;
        const bool isClosed=spline.isClosed();
        if (isClosed) {
            std::array<Exact,3> first, last;
            if (!exactEndpoint(d,lo,false,first) || !exactEndpoint(d,hi,true,last) || first!=last) return false;
            const RS_Vector seam{first[0].convert_to<double>(),first[1].convert_to<double>(),first[2].convert_to<double>()};
            if (!finitePoint(seam)) return false;
            staged.front().front()=seam;
            staged.back().back()=seam;
        }
        if (isClosed && staged.size()>1) {
            // Join only the actual parameter seam, never an interior break.
            auto tail=std::move(staged.back()); staged.pop_back();
            tail.insert(tail.end(), staged.front().begin()+1, staged.front().end());
            staged.front()=std::move(tail);
        }
        // The grid has strictly increasing parameters. Equal adjacent points
        // therefore erase a requested interval, so refuse rather than silently
        // reducing the segment count. The only intentional seam duplicate was
        // removed explicitly while joining the first and last components.
        for (const auto& component : staged) if (component.size()<2) return false;
        output.swap(staged);
        closed=isClosed && output.size()==1 && breaks.empty();
        return true;
    }
}

// fixme - potentially, the action may be expanded even more - and used to expand circle, arcs, and ellipses to lines.
// fixme - todo - sand - potentially, the action may be improved by specifying maximum distance of approximation (instead of segments count).
//  Need to think about this...
LC_ActionSplineExplode::LC_ActionSplineExplode(LC_ActionContext *actionContext)
    :LC_ActionSplineModifyBase("ActionDrawSplineExplode", actionContext, m_actionType = RS2::ActionDrawSplineExplode) {
}

void LC_ActionSplineExplode::doSaveOptions() {
    save("UseCustomSegmentsCount",m_useCustomSegmentsCount);
    save("CustomSegmentsCount",  m_customSegmentsCount);
    save("ToPolyline", m_createPolyline);
    save("UseCurrentLayer", m_useCurrentLayer);
    save("UseCurrentAttributes", m_useCurrentAttributes);
    save("KeepOriginals", m_keepOriginals);
}

void LC_ActionSplineExplode::doLoadOptions() {
    m_useCustomSegmentsCount = loadBool("UseCustomSegmentsCount", true);
    m_customSegmentsCount = loadInt("CustomSegmentsCount", m_customSegmentsCount);
    m_createPolyline = loadBool("ToPolyline", true);
    m_useCurrentLayer = loadBool("UseCurrentLayer", true);
    m_useCurrentAttributes = loadBool("UseCurrentAttributes", true);
    m_keepOriginals = loadBool("KeepOriginals", true);
}

bool LC_ActionSplineExplode::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    m_entityToModify = nativeExplodeOwner(m_entityToModify);
    if (m_entityToModify != nullptr && m_entityToModify->rtti() == RS2::EntityOffsetCurve &&
        (m_document == nullptr || m_entityToModify->isDeleted() || m_document->findEntityIndex(m_entityToModify) < 0)) return false;
    if (hasNonPlanarDefinition(m_entityToModify)) {
        commandMessage(tr("Cannot explode a spline with nonzero or invalid Z: line and polyline output is two-dimensional."));
        return false;
    }
    const int segmentsCount = obtainSegmentsCount();
    std::vector<std::vector<RS_Vector>> components;
    bool closed = false;
    if (!fillStrokeComponents(m_entityToModify, segmentsCount, components, closed)) return false;
    RS_Layer* layerToSet = m_useCurrentLayer ? m_graphicView->getGraphic()->getActiveLayer() : m_entityToModify->getLayer();
    RS_Pen penToUse = m_useCurrentAttributes ? m_graphicView->getGraphic()->getActivePen() : m_entityToModify->getPen(false);
    try {
        std::vector<std::unique_ptr<RS_Entity>> created;
        for (const auto& points : components) {
            if (m_createPolyline) {
                std::unique_ptr<RS_Entity> entity(createPolylineByVertexes(points, closed));
                if (!entity->hasValidBorders() || !std::isfinite(entity->getLength())) return false;
                entity->setPen(penToUse); entity->setLayer(layerToSet);
                created.push_back(std::move(entity));
            } else {
                for (std::size_t i=1; i<points.size(); ++i) {
                    auto entity=std::make_unique<RS_Line>(m_document, points[i-1], points[i]);
                    if (!entity->hasValidBorders() || !std::isfinite(entity->getLength()) || !(entity->getLength()>0.)) return false;
                    entity->setPen(penToUse); entity->setLayer(layerToSet);
                    created.push_back(std::move(entity));
                }
                if (closed && !samePoint(points.back(),points.front())) {
                    auto entity=std::make_unique<RS_Line>(m_document, points.back(), points.front());
                    if (!entity->hasValidBorders() || !std::isfinite(entity->getLength()) || !(entity->getLength()>0.)) return false;
                    entity->setPen(penToUse); entity->setLayer(layerToSet);
                    created.push_back(std::move(entity));
                }
            }
        }
        if (ctx.entitiesToAdd.size() > std::numeric_limits<int>::max() ||
            created.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()-ctx.entitiesToAdd.size()) ||
            (!m_keepOriginals && ctx.entitiesToDelete.size() >= std::numeric_limits<int>::max())) return false;
        auto additions=ctx.entitiesToAdd;
        auto removals=ctx.entitiesToDelete;
        additions.reserve(additions.size()+static_cast<int>(created.size()));
        for (auto& entity : created) additions.append(entity.get());
        if (!m_keepOriginals) removals.append(m_entityToModify);
        ctx.entitiesToAdd.swap(additions);
        ctx.entitiesToDelete.swap(removals);
        ctx.dontSetActiveLayerAndPen();
        for (auto& entity : created) entity.release();
        return true;
    } catch (const std::bad_alloc&) { return false; }
      catch (const std::length_error&) { return false; }
}

void LC_ActionSplineExplode::doTriggerSelections(const LC_DocumentModificationBatch& ctx) {
    if (ctx.success) {
        if (m_keepOriginals) {
            unselect(m_entityToModify);
        }
        select(ctx.entitiesToAdd);
    }
}

void LC_ActionSplineExplode::doTriggerCompletion([[maybe_unused]]bool success) {
    m_entityToModify = nullptr;
}

bool LC_ActionSplineExplode::mayModifySplineEntity(RS_Entity* entity) {
    entity = nativeExplodeOwner(entity);
    return entity != nullptr && g_enTypeList.contains(entity->rtti());
}

void LC_ActionSplineExplode::onMouseMove(const RS_Vector mouse, const int status, const LC_MouseEvent* e) {
    switch (status) {
        case SetEntity: {
            const auto entity = catchEntityByEvent(e, g_enTypeList);
            if (entity != nullptr){
                if (mayModifySplineEntity(entity)) {
                    highlightHoverWithRefPoints(entity, true);
                    if (hasNonPlanarDefinition(nativeExplodeOwner(entity))) {
                        appendInfoCursorZoneMessage(tr("Cannot explode a spline with nonzero or invalid Z: line and polyline output is two-dimensional."), 2, true);
                        break;
                    }
                    std::unique_ptr<RS_Entity> previewExplodedEntity(createModifiedSplineEntity(entity, mouse, false));
                    if (previewExplodedEntity != nullptr){
                        if (previewExplodedEntity->rtti()==RS2::EntityContainer) {
                            // Submit each component separately. Preview's generic
                            // container limit would replace a large group by a
                            // single bounding box spanning its gaps.
                            auto components=static_cast<RS_EntityContainer*>(previewExplodedEntity.get())->takeEntities();
                            for (auto& component : components) previewEntity(component.release());
                        } else previewEntity(previewExplodedEntity.release());
                    }
                }
            }
            break;
        }
        default:
            break;
    }
}

void LC_ActionSplineExplode::setEntityToModify(RS_Entity* entity) {
    m_entityToModify = nativeExplodeOwner(entity);
    trigger();
}

void LC_ActionSplineExplode::onMouseLeftButtonRelease([[maybe_unused]]int status, const LC_MouseEvent* e) {
    const auto entity = catchEntityByEvent(e, g_enTypeList);
    if (entity != nullptr) {
        if (mayModifySplineEntity(entity)) {
            setEntityToModify(entity);
        }
    }
}

RS_Entity *LC_ActionSplineExplode::createModifiedSplineEntity(RS_Entity *e, [[maybe_unused]]RS_Vector controlPoint, [[maybe_unused]]bool startDirection) {
    const int segmentsCount = obtainSegmentsCount();
    std::vector<std::vector<RS_Vector>> components;
    bool closed = false;
    if (!fillStrokeComponents(e, segmentsCount, components, closed)) return nullptr;
    try {
        const bool useLines=!m_createPolyline && !validStrokeComponents(components,closed,true);
        if (components.size()==1 && !useLines) return createPolylineByVertexes(components.front(), closed);
        auto group=std::make_unique<RS_EntityContainer>(nullptr, false);
        std::vector<std::unique_ptr<RS_Entity>> children;
        children.reserve(components.size());
        for (const auto& points : components) {
            if (useLines) {
                const auto addLine=[&](const RS_Vector& a,const RS_Vector& b) {
                    auto line=std::make_unique<RS_Line>(group.get(),a,b);
                    children.push_back(std::move(line));
                    group->addEntity(children.back().get());
                };
                for (std::size_t i=1;i<points.size();++i) addLine(points[i-1],points[i]);
                if (closed && !samePoint(points.back(),points.front())) addLine(points.back(),points.front());
            } else {
                std::unique_ptr<RS_Entity> polyline(createPolylineByVertexes(points, false));
                polyline->setParent(group.get());
                children.push_back(std::move(polyline));
                group->addEntity(children.back().get());
            }
        }
        group->setOwner(true);
        for (auto& child : children) child.release();
        return group.release();
    } catch (const std::bad_alloc&) { return nullptr; }
      catch (const std::length_error&) { return nullptr; }
}

bool LC_ActionSplineExplode::fillStrokeComponents(RS_Entity* e, int segmentsCount,
        std::vector<std::vector<RS_Vector>>& components, bool& closed) const {
    try {
        e=nativeExplodeOwner(e);
        if (!e) return false;
        if (hasNonPlanarDefinition(e)) return false;
        if (e->rtti()==RS2::EntityOffsetCurve) {
            auto prepared=LC_OffsetCurveTransform::prepare(*e, {}, true);
            if (!prepared || prepared.entity->rtti()!=RS2::EntitySpline) return false;
            std::vector<std::vector<RS_Vector>> staged;
            bool stagedClosed=false;
            if (!splineComponents(*static_cast<const RS_Spline*>(prepared.entity.get()), segmentsCount,
                                  staged, stagedClosed, LC_OffsetCheckLimits{}.maxVertices)) return false;
            for (const auto& component : staged)
                for (const auto& point : component) if (point.z!=0.) return false;
            if (!validStrokeComponents(staged,stagedClosed,m_createPolyline)) return false;
            components.swap(staged); closed=stagedClosed; return true;
        }
        if (e->rtti()==RS2::EntitySpline) {
            std::vector<std::vector<RS_Vector>> staged;
            bool stagedClosed=false;
            if (!splineComponents(*static_cast<const RS_Spline*>(e), segmentsCount, staged, stagedClosed,
                                  static_cast<std::size_t>(std::numeric_limits<int>::max())) ||
                !validStrokeComponents(staged,stagedClosed,m_createPolyline)) return false;
            components.swap(staged); closed=stagedClosed; return true;
        }
        if (segmentsCount<1 || segmentsCount==std::numeric_limits<int>::max()) return false;
        std::vector<RS_Vector> points;
        bool pointClosed=false;
        if (e->rtti()==RS2::EntitySplinePoints || e->rtti()==RS2::EntityParabola) {
            const auto* source=static_cast<const LC_SplinePoints*>(e);
            if (source->getData().controlPoints.size()<2) return false;
            LC_SplinePointsSegment segment;
            if (source->getSegmentCount()==1 && source->tryGetSegment(0,segment) &&
                segment.kind==LC_SplinePointsSegment::Kind::Line) {
                points.reserve(static_cast<std::size_t>(segmentsCount)+1);
                points.push_back(segment.start);
                const Exact ax(segment.start.x), ay(segment.start.y), az(segment.start.z);
                const Exact dx=Exact(segment.end.x)-ax, dy=Exact(segment.end.y)-ay, dz=Exact(segment.end.z)-az;
                for (int i=1;i<=segmentsCount;++i) {
                    // An exact fraction avoids overflow and cancellation even
                    // for opposite-sign endpoints near the binary64 limits.
                    const Exact t=Exact(i)/segmentsCount;
                    const RS_Vector p=i==segmentsCount ? segment.end : RS_Vector{
                        (ax+dx*t).convert_to<double>(), (ay+dy*t).convert_to<double>(),
                        (az+dz*t).convert_to<double>()};
                    if (!finitePoint(p) || samePoint(points.back(),p)) return false;
                    points.push_back(p);
                }
                pointClosed=source->isClosed();
            } else fillStrokePoints(e,segmentsCount,points,pointClosed);
        } else fillStrokePoints(e,segmentsCount,points,pointClosed);
        if (points.size()<2 || !std::all_of(points.begin(),points.end(),finitePoint)) return false;
        // The spline-points stroker excludes each span's endpoint; the next
        // span contributes that join once. Equal consecutive samples erase a
        // real grid interval rather than representing an intentional join.
        if (pointClosed) {
            if (samePoint(points.front(),points.back())) return false;
            points.push_back(points.front());
        }
        std::vector<std::vector<RS_Vector>> staged;
        staged.push_back(std::move(points));
        if (!validStrokeComponents(staged,pointClosed,m_createPolyline)) return false;
        components.swap(staged); closed=pointClosed;
        return true;
    } catch (const std::bad_alloc&) { return false; }
      catch (const std::length_error&) { return false; }
}

void  LC_ActionSplineExplode::fillStrokePoints(RS_Entity *e, const int segmentsCount, std::vector<RS_Vector> &strokePoints, bool &closed) const {
    e = nativeExplodeOwner(e);
    if (e == nullptr) return;
    switch (e->rtti()){
        case RS2::EntityOffsetCurve: {
            strokePoints.clear();
            closed = false;
            // The ordinary stroker divides by the count. Admit its native-only
            // use before allocation, and never turn invalid samples into output.
            if (segmentsCount < 1 || static_cast<std::size_t>(segmentsCount) >= LC_OffsetCheckLimits{}.maxVertices) return;
            auto prepared = LC_OffsetCurveTransform::prepare(*e, {}, true);
            if (!prepared || prepared.entity->rtti() != RS2::EntitySpline) return;
            const auto* spline = static_cast<const RS_Spline*>(prepared.entity.get());
            spline->fillStrokePoints(segmentsCount, strokePoints);
            if (!std::all_of(strokePoints.begin(), strokePoints.end(), [](const RS_Vector& point) {
                return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
                    std::isfinite(point.z) && point.z == 0;
            })) { strokePoints.clear(); return; }
            closed = spline->isClosed();
            break;
        }
        case RS2::EntityParabola:
        case RS2::EntitySplinePoints:{
            const auto* splinePoints = static_cast<LC_SplinePoints *>(e);
            splinePoints->fillStrokePoints(segmentsCount, strokePoints);
            closed = splinePoints->isClosed();
            break;
        }
        case RS2::EntitySpline:{
            const auto* spline = static_cast<RS_Spline *>(e);
            spline->fillStrokePoints(segmentsCount, strokePoints);
            closed = spline->isClosed();
            break;
        }
        default:
            break;
    }
}

int LC_ActionSplineExplode::obtainSegmentsCount() const {
    int segmentsCount = 0;
    if (m_useCustomSegmentsCount){
        segmentsCount = m_customSegmentsCount;
    }
    else{
        segmentsCount = getSegmentsCountFromDrawing();
    }
    return segmentsCount;
}

RS_Entity *LC_ActionSplineExplode::createPolylineByVertexes(const std::vector<RS_Vector> &strokePoints, const bool closed) const {
    auto result = std::make_unique<RS_Polyline>(nullptr);
    const size_t size = strokePoints.size();
    for (size_t i= 0; i < size; i++){
        const RS_Vector vertex = strokePoints[i];
        result->addVertex(vertex);
    }
    result->setClosed(closed);
    return result.release();
}

void LC_ActionSplineExplode::updateActionPrompt() {
    switch (getStatus()){
        case SetEntity:{
            updatePromptTRCancel(tr("Select spline or spline points entity"));
            break;
        }
        default:
            break;
    }
}

LC_ActionOptionsWidget *LC_ActionSplineExplode::createOptionsWidget() {
    return new LC_SplineExplodeOptionsWidget();
}

LC_ActionOptionsPropertiesFiller* LC_ActionSplineExplode::createOptionsFiller() {
   return new LC_SplineExplodeOptionsFiller();
}

int LC_ActionSplineExplode::getSegmentsCountFromDrawing() const {
    const RS_Graphic* graphic = m_graphicView->getGraphic();
    int result=8;
    if (graphic != nullptr) {
        result = graphic->getVariableInt("$SPLINESEGS", result);
    }
    return result;
}
