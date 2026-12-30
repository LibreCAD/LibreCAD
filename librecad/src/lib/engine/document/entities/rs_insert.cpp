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

#include "rs_insert.h"
#include "lc_insert_transform.h"
#include "lc_insertexpansionvalidation.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurvetransform.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#include "lc_hatchdensity.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_color.h"
#include "rs_debug.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_point.h"
#include "rs_pen.h"

namespace {
bool transformedConicFinite(const RS_Entity& entity, const LC_InsertTransform& transform,
                            const LC_InsertTransformParts& parts);
bool transformedSplineFinite(const RS_Spline& spline, const LC_InsertTransform& transform,
                             const LC_InsertTransformParts& parts);
}

bool lcInsertPrimitiveTransformFinite(const RS_Entity& entity,
    const LC_InsertTransform& transform, const LC_InsertTransformParts& parts) {
    const auto finite = [](const RS_Vector& p) {
        return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    const auto transformPoint = [&](RS_Vector point) {
        if (!finite(point)) return false;
        if (parts.preAngle != 0.0) {
            point.rotate(lcInsertTransformOrigin(), parts.preAngle);
            if (!finite(point)) return false;
        }
        point.scale(lcInsertTransformOrigin(), {parts.scaleX, std::abs(parts.scaleY)});
        if (!finite(point)) return false;
        if (parts.reversesOrientation) {
            point.mirror(lcInsertTransformOrigin(), lcInsertTransformReflectionAxisPoint());
            if (!finite(point)) return false;
        }
        point.rotate(lcInsertTransformOrigin(), parts.angle);
        if (!finite(point)) return false;
        point.move({transform.tx, transform.ty});
        return finite(point);
    };
    // Do not assume an inherited virtual transform has these semantics.
    if (typeid(entity) == typeid(RS_Line)) {
        const auto& line = static_cast<const RS_Line&>(entity);
        return transformPoint(line.getStartpoint()) && transformPoint(line.getEndpoint());
    }
    if (typeid(entity) == typeid(RS_Point))
        return transformPoint(static_cast<const RS_Point&>(entity).getPos());
    if (typeid(entity) == typeid(RS_Circle) || typeid(entity) == typeid(RS_Arc) ||
        typeid(entity) == typeid(RS_Ellipse))
        return transformedConicFinite(entity, transform, parts);
    if (typeid(entity) == typeid(RS_Spline))
        return transformedSplineFinite(static_cast<const RS_Spline&>(entity), transform, parts);
    return true;
}

namespace {

const QString& layerZeroName() {
    static const QString name = QStringLiteral("0");
    return name;
}

// Cheap, unvalidated name check -- only safe for a layer pointer known to be
// live (e.g. straight from RS_Entity::getLayer() on a real, still-owned
// entity). NOT a substitute for RS_Entity::layerNameEquals(), which validates
// the pointer first: block clones can retain dangling layer pointers (see
// RS_Entity::validatedLayer's doc comment), and calling this on one would be
// a use-after-free. Named distinctly from the RS_Entity member of a similar
// name so an unqualified call from inside an RS_Insert member function can't
// silently resolve to the wrong one via C++ name lookup.
bool layerIsNamed(RS_Layer *layer, const QString &name) {
    return layer != nullptr && layer->getName().compare(name, Qt::CaseInsensitive) == 0;
}

bool usesInheritedLayer(const RS_Entity& entity) {
    return layerIsNamed(entity.getLayer(), layerZeroName());
}

// Expanded INSERTs are flattened, so the derived child must retain the
// visibility contributed by every block-reference ancestor. Layer 0 is the
// exception: within a block definition it inherits that ancestor's layer.
bool hasEffectiveInsertVisibility(const RS_Entity& entity, bool inheritedVisibility) {
    if (!inheritedVisibility || entity.isDeleted()
        || !entity.getFlag(RS2::FlagVisible)) {
        return false;
    }
    if (usesInheritedLayer(entity))
        return true;

    // getLayer() validates imported layer pointers once an entity belongs to a
    // graphic. Avoid RS_Entity::isVisible() here because its explicit-layer
    // fast path intentionally assumes a live pointer.
    const RS_Layer* layer = entity.getLayer();
    return layer == nullptr || !layer->isFrozen();
}

enum class InsertTransformCapability {
    NativeOrthogonal,
    CircleToEllipse,
    ArcToEllipse,
    OffsetToSpline,
    NestedInsert,
    Unsupported
};

InsertTransformCapability transformCapability(const RS_Entity& entity) {
    switch (entity.rtti()) {
    case RS2::EntityCircle:
        return InsertTransformCapability::CircleToEllipse;
    case RS2::EntityArc:
        return InsertTransformCapability::ArcToEllipse;
    case RS2::EntityInsert:
        return InsertTransformCapability::NestedInsert;
    case RS2::EntityOffsetCurve:
        return InsertTransformCapability::OffsetToSpline;
    // These entity families currently own a two-dimensional scale/rotate/move
    // implementation. Each remains explicitly listed so a new EntityType is
    // rejected until its INSERT-transform semantics are reviewed.
    case RS2::EntityPoint:
    case RS2::EntityLine:
    case RS2::EntityPolyline:
    case RS2::EntityEllipse:
    case RS2::EntityHyperbola:
    case RS2::EntitySolid:
    case RS2::EntityConstructionLine:
    case RS2::EntityMText:
    case RS2::EntityText:
    case RS2::EntityDimAligned:
    case RS2::EntityDimLinear:
    case RS2::EntityDimRadial:
    case RS2::EntityDimDiametric:
    case RS2::EntityDimAngular:
    case RS2::EntityDimArc:
    case RS2::EntityDimOrdinate:
    case RS2::EntityTolerance:
    case RS2::EntityDimLeader:
    case RS2::EntityHatch:
    case RS2::EntityImage:
    case RS2::EntityWipeout:
    case RS2::EntityMLeader:
    case RS2::EntitySpline:
    case RS2::EntitySplinePoints:
    case RS2::EntityParabola:
    // An LFF glyph may be assembled from another glyph: "[0051] Q" is the
    // line "C004f" - clone the block of 'O' - followed by its own stroke, so
    // RS_Font::generateLffFont() nests that clone inside the letter block.
    // RS_Block::clone() always returns an RS_Block, which is why the child
    // arrives here as EntityBlock rather than EntityFontChar.
    // RS_EntityContainer implements scale/rotate/move by recursing into its
    // children, so such a child transforms natively like any other entity.
    case RS2::EntityBlock:
        return InsertTransformCapability::NativeOrthogonal;
    case RS2::EntityUnknown:
    case RS2::EntityContainer:
    case RS2::EntityFontChar:
    case RS2::EntityGraphic:
    case RS2::EntityVertex:
    case RS2::EntityOverlayBox:
    case RS2::EntityPreview:
    case RS2::EntityPattern:
    case RS2::EntityOverlayLine:
    case RS2::EntityRefPoint:
    case RS2::EntityRefLine:
    case RS2::EntityRefConstructionLine:
    case RS2::EntityRefArc:
    case RS2::EntityRefCircle:
    case RS2::EntityRefEllipse:
    case RS2::EntitySnapMark:
    case RS2::EntitySnapLine:
    case RS2::EntitySnapArc:
    case RS2::EntitySnapCircle:
    case RS2::EntitySnapConstructionLine:
    case RS2::EntityDimArrowBlock:
        return InsertTransformCapability::Unsupported;
    }
    return InsertTransformCapability::Unsupported;
}

// The scale factors of a composed transform are rebuilt from a matrix, so an exact uniform
// scale comes out a few ulps apart at some angles (3 to 5% of them): a bare epsilon made an
// arc or circle there an ellipse. See LC_InsertTransform::UniformScaleTolerance.
bool isUniformScale(const LC_InsertTransformParts& parts) {
    const double tolerance = LC_InsertTransform::UniformScaleTolerance
                             * std::max(std::abs(parts.scaleX), std::abs(parts.scaleY));
    return std::abs(std::abs(parts.scaleX) - std::abs(parts.scaleY)) <= tolerance;
}

constexpr std::size_t offsetCloneWalkLimit = 1U << 20;

bool demoteOffsetDescendants(RS_Entity& clone, bool& demoted) {
    if (!clone.isContainer())
        return true;
    struct Pending {
        RS_EntityContainer* container;
        bool privatePath;
    };
    struct Replacement {
        RS_EntityContainer* container;
        int index;
        std::unique_ptr<RS_Spline> spline;
    };
    std::vector<Pending> pending{{static_cast<RS_EntityContainer*>(&clone), true}};
    std::unordered_map<RS_EntityContainer*, unsigned> visited;
    std::vector<Replacement> replacements;
    std::size_t work = 0;
    bool borrowedPath = false;
    while (!pending.empty()) {
        if (work++ >= offsetCloneWalkLimit) return false;
        const auto item = pending.back();
        pending.pop_back();
        const bool privatePath = item.privatePath && item.container->isOwner();
        borrowedPath |= !privatePath;
        const unsigned state = privatePath ? 1u : 2u;
        auto& seen = visited[item.container];
        if ((seen & state) != 0)
            continue;
        seen |= state;
        if (item.container->count() > static_cast<unsigned>(std::numeric_limits<int>::max()))
            return false;
        for (int index = 0; index < static_cast<int>(item.container->count()); ++index) {
            if (work++ >= offsetCloneWalkLimit) return false;
            RS_Entity* child = item.container->entityAt(index);
            if (child == nullptr)
                continue;
            if (child->rtti() == RS2::EntityOffsetCurve) {
                // Inspect borrowed paths too, but never replace or transform
                // their source offsets through an allegedly private clone.
                if (!privatePath)
                    return false;
                demoted = true;
                auto plain = static_cast<const LC_OffsetCurve*>(child)->toPlainSpline();
                if (!plain)
                    return false;
                plain->reparent(item.container);
                pending.push_back({plain.get(), true});
                replacements.push_back({item.container, index, std::move(plain)});
            } else if (child->isContainer()) {
                pending.push_back({static_cast<RS_EntityContainer*>(child), privatePath});
            }
        }
    }
    // A later generic container transform would also edit borrowed non-offset
    // siblings. Refuse the whole new fallback before publishing replacements.
    if (demoted && borrowedPath) return false;
    // Prepare everything and reject borrowed aliases before deleting any child.
    for (auto& replacement : replacements) {
        replacement.container->setEntityAt(replacement.index, replacement.spline.get());
        replacement.spline.release();
    }
    return true;
}

// These checks are for the new offset-cache fallback only, not a change to
// legacy transforms of drawings which contain no native offsets.
bool finiteOffsetClone(const RS_Entity& root, const LC_InsertTransform* transform = nullptr,
                       const LC_InsertTransformParts* parts = nullptr) {
    std::vector<const RS_Entity*> pending{&root};
    std::unordered_map<const RS_Entity*, bool> visited;
    std::size_t work = 0;
    const auto finite = [](const RS_Vector& p) {
        return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    while (!pending.empty()) {
        if (work++ >= offsetCloneWalkLimit) return false;
        const auto* entity = pending.back(); pending.pop_back();
        if (!visited.emplace(entity, true).second) continue;
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity)) {
            const auto& data = spline->getData();
            const LC_OffsetCheckLimits limits;
            if (data.degree < 1 || data.degree > 3 || data.controlPoints.size() > limits.maxVertices ||
                data.fitPoints.size() > limits.maxVertices || !spline->validate()) return false;
            if (!std::all_of(data.weights.begin(), data.weights.end(), [](double w) { return std::isfinite(w) && w > 0; }) ||
                !std::all_of(data.knotslist.begin(), data.knotslist.end(), [](double k) { return std::isfinite(k); })) return false;
            for (const auto* points : {&data.controlPoints, &data.fitPoints}) for (const auto& point : *points) {
                if (work++ >= offsetCloneWalkLimit) return false;
                if (!finite(point)) return false;
                if (transform && parts) {
                    // Check the actual decomposed operation sequence as well as
                    // the complete matrix; neither may publish infinities.
                    auto mapped = point;
                    if (parts->preAngle != 0.0)
                        mapped.rotate(lcInsertTransformOrigin(), parts->preAngle);
                    if (!finite(mapped)) return false;
                    mapped.scale(lcInsertTransformOrigin(), {parts->scaleX, std::abs(parts->scaleY)});
                    if (!finite(mapped)) return false;
                    if (parts->reversesOrientation)
                        mapped.mirror(lcInsertTransformOrigin(), lcInsertTransformReflectionAxisPoint());
                    if (!finite(mapped)) return false;
                    mapped.rotate(lcInsertTransformOrigin(), parts->angle);
                    if (!finite(mapped)) return false;
                    mapped.move({transform->tx, transform->ty});
                    if (!finite(mapped) || !finite(transform->mapLeafPoint(point))) return false;
                }
            }
        }
        if (entity->isContainer()) {
            const auto& container = static_cast<const RS_EntityContainer&>(*entity);
            for (const auto* child : container) {
                if (work++ >= offsetCloneWalkLimit) return false;
                if (child) pending.push_back(child);
            }
        }
    }
    return true;
}

std::unique_ptr<RS_Entity> cloneForTransform(const RS_Entity& source,
                                              const LC_InsertTransformParts& parts, bool& offsetFallback) {
    offsetFallback = false;
    switch (transformCapability(source)) {
    case InsertTransformCapability::CircleToEllipse:
        if (!isUniformScale(parts)) {
            const auto& circle = static_cast<const RS_Circle&>(source);
            return std::make_unique<RS_Ellipse>(nullptr,
                RS_EllipseData{circle.getCenter(),
                               RS_Vector(circle.getRadius(), LC_InsertTransform::Zero),
                               LC_InsertTransform::IdentityScale,
                               LC_InsertTransform::Zero,
                               lcInsertTransformFullTurnRadians(), false});
        }
        break;
    case InsertTransformCapability::ArcToEllipse:
        if (!isUniformScale(parts)) {
            const auto& arc = static_cast<const RS_Arc&>(source);
            return std::make_unique<RS_Ellipse>(nullptr,
                RS_EllipseData{arc.getCenter(),
                               RS_Vector(arc.getRadius(), LC_InsertTransform::Zero),
                               LC_InsertTransform::IdentityScale,
                               arc.getAngle1(), arc.getAngle2(),
                               arc.isReversed()});
        }
        break;
    case InsertTransformCapability::NestedInsert:
    case InsertTransformCapability::Unsupported:
        return nullptr;
    case InsertTransformCapability::OffsetToSpline: {
        // Native proof transport can refuse rounded moves/rotations. Expand a
        // plain cache so the complete INSERT transform always reaches its geometry.
        auto plain = static_cast<const LC_OffsetCurve&>(source).toPlainSpline();
        offsetFallback = true;
        if (plain && !demoteOffsetDescendants(*plain, offsetFallback))
            return nullptr;
        return plain;
    }
    case InsertTransformCapability::NativeOrthogonal:
        break;
    }
    auto clone = std::unique_ptr<RS_Entity>(source.clone());
    if (clone && !demoteOffsetDescendants(*clone, offsetFallback))
        return nullptr;
    return clone;
}

void copyExpansionProperties(const RS_Entity& source, RS_Entity& target) {
    target.setPen(source.getPen(false));
    target.setLayer(source.getLayer());
    target.setVisible(source.getFlag(RS2::FlagVisible));
}

class ScopedEntityUpdateState final {
public:
    explicit ScopedEntityUpdateState(RS_Entity& entity)
        : m_entity(entity), m_previous(entity.isUpdateEnabled()) {
        m_entity.setUpdateEnabled(false);
    }

    ~ScopedEntityUpdateState() {
        m_entity.setUpdateEnabled(m_previous);
    }

private:
    RS_Entity& m_entity;
    bool m_previous;
};

bool scaleExpansionLeaf(RS_Entity& entity, const LC_InsertTransformParts& parts,
                        std::size_t& visits, unsigned depth = 0) {
    if (++visits > 1000000U || depth > 256U) return false;
    const RS_Vector factor(parts.scaleX, std::abs(parts.scaleY));
    // Font glyphs may contain cloned RS_Block nodes. They inherit the generic
    // container scale, so descend explicitly to observe a spline refusal.
    if (entity.rtti() == RS2::EntityHatch) {
        return static_cast<RS_Hatch&>(entity).scaleStaged(factor, [&](RS_Entity& loop) {
            return scaleExpansionLeaf(loop, parts, visits, depth + 1);
        });
    }
    if (entity.rtti() == RS2::EntityContainer || entity.rtti() == RS2::EntityBlock ||
        entity.rtti() == RS2::EntityFontChar) {
        auto& block = static_cast<RS_EntityContainer&>(entity);
        if (!(std::abs(factor.x) > RS_TOLERANCE && std::abs(factor.y) > RS_TOLERANCE))
            return true;
        if (!block.isOwner() || block.count() > static_cast<unsigned>(std::numeric_limits<int>::max()))
            return false;
        const int count = static_cast<int>(block.count());
        for (int index = 0; index < count; ++index) {
            auto* child = block.entityAt(index);
            if (!child) continue;
            // Hatch loops and embedded blocks are cloned as containers. Apply
            // the same circle/arc conversion as for a top-level block member.
            if ((child->rtti() == RS2::EntityCircle || child->rtti() == RS2::EntityArc)
                && !isUniformScale(parts)) {
                bool fallback = false;
                auto ellipse = cloneForTransform(*child, parts, fallback);
                if (!ellipse) return false;
                copyExpansionProperties(*child, *ellipse);
                ellipse->setParent(&block);
                child = ellipse.get();
                block.setEntityAt(index, ellipse.release());
            }
            if (!scaleExpansionLeaf(*child, parts, visits, depth + 1)) return false;
        }
        block.calculateBorders();
        return true;
    }
    return LC_OffsetCurveTransform::scaleStagedEntity(entity, lcInsertTransformOrigin(), factor);
}

bool rotateExpansionLeaf(RS_Entity& entity, double angle,
                         std::size_t& visits, unsigned depth = 0) {
    if (++visits > 1000000U || depth > 256U) return false;
    // Font glyph expansion may contain block nodes with inherited container
    // rotation; descend to observe status from any ordinary splines.
    if (entity.rtti() == RS2::EntityHatch) {
        return static_cast<RS_Hatch&>(entity).rotateStaged(RS_Vector{angle}, [&](RS_Entity& loop) {
            return rotateExpansionLeaf(loop, angle, visits, depth + 1);
        });
    }
    if (entity.rtti() == RS2::EntityContainer || entity.rtti() == RS2::EntityBlock ||
        entity.rtti() == RS2::EntityFontChar) {
        auto& block = static_cast<RS_EntityContainer&>(entity);
        if (!block.isOwner()) return false;
        for (auto* child : block)
            if (child && !rotateExpansionLeaf(*child, angle, visits, depth + 1)) return false;
        block.calculateBorders();
        return true;
    }
    return LC_OffsetCurveTransform::rotateStagedEntity(entity, lcInsertTransformOrigin(), angle);
}

bool applyTransform(RS_Entity& entity, const LC_InsertTransform& transform,
                    const LC_InsertTransformParts& parts) {
    ScopedEntityUpdateState updateState(entity);
    // The decomposition carries the determinant sign in sy.  Route that
    // reflection through the entity's mirror contract rather than hoping each
    // scale() implementation updates directional state (arc sweeps, hatch
    // angles, text alignment, image frames, and similar metadata) for a
    // negative component scale.
    std::size_t visits = 0;
    if (parts.preAngle != 0.0 && !rotateExpansionLeaf(entity, parts.preAngle, visits))
        return false;
    visits = 0;
    if (!scaleExpansionLeaf(entity, parts, visits))
        return false;
    if (parts.reversesOrientation)
        entity.mirror(lcInsertTransformOrigin(), lcInsertTransformReflectionAxisPoint());
    visits = 0;
    if (!rotateExpansionLeaf(entity, parts.angle, visits)) return false;
    const RS_Vector offset(transform.tx, transform.ty);
    if (typeid(entity) == typeid(RS_Spline))
        return static_cast<RS_Spline&>(entity).tryMove(offset);
    entity.move(offset);
    return true;
}

// Ordinary splines regenerate their display during each transform. Check the
// owned value data and every generated display line, including dormant fit and
// saved-open fields, before allowing a candidate to reach observable tables.
bool finiteSplineState(const RS_Spline& spline) {
    constexpr std::size_t limit = 1000000;
    std::size_t remaining = limit;
    const auto charge = [&](std::size_t n) {
        if (n > remaining) return false;
        remaining -= n;
        return true;
    };
    const auto finitePoint = [](const RS_Vector& p) {
        return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    const auto finiteNumber = [](double x) { return std::isfinite(x); };
    const auto& d = spline.getData();
    if (!spline.isOwner() || !charge(d.controlPoints.size()) || !charge(d.fitPoints.size()) ||
        !charge(d.knotslist.size()) || !charge(d.weights.size()) || !charge(d.savedOpenKnots.size()) ||
        !charge(spline.size()) || !finiteNumber(d.fitTolerance) ||
        !finitePoint(d.fitStartTangent) || !finitePoint(d.fitEndTangent) ||
        !std::all_of(d.controlPoints.begin(), d.controlPoints.end(), finitePoint) ||
        !std::all_of(d.fitPoints.begin(), d.fitPoints.end(), finitePoint) ||
        !std::all_of(d.knotslist.begin(), d.knotslist.end(), finiteNumber) ||
        !std::all_of(d.savedOpenKnots.begin(), d.savedOpenKnots.end(), finiteNumber) ||
        !std::all_of(d.weights.begin(), d.weights.end(),
                     [&](double value) { return finiteNumber(value) && value > 0.0; }) ||
        !spline.validate()) return false;
    for (const RS_Entity* child : spline) {
        if (!child || child->getParent() != &spline || typeid(*child) != typeid(RS_Line)) return false;
        const auto& line = static_cast<const RS_Line&>(*child);
        if (!finitePoint(line.getStartpoint()) || !finitePoint(line.getEndpoint())) return false;
    }
    return spline.count() == 0 || (finitePoint(spline.getMin()) && finitePoint(spline.getMax()));
}

bool transformedSplineFinite(const RS_Spline& source, const LC_InsertTransform& transform,
                             const LC_InsertTransformParts& parts) {
    if (!finiteSplineState(source)) return false;
    bool offsetFallback = false;
    auto clone = cloneForTransform(source, parts, offsetFallback);
    if (!clone || offsetFallback) return false;
    const auto& clonedSpline = *clone;
    if (typeid(clonedSpline) != typeid(RS_Spline)) return false;
    auto& spline = static_cast<RS_Spline&>(*clone);
    const bool hadDisplay = source.count() != 0;
    const auto hasDistinctControls = [](const RS_Spline& value) {
        const auto& points = value.getData().controlPoints;
        if (points.empty()) return false;
        const auto& first = points.front();
        return std::any_of(points.begin() + 1, points.end(), [&](const RS_Vector& p) {
            return p.x != first.x || p.y != first.y || p.z != first.z;
        });
    };
    const bool hadDistinctControls = hasDistinctControls(source);
    const auto finiteStage = [&] {
        return finiteSplineState(spline) && (!hadDisplay || spline.count() != 0) &&
               (!hadDistinctControls || hasDistinctControls(spline));
    };
    if (!finiteStage()) return false;
    ScopedEntityUpdateState updateState(spline);
    std::size_t visits = 0;
    if (parts.preAngle != 0.0 &&
        (!rotateExpansionLeaf(spline, parts.preAngle, visits) || !finiteStage())) return false;
    visits = 0;
    if (!scaleExpansionLeaf(spline, parts, visits) || !finiteStage()) return false;
    if (parts.reversesOrientation) {
        spline.mirror(lcInsertTransformOrigin(), lcInsertTransformReflectionAxisPoint());
        if (!finiteStage()) return false;
    }
    visits = 0;
    if (!rotateExpansionLeaf(spline, parts.angle, visits) || !finiteStage()) return false;
    return spline.tryMove({transform.tx, transform.ty}) && finiteStage();
}

// Validate the geometry actually produced by the same conversion and staged
// transform path used for expansion. This is intentionally limited to exact
// built-in conics; arbitrary derived virtual transforms are not assumed safe.
bool finiteConicState(const RS_Entity& entity) {
    const auto finite = [](const RS_Vector& p) {
        return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    if (!finite(entity.getMin()) || !finite(entity.getMax())) return false;
    if (typeid(entity) == typeid(RS_Circle)) {
        const auto& d = static_cast<const RS_Circle&>(entity).getData();
        return finite(d.center) && std::isfinite(d.radius);
    }
    if (typeid(entity) == typeid(RS_Arc)) {
        const auto& arc = static_cast<const RS_Arc&>(entity);
        const auto& d = arc.getData();
        return finite(d.center) && std::isfinite(d.radius) && std::isfinite(d.angle1) &&
               std::isfinite(d.angle2) && std::isfinite(d.startAngleDegrees) &&
               std::isfinite(d.otherAngleDegrees) && std::isfinite(d.angularLength) &&
               finite(arc.getStartpoint()) && finite(arc.getEndpoint());
    }
    if (typeid(entity) == typeid(RS_Ellipse)) {
        const auto& ellipse = static_cast<const RS_Ellipse&>(entity);
        const auto& d = ellipse.getData();
        if (!finite(d.center) || !finite(d.majorP) || !std::isfinite(d.ratio) ||
            !std::isfinite(d.angle1) || !std::isfinite(d.angle2) ||
            !std::isfinite(d.angleDegrees) || !std::isfinite(d.startAngleDegrees) ||
            !std::isfinite(d.otherAngleDegrees) || !std::isfinite(d.angularLength)) return false;
        const double minorX = -d.majorP.y * d.ratio, minorY = d.majorP.x * d.ratio;
        if (!std::isfinite(minorX) || !std::isfinite(minorY)) return false;
        if (d.isArc) return finite(ellipse.getStartpoint()) && finite(ellipse.getEndpoint());
        // For a full ellipse, check actual coordinate extrema independently of
        // potentially stale or numerically incomplete cached bounding boxes.
        const double extentX = std::hypot(d.majorP.x, minorX);
        const double extentY = std::hypot(d.majorP.y, minorY);
        return std::isfinite(extentX) && std::isfinite(extentY) &&
               std::isfinite(d.center.x - extentX) && std::isfinite(d.center.x + extentX) &&
               std::isfinite(d.center.y - extentY) && std::isfinite(d.center.y + extentY);
    }
    return false;
}

bool transformedConicFinite(const RS_Entity& entity, const LC_InsertTransform& transform,
                            const LC_InsertTransformParts& parts) {
    if (!finiteConicState(entity)) return false;
    const bool wasNondegenerate = [&] {
        if (typeid(entity) == typeid(RS_Circle)) return static_cast<const RS_Circle&>(entity).getRadius() > 0.0;
        if (typeid(entity) == typeid(RS_Arc)) return static_cast<const RS_Arc&>(entity).getRadius() > 0.0;
        const auto& d = static_cast<const RS_Ellipse&>(entity).getData();
        return (d.majorP.x != 0.0 || d.majorP.y != 0.0) && d.ratio > 0.0;
    }();
    bool offsetFallback = false;
    auto clone = cloneForTransform(entity, parts, offsetFallback);
    if (!clone || offsetFallback) return false;
    const auto finiteStage = [&] {
        if (!finiteConicState(*clone)) return false;
        if (wasNondegenerate) {
            const auto& clonedEntity = *clone;
            if (typeid(clonedEntity) == typeid(RS_Circle) &&
                !(static_cast<const RS_Circle&>(clonedEntity).getRadius() > 0.0)) return false;
            if (typeid(clonedEntity) == typeid(RS_Arc) &&
                !(static_cast<const RS_Arc&>(clonedEntity).getRadius() > 0.0)) return false;
            if (typeid(clonedEntity) == typeid(RS_Ellipse)) {
                const auto& d = static_cast<const RS_Ellipse&>(clonedEntity).getData();
                // Ellipse reflection reconstructs the major axis by adding and
                // subtracting the center; rounding can otherwise collapse it.
                if ((d.majorP.x == 0.0 && d.majorP.y == 0.0) || !(d.ratio > 0.0)) return false;
            }
        }
        return true;
    };
    if (!finiteStage()) return false;
    ScopedEntityUpdateState updateState(*clone);
    std::size_t visits = 0;
    if (parts.preAngle != 0.0 &&
        (!rotateExpansionLeaf(*clone, parts.preAngle, visits) || !finiteStage())) return false;
    visits = 0;
    if (!scaleExpansionLeaf(*clone, parts, visits) ||
        !finiteStage()) return false;
    if (parts.reversesOrientation) {
        clone->mirror(lcInsertTransformOrigin(), lcInsertTransformReflectionAxisPoint());
        if (!finiteStage()) return false;
    }
    visits = 0;
    if (!rotateExpansionLeaf(*clone, parts.angle, visits) || !finiteStage()) return false;
    clone->move({transform.tx, transform.ty});
    return finiteStage();
}

void swapInsertData(RS_InsertData& a, RS_InsertData& b) noexcept {
    static_assert(std::is_nothrow_swappable_v<RS_Vector>);
    static_assert(std::is_nothrow_copy_assignable_v<RS_Vector>);
    static_assert(noexcept(a.name.swap(b.name)));
    using std::swap;
    a.name.swap(b.name);
    swap(a.insertionPoint, b.insertionPoint);
    swap(a.scaleFactor, b.scaleFactor);
    swap(a.extrusion, b.extrusion);
    swap(a.angle, b.angle);
    swap(a.cols, b.cols);
    swap(a.rows, b.rows);
    swap(a.spacing, b.spacing);
    swap(a.blockSource, b.blockSource);
    swap(a.updateMode, b.updateMode);
}

// update the entity pen according to the blockPen
RS_Pen updatePen(RS_Pen pen, const RS_Pen& blockPen) {
    // color from block (free floating):
    if (pen.getColor() == RS_Color(RS2::FlagByBlock)) {
        pen.setColor(blockPen.getColor());
    }

    // line width from block (free floating):
    if (pen.getWidth() == RS2::WidthByBlock) {
        pen.setWidth(blockPen.getWidth());
    }

    // line type from block (free floating):
    if (pen.getLineType() == RS2::LineByBlock) {
        pen.setLineTypeFromPen(blockPen);
    }

    return pen;
}

enum class LC_InsertExpansionWorkKind {
    ExpandArrayCell,
    VisitBlock,
    ProcessEntity
};

// The stack models recursive INSERT expansion without consuming the C++ call
// stack.  A VisitBlock item resumes at one source entity at a time, keeping
// auxiliary memory proportional to nesting rather than block entity count.
struct LC_InsertExpansionWork {
    LC_InsertExpansionWorkKind kind = LC_InsertExpansionWorkKind::ExpandArrayCell;
    const RS_Block* block = nullptr;
    const RS_Entity* entity = nullptr;
    LC_InsertTransform transform;
    RS_Pen blockPen;
    RS_Layer* inheritedLayer = nullptr;
    bool inheritedVisibility = true;
    RS_InsertData insertData;
    int column = 0;
    int row = 0;
    std::size_t entityIndex = 0U;
};

}
RS_InsertData::RS_InsertData(const QString& _name,
							 RS_Vector _insertionPoint,
							 RS_Vector _scaleFactor,
							 double _angle,
							 int _cols, int _rows, RS_Vector _spacing,
							 RS_BlockList* _blockSource ,
							 RS2::UpdateMode _updateMode ):
	name(_name)
  ,insertionPoint(_insertionPoint)
  // LibreCAD is 2D, so callers routinely build the scale from a two component
  // RS_Vector, whose z defaults to 0. See usableScale().
  ,scaleFactor(usableScale(_scaleFactor))
  ,angle(_angle)
  ,cols(_cols)
  ,rows(_rows)
  ,spacing(_spacing)
  ,blockSource(_blockSource)
  ,updateMode(_updateMode){
}

double RS_InsertData::usableScale(const double factor) {
    return std::isfinite(factor) && factor != 0.0 ? factor : 1.0;
}

RS_Vector RS_InsertData::usableScale(const RS_Vector& scale) {
    RS_Vector result(usableScale(scale.x), usableScale(scale.y), usableScale(scale.z));
    result.valid = scale.valid;
    return result;
}

RS_InsertData::RS_InsertData(const RS_InsertData &other):
   name(other.name)
  ,insertionPoint(other.insertionPoint)
  ,scaleFactor(other.scaleFactor)
  ,extrusion(other.extrusion)
  ,angle(other.angle)
  ,cols(other.cols)
  ,rows(other.rows)
  ,spacing(other.spacing)
  ,blockSource(other.blockSource)
  ,updateMode(other.updateMode){
}

std::ostream& operator <<(std::ostream& os,
                          const RS_InsertData& d) {
    os << "(" << d.name.toLatin1().data() << ")";
    return os;
}

/**
 * @param parent The graphic this m_block belongs to.
 */
RS_Insert::RS_Insert(RS_EntityContainer* parent,
                     const RS_InsertData& d)
    : RS_EntityContainer(parent)
      , m_data(d) {
    if (m_data.updateMode != RS2::NoUpdate) {
        RS_Insert::update();
        //calculateBorders();
    }
}

RS_Entity* RS_Insert::clone() const{
	return new RS_Insert(*this);
}

RS_Insert::RS_Insert(const RS_Insert& other, bool copyChildren)
    : RS_EntityContainer(other, copyChildren), m_data(other.m_data),
      m_lastSourceEditStatus(other.m_lastSourceEditStatus) {}

bool RS_Insert::bindOwnedBlockSource(std::shared_ptr<RS_BlockList> source) {
    if (!source || !source->isOwner() || !source->find(m_data.name)) return false;
    m_data.blockSource = source.get();
    invalidateBlockCache();
    // Releasing a previous list may notify a listener that deletes this INSERT.
    setOwnedInsertBlockSource(std::move(source));
    return true;
}

std::unique_ptr<RS_Insert> RS_Insert::cloneWithoutCache() const {
    return std::unique_ptr<RS_Insert>(new RS_Insert(*this, false));
}

/**
 * Updates the entity buffer of this insert entity. This method
 * needs to be called whenever the block this insert is based on changes.
 */
void RS_Insert::calculateBorders() {
    RS_EntityContainer::calculateBorders();
    if (count() == 0) {
        m_minV = RS_Vector(false);
        m_maxV = RS_Vector(false);
    }
}

void RS_Insert::update() {
    update(RS_InsertExpansionBudget{});
}

bool RS_Insert::replaceDetachedDisabledCache(std::vector<std::unique_ptr<RS_Entity>>&& children) {
    if (getParent() != nullptr || m_updateEnabled || !isOwner()) return false;
    // No ancestor selection domain can observe an unpublished detached
    // candidate. Keep retired nested domains alive until bounds are complete.
    auto retired = replaceOwnedEntities(std::move(children), RetiredDocumentPolicy::Retire);
    calculateBorders();
    return true;
}

bool RS_Insert::tryRefresh() {
    if (!m_updateEnabled) return true;
    std::optional<OwnedReplacement> notification;
    try {
        RS_Block* block = getBlockForInsert();
        if (!block || isDeleted() || !isOwner()) return false;
        std::vector<std::unique_ptr<RS_Entity>> expanded;
        RS_Vector minimum(false), maximum(false);
        if (!prepareExpansion(m_data, *block, RS_InsertExpansionBudget{}, expanded,
                              &minimum, &maximum)) return false;
        notification.emplace(replaceOwnedEntities(std::move(expanded), RetiredDocumentPolicy::Retire));
        m_minV = minimum;
        m_maxV = maximum;
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
    notification->notify();
    return true;
}

void RS_Insert::update(const RS_InsertExpansionBudget& budget) {
    RS_DEBUG->print("RS_Insert::update");
    RS_DEBUG->print("RS_Insert::update: name: %s", m_data.name.toLatin1().data());
    if (!m_updateEnabled) {
        return;
    }
    RS_Block* blk = getBlockForInsert();
    if (blk == nullptr) {
        RS_DEBUG->print("RS_Insert::update: Block is nullptr");
        clear();
        calculateBorders();
        return;
    }
    if (isDeleted()) {
        RS_DEBUG->print("RS_Insert::update: Insert is in undo list");
        clear();
        calculateBorders();
        return;
    }
    std::vector<std::unique_ptr<RS_Entity>> expanded;
    const bool success = prepareExpansion(m_data, *blk, budget, expanded);
    // Ordinary refresh/import keeps its established empty-on-failure behavior.
    clear();
    if (!success) {
        RS_DEBUG->print(RS_Debug::D_ERROR,
                        "RS_Insert::update: expansion rejected without partial children");
        calculateBorders();
        return;
    }
    const bool oldAutoUpdateBorders = getAutoUpdateBorders();
    setAutoUpdateBorders(false);
    for (auto& entity : expanded) {
        entity->setParent(this);
        appendEntity(entity.release());
    }
    setAutoUpdateBorders(oldAutoUpdateBorders);
    calculateBorders();
    RS_DEBUG->print("RS_Insert::update: OK");
}

bool RS_Insert::prepareExpansion(const RS_InsertData& data, RS_Block& block,
                                 const RS_InsertExpansionBudget& budget,
                                 std::vector<std::unique_ptr<RS_Entity>>& expanded,
                                 RS_Vector* minimum, RS_Vector* maximum) {
    const bool fontLetterInsert = block.rtti() == RS2::EntityFontChar
                                  || data.blockSource != nullptr;
    RS_Pen expansionPen = fontLetterInsert ? getPen(false) : getPen(true);
    if (fontLetterInsert && !expansionPen.isValid() && m_parent != nullptr)
        expansionPen = m_parent->getPen(false);

    std::vector<const RS_Block*> activeBlocks;
    std::vector<LC_InsertExpansionWork> work;
    const auto arrayFitsBudget = [&budget](const RS_InsertData& data) {
        if (data.cols <= 0 || data.rows <= 0)
            return false;
        const auto columns = static_cast<std::size_t>(data.cols);
        const auto rows = static_cast<std::size_t>(data.rows);
        // Check before multiplication so an untrusted MINSERT grid cannot
        // overflow and bypass the traversal limit.
        return columns <= budget.maxArrayInstances / rows;
    };
    const auto appendLeaf = [&](const RS_Entity& source,
                                const LC_InsertTransform& transform,
                                const RS_Pen& blockPen,
                                RS_Layer* inheritedLayer,
                                bool inheritedVisibility) -> bool {
        if (expanded.size() >= budget.maxDerivedEntities)
            return false;
        LC_InsertTransformParts parts;
        const auto decompositionStatus = transform.decomposeForExpansion(parts);
        if (decompositionStatus != LC_InsertTransformDecompositionStatus::Ok) {
            RS_DEBUG->print(RS_Debug::D_ERROR,
                            "RS_Insert::update: derived transform rejected: %s",
                            lcInsertTransformDecompositionStatusName(decompositionStatus));
            return false;
        }
        if (!lcInsertPrimitiveTransformFinite(source, transform, parts)) return false;
        bool offsetFallback = false;
        if (!LC_OffsetCurveTransform::canCloneOwnedHatches(source)) return false;
        auto clone = cloneForTransform(source, parts, offsetFallback);
        if (clone)
            copyExpansionProperties(source, *clone);
        if (!clone) {
            RS_DEBUG->print(RS_Debug::D_ERROR,
                            "RS_Insert::update: unsupported derived entity transform");
            return false;
        }
        if (offsetFallback &&
            ((clone->rtti() != RS2::EntitySpline &&
              (std::abs(parts.scaleX) <= RS_TOLERANCE || std::abs(parts.scaleY) <= RS_TOLERANCE)) ||
             !finiteOffsetClone(*clone, &transform, &parts))) {
            RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::update: offset cache transform is not representable");
            return false;
        }
        if (!applyTransform(*clone, transform, parts)) return false;
        RS_Layer* layer = clone->getLayer();
        // Validate once and reuse -- layer can be a dangling pointer left
        // over from the block clone (see RS_Entity::validatedLayer), so this
        // check cannot be skipped or replaced with the cheap layerIsNamed().
        RS_Layer* validated = layer != nullptr ? this->validatedLayer(layer) : nullptr;
        if (validated != nullptr && layerIsNamed(validated, layerZeroName()))
            clone->setLayer(inheritedLayer);
        else if (layer != nullptr && validated == nullptr)
            clone->setLayer(nullptr);
        clone->setParent(this);
        clone->setVisible(hasEffectiveInsertVisibility(source, inheritedVisibility));
        clone->setPen(updatePen(clone->getPen(false), blockPen));
        if (data.updateMode != RS2::PreviewUpdate)
            clone->update();
        // Set the flag after the update so regenerated children draw in the insert's pass (#3013).
        clone->setSelectionFlag(getFlag(RS2::FlagSelected));
        if (offsetFallback && !finiteOffsetClone(*clone)) return false;
        expanded.push_back(std::move(clone));
        return true;
    };

    const auto queueArrayCell = [&](const RS_Block& sourceBlock,
                                    const RS_InsertData& data,
                                    const LC_InsertTransform& parentTransform,
                                    const RS_Pen& blockPen,
                                    RS_Layer* inheritedLayer,
                                    bool inheritedVisibility,
                                    int column, int row) {
        LC_InsertExpansionWork item;
        item.kind = LC_InsertExpansionWorkKind::ExpandArrayCell;
        item.block = &sourceBlock;
        item.transform = parentTransform;
        item.blockPen = blockPen;
        item.inheritedLayer = inheritedLayer;
        item.inheritedVisibility = inheritedVisibility;
        item.insertData = data;
        item.column = column;
        item.row = row;
        work.push_back(std::move(item));
    };

    std::size_t arrayInstances = 0U;
    bool success = budget.isValid() && arrayFitsBudget(data);
    if (success) {
        queueArrayCell(block, data, LC_InsertTransform{}, expansionPen, getLayer(),
                       isVisible(), 0, 0);
    }
    // Shared hatch-piece budget: every pattern-hatch clone of this expansion
    // reads it, caps its own generation by the remaining room, and after
    // generation charges its taken count. A tripped hatch becomes
    // HATCH_TOO_DENSE and is kept; the expansion itself never fails. The
    // scope is restored before this function returns.
    LC_HatchPieceBudget hatchPieces{budget.maxHatchPieces};
    LC_HatchDensity::ScopedSharedBudget hatchScope{hatchPieces};
    while (success && !work.empty()) {
        LC_InsertExpansionWork item = std::move(work.back());
        work.pop_back();

        switch (item.kind) {
        case LC_InsertExpansionWorkKind::ExpandArrayCell: {
            LC_InsertTransform child;
            if (item.block == nullptr || !arrayFitsBudget(item.insertData)
                || item.column < 0 || item.row < 0
                || item.column >= item.insertData.cols || item.row >= item.insertData.rows) {
                success = false;
                break;
            }
            if (arrayInstances >= budget.maxArrayInstances) {
                RS_DEBUG->print(RS_Debug::D_ERROR,
                                "RS_Insert::update: array instance limit exceeded");
                success = false;
                break;
            }
            ++arrayInstances;
            const LC_InsertTransformStatus transformStatus =
                LC_InsertTransform::fromInsert(item.insertData, item.block->getBasePoint(),
                                                item.column, item.row, child);
            if (transformStatus != LC_InsertTransformStatus::Ok) {
                RS_DEBUG->print(RS_Debug::D_ERROR,
                                "RS_Insert::update: transform rejected: %s",
                                lcInsertTransformStatusName(transformStatus));
                success = false;
                break;
            }

            int nextColumn = item.column;
            int nextRow = item.row + 1;
            if (nextRow >= item.insertData.rows) {
                nextRow = 0;
                ++nextColumn;
            }
            if (nextColumn < item.insertData.cols) {
                queueArrayCell(*item.block, item.insertData, item.transform,
                               item.blockPen, item.inheritedLayer,
                               item.inheritedVisibility, nextColumn, nextRow);
            }

            LC_InsertExpansionWork enterBlock;
            enterBlock.kind = LC_InsertExpansionWorkKind::VisitBlock;
            enterBlock.block = item.block;
            if (!LC_InsertTransform::compose(item.transform, child,
                                              enterBlock.transform)) {
                RS_DEBUG->print(RS_Debug::D_ERROR,
                                "RS_Insert::update: transform composition overflow");
                success = false;
                break;
            }
            enterBlock.blockPen = item.blockPen;
            enterBlock.inheritedLayer = item.inheritedLayer;
            enterBlock.inheritedVisibility = item.inheritedVisibility;
            work.push_back(std::move(enterBlock));
            break;
        }
        case LC_InsertExpansionWorkKind::VisitBlock: {
            if (item.block == nullptr) {
                success = false;
                break;
            }
            if (item.entityIndex == 0) {
                if (std::find(activeBlocks.cbegin(), activeBlocks.cend(), item.block)
                    != activeBlocks.cend()) {
                    RS_DEBUG->print(RS_Debug::D_ERROR,
                                    "RS_Insert::update: recursive block reference rejected");
                    success = false;
                    break;
                }
                if (activeBlocks.size() >= budget.maxNestingDepth) {
                    RS_DEBUG->print(RS_Debug::D_ERROR,
                                    "RS_Insert::update: nesting depth exceeds expansion limit");
                    success = false;
                    break;
                }
                activeBlocks.push_back(item.block);
            }
            const std::size_t entityCount = item.block->count();
            if (item.entityIndex >= entityCount) {
                if (activeBlocks.empty() || activeBlocks.back() != item.block) {
                    success = false;
                } else {
                    activeBlocks.pop_back();
                }
                break;
            }

            LC_InsertExpansionWork continueBlock = item;
            ++continueBlock.entityIndex;
            work.push_back(std::move(continueBlock));

            LC_InsertExpansionWork processEntity;
            processEntity.kind = LC_InsertExpansionWorkKind::ProcessEntity;
            if (item.entityIndex > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
                success = false;
                break;
            }
            processEntity.entity = item.block->entityAt(static_cast<int>(item.entityIndex));
            processEntity.transform = item.transform;
            processEntity.blockPen = item.blockPen;
            processEntity.inheritedLayer = item.inheritedLayer;
            processEntity.inheritedVisibility = item.inheritedVisibility;
            work.push_back(std::move(processEntity));
            break;
        }
        case LC_InsertExpansionWorkKind::ProcessEntity:
            if (item.entity == nullptr || item.entity->isDeleted())
                break;
            if (item.entity->rtti() != RS2::EntityInsert) {
                success = appendLeaf(*item.entity, item.transform, item.blockPen,
                                     item.inheritedLayer, item.inheritedVisibility);
                break;
            }

            {
                const auto& nested = static_cast<const RS_Insert&>(*item.entity);
                RS_Block* nestedBlock = nested.getBlockForInsert();
                const RS_InsertData nestedData = nested.getData();
                if (nestedBlock == nullptr || !arrayFitsBudget(nestedData)) {
                    success = false;
                    break;
                }
                RS_Layer* nestedLayer = nested.getLayer();
                // Validating member call (nestedLayer can be dangling, as in
                // appendLeaf above) -- kept explicit so it can't be mistaken
                // for the cheap free-function layerIsNamed().
                if (this->layerNameEquals(nestedLayer, layerZeroName()))
                    nestedLayer = item.inheritedLayer;
                const bool nestedVisibility =
                    hasEffectiveInsertVisibility(nested, item.inheritedVisibility)
                    && !nestedBlock->isFrozen();
                queueArrayCell(*nestedBlock, nestedData, item.transform,
                               updatePen(nested.getPen(false), item.blockPen), nestedLayer,
                               nestedVisibility, 0, 0);
            }
            break;
        }
    }

    // Match calculateBorders() before publication: only visible children
    // contribute, and visible child bounds are refreshed first. Keep this
    // potentially virtual work in the staging phase.
    if (success && minimum && maximum) {
        RS_Vector low(false), high(false);
        for (const auto& entity : expanded) {
            if (!entity->isVisible()) continue;
            entity->calculateBorders();
            if (entity->isContainer() && entity->count() == 0) continue;
            const RS_Vector childLow = entity->getMin(), childHigh = entity->getMax();
            if (!childLow.valid || !childHigh.valid) continue;
            low = RS_Vector::minimum(childLow, low);
            high = RS_Vector::maximum(childHigh, high);
        }
        if (!low.valid || !high.valid || low.x > high.x || low.y > high.y ||
            !std::isfinite(low.x) || !std::isfinite(low.y) ||
            !std::isfinite(high.x) || !std::isfinite(high.y)) {
            low = RS_Vector(false);
            high = RS_Vector(false);
        }
        *minimum = low;
        *maximum = high;
    }
    // The staged children used this insert as their layer/document context.
    // Detach them for atomic ownership transfer; on failure the vector owns
    // and destroys every partial result without publishing it.
    if (success) for (auto& entity : expanded) entity->setParent(nullptr);
    return success;
}

/**
 * @return Pointer to the m_block associated with this Insert or
 *   nullptr if the m_block couldn't be found. Blocks are requested
 *   from the blockSource if one was supplied and otherwise from
 *   the closest parent graphic.
 */
RS_Block* RS_Insert::getBlockForInsert() const{
    RS_BlockList* blkList = nullptr;

    if (!m_data.blockSource) {
        if (getGraphic()) {
            blkList = getGraphic()->getBlockList();
        }
    } else {
        blkList = m_data.blockSource;
    }

    if (blkList == nullptr) {
        invalidateBlockCache();
        return nullptr;
    }
    if (m_blockList == blkList && m_blockListGeneration == blkList->generation()) {
        return m_block;
    }
    m_block = blkList->find(m_data.name);
    m_blockList = blkList;
    m_blockListGeneration = blkList->generation();
    return m_block;
}

/**
 * Is this insert visible? (re-implementation from RS_Entity)
 *
 * @return true Only if the entity and the block and the layer it is on
 * are visible.
 * The Layer might also be nullptr. In that case the layer visibility
 * is ignored.
 * The Block might also be nullptr. In that case the block visibility
 * is ignored.
 */
bool RS_Insert::isVisible() const{
    RS_Block* blk = getBlockForInsert();
    if (blk != nullptr) {
        if (blk->isFrozen()) {
            return false;
        }
    }

    return RS_Entity::isVisible();
}

RS_VectorSolutions RS_Insert::getRefPoints() const{
    return RS_VectorSolutions{m_data.insertionPoint};
}

RS_Vector RS_Insert::doGetNearestRef(const RS_Vector& coord, double* dist) const {
    return getRefPoints().getClosest(coord, dist);
}

void RS_Insert::move(const RS_Vector& offset) {
    LC_InsertTransform edit;
    if (LC_InsertTransform::translation(offset, edit))
        applySourceEdit(edit, "move");
    else {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::InvalidEdit);
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::move: invalid transform");
    }
}

void RS_Insert::rotate(const RS_Vector& center, double angle) {
    LC_InsertTransform edit;
    if (LC_InsertTransform::rotation(center, angle, edit))
        applySourceEdit(edit, "rotate");
    else {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::InvalidEdit);
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::rotate: invalid transform");
    }
}

void RS_Insert::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    if (!angleVector.valid || !std::isfinite(angleVector.x)
        || !std::isfinite(angleVector.y)
        || (angleVector.x == LC_InsertTransform::Zero
            && angleVector.y == LC_InsertTransform::Zero)) {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::InvalidEdit);
        RS_DEBUG->print(RS_Debug::D_ERROR,
                        "RS_Insert::rotate: invalid angle vector");
        return;
    }
    rotate(center, angleVector.angle());
}

void RS_Insert::scale(const RS_Vector& center, const RS_Vector& factor) {
    LC_InsertTransform edit;
    if (LC_InsertTransform::scale(center, factor, edit))
        applySourceEdit(edit, "scale");
    else {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::InvalidEdit);
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::scale: invalid transform");
    }
}

void RS_Insert::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    LC_InsertTransform edit;
    if (LC_InsertTransform::reflection(axisPoint1, axisPoint2, edit))
        applySourceEdit(edit, "mirror");
    else {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::InvalidEdit);
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::mirror: invalid transform");
    }
}

void RS_Insert::applySourceEdit(const LC_InsertTransform& edit, const char* operation) {
    RS_InsertData transformed;
    const auto status = lcApplyInsertSourceEdit(m_data, edit, transformed);
    if (status != LC_InsertSourceEditStatus::Ok) {
        setLastSourceEditStatus(status);
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Insert::%s: source transform rejected: %s",
                        operation, lcInsertSourceEditStatusName(status));
        return;
    }
    // Disabled updates and missing/deleted block references retain their
    // established source-edit/empty-expansion semantics.
    RS_Block* block = m_updateEnabled ? getBlockForInsert() : nullptr;
    if (!m_updateEnabled || !block || isDeleted()) {
        swapInsertData(m_data, transformed);
        setLastSourceEditStatus(LC_InsertSourceEditStatus::Ok);
        update();
        return;
    }
    if (!isOwner()) {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::Unrepresentable);
        return;
    }
    std::optional<OwnedReplacement> notification;
    try {
        std::vector<std::unique_ptr<RS_Entity>> expanded;
        RS_Vector minimum(false), maximum(false);
        if (!prepareExpansion(transformed, *block, RS_InsertExpansionBudget{}, expanded,
                              &minimum, &maximum)) {
            setLastSourceEditStatus(LC_InsertSourceEditStatus::Unrepresentable);
            return;
        }
        notification.emplace(replaceOwnedEntities(std::move(expanded), RetiredDocumentPolicy::Retire));
        swapInsertData(m_data, transformed);
        m_minV = minimum;
        m_maxV = maximum;
        setLastSourceEditStatus(LC_InsertSourceEditStatus::Ok);
    } catch (const std::bad_alloc&) {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::Unrepresentable);
        return;
    } catch (const std::length_error&) {
        setLastSourceEditStatus(LC_InsertSourceEditStatus::Unrepresentable);
        return;
    }
    // Notifications are postcommit; exceptions from observers must not be
    // mistaken for a refused, unchanged source edit.
    notification->notify();
}

std::ostream& operator << (std::ostream& os, const RS_Insert& i) {
    os << " Insert: " << i.getData() << std::endl;
    return os;
}
