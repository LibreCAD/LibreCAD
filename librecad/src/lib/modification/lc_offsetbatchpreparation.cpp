/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_Modification's Offset: budgets, preview cache and the ordered batch preparation.
#include "../offset_worker/lc_offsetworkerclient.h"
#include "lc_curveoffsetengine.h"
#include "rs_modification.h"
#include "lc_offsetpreviewsnapshot.h"
#include "lc_offsetbatchpreparation.h"
#include <QCborValue>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>
#include <cstdint>
#include <new>
#include <stdexcept>
#include "lc_curveoffset.h"
#include "lc_ellipseoffsetgeometry.h"
#include "lc_hyperbola.h"
#include "lc_offsetcurve.h"
#include "rs_spline.h"
#include "rs_arc.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_polyline.h"

namespace {
// An entity its document lists itself: not a clone staged under the document's name, nor one deleted by an edit.
bool isListedInDocument(const RS_Entity& entity) {
    const RS_EntityContainer* parent = entity.getParent();
    return parent && parent->isDocument() && !entity.isDeleted() && parent->findEntityIndex(&entity) >= 0;
}

void copyOffsetAttributes(RS_Entity& entity, const RS_Entity& source) {
    entity.RS_Entity::operator=(source);
    entity.setLayer(source.getLayer(false));
    entity.clearDwgProvenance(RS_Entity::Identity);
    entity.setLineage(RS_Entity::newLineage());
    entity.setOwnerLineage(0);
    entity.delFlag(RS2::FlagHatchChild);
    entity.calculateBorders();
}

// Run once on the complete, owned series. Worker Produce carries ordinary
// caches; only the joined batch has both those caches and the frozen source.
// Reserve all unconverted siblings before expanding a one-leaf line.
void adoptTypedCopies(const RS_Entity& source, const LC_OffsetSourceGeometry* snapshot, const double distance,
                      const std::size_t deepLimit, std::vector<std::unique_ptr<RS_Entity>>& roots,
                      LC_OffsetSourceOutcome& result) {
    if (!result.resolvedSide) return;
    for (auto& root : roots) copyOffsetAttributes(*root, source);
    const bool listed = isListedInDocument(source);
    const double step = *result.resolvedSide == LC_CurveOffsetSide::Left ? std::abs(distance) : -std::abs(distance);
    std::size_t first = 0;
    int ordinal = 0;
    for (const auto count : result.copyOutputCounts) {
        auto& cache = roots[first];
        first += count;
        ++ordinal;
        const auto kept = [&](LC_OffsetPlainReason reason) {
            result.keptPlain.push_back({ordinal, reason, std::nullopt});
            ++result.copiesKeptPlain;
        };
        if (!listed) { kept(LC_OffsetPlainReason::NotTopLevel); continue; }
        if (count != 1) { kept(LC_OffsetPlainReason::SeveralPieces); continue; }
        if (!snapshot) { kept(LC_OffsetPlainReason::NotCacheRepresentable); continue; }
        const auto before = measureOffsetOutput({cache.get()}, deepLimit);
        if (before.status != LC_OffsetTreeStatus::Ok || before.deepEntities > result.usage.deepEntities)
            throw std::logic_error("Invalid offset copy usage");
        const auto others = result.usage.deepEntities - before.deepEntities;
        const double d = ordinal * step;
        const double tolerance = LC_CurveOffset::toleranceFor(source, std::abs(d),
                                                              LC_CurveOffset::relativeOffsetTolerance(source));
        ++result.adoptionAttempts;
        auto native = LC_OffsetCurve::adoptTrimmed(*cache, *snapshot, d, tolerance);
        if (!native) { kept(LC_OffsetPlainReason::NotCacheRepresentable); continue; }
        const auto cost = measureOffsetOutput({native.get()}, deepLimit - others);
        if (cost.status != LC_OffsetTreeStatus::Ok) { kept(LC_OffsetPlainReason::OutputBudget); continue; }
        result.usage.deepEntities = others + cost.deepEntities;
        cache = std::move(native);
    }
}
} // namespace

bool LC_OffsetBatchOutcome::anySourceSucceeded() const {
    return std::any_of(sources.begin(), sources.end(),
                       [](const LC_OffsetSourceOutcome& source) { return source.succeeded(); });
}

double LC_OffsetBatchPreparation::pickTolerance(double extent, const RS_Vector& point) {
    // Translation affects floating-point precision, not the size of the entity.
    const double roundoff = 64.0 * std::numeric_limits<double>::epsilon() * point.magnitude();
    return std::max(1e-9 * std::max(1.0, extent), roundoff);
}

namespace {
/** How near @p p may be to @p e and lie on it, to rounding: no drawing tolerance. */
double onEntityTolerance(const RS_Entity& e, const RS_Vector& p) {
    const RS_Vector lo = e.getMin();
    const RS_Vector hi = e.getMax();
    const double extent = lo.valid && hi.valid ? lo.distanceTo(hi) : 0.0;
    return LC_OffsetBatchPreparation::pickTolerance(extent, p);
}

/**
 * How far from its curve a point @p p on @p source can be and still be on it
 * as the user sees it: an RS_Spline is drawn with chords within a thousandth
 * of its control points' extent (RS_Spline::fillDisplayPoints()), so a point
 * snapped onto its drawing lies that near the curve and gives no side the
 * user chose. An ellipse is drawn by the painter's own ellipse calls, exactly:
 * a point near it is on it only to rounding.
 */
double drawnCurveTolerance(const RS_Entity& source, const RS_Vector& p) {
    if (source.rtti() == RS2::EntityEllipse) {
        return onEntityTolerance(source, p);
    }
    RS_Vector lo = source.getMin();
    RS_Vector hi = source.getMax();
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) {
        for (const RS_Vector& p : spline->getData().controlPoints) {
            lo = RS_Vector::minimum(lo, p);
            hi = RS_Vector::maximum(hi, p);
        }
    }
    return (lo.valid && hi.valid) ? 1e-3 * lo.distanceTo(hi) : 0.0;
}

/**
 * Selected segments of polylines, grouped: each run of consecutive selected
 * segments of one polyline, in the polyline's order and, on a closed one,
 * across its seam. A run is offset as one chain, as its polyline would be,
 * so that its segments stay joined; a lone segment is offset on its own.
 */
struct LC_SegmentRun {
    bool invalidSource = false;
    /** The chain for a valid run of two or more segments. */
    std::unique_ptr<RS_Entity> chain;
};

/** The polyline that holds @p e as one of its segments, or null. */
RS_Polyline* holdingPolyline(const RS_Entity* e) {
    RS_EntityContainer* parent = e != nullptr ? e->getParent() : nullptr;
    return (parent != nullptr && parent->rtti() == RS2::EntityPolyline) ? static_cast<RS_Polyline*>(parent) : nullptr;
}

/** Whether @p a and @p b are the same point, to the tolerance a polyline's vertices meet to. */
bool meet(const RS_Vector& a, const RS_Vector& b) {
    return a.distanceTo(b) <= RS_TOLERANCE * std::max(1.0, a.magnitude());
}

/** Whether segment @p next shares an end with segment @p previous. */
bool touches(const RS_Entity* previous, const RS_Entity* next) {
    for (const RS_Vector& p : {previous->getStartpoint(), previous->getEndpoint()}) {
        if (meet(p, next->getStartpoint()) || meet(p, next->getEndpoint())) {
            return true;
        }
    }
    return false;
}

/**
 * Whether a polyline offsets @p segment with the others: a line or an arc.
 * RS_Polyline::offset() leaves an elliptic segment where it is, so one is
 * offset on its own.
 */
bool chainable(const RS_Entity* segment) {
    return segment->rtti() == RS2::EntityLine || segment->rtti() == RS2::EntityArc;
}

/** A copy of @p e that is neither selected nor highlighted, nor are its children. */
RS_Entity* plainCopy(const RS_Entity& e) {
    RS_Entity* copy = e.clone();
    copy->setSelectionFlag(false);
    copy->setHighlighted(false);
    if (copy->isContainer()) {
        for (RS_Entity* child : *static_cast<RS_EntityContainer*>(copy)) {
            child->setSelectionFlag(false);
            child->setHighlighted(false);
        }
    }
    return copy;
}

/**
 * An open polyline through copies of @p segments, in order, with the layer
 * and pen of @p polyline; a segment stored the other way round is turned.
 */
std::unique_ptr<RS_Entity> chainThrough(const RS_Polyline& polyline, const std::vector<RS_Entity*>& segments) {
    auto chain = std::make_unique<RS_Polyline>(polyline.getParent());
    chain->setLayer(polyline.getLayer(false));
    chain->setPen(polyline.getPen(false));
    RS_Entity* previous = nullptr;
    for (size_t i = 0; i < segments.size(); ++i) {
        RS_Entity* piece = plainCopy(*segments[i]);
        bool turned = false;
        if (previous != nullptr) {
            turned = !meet(previous->getEndpoint(), piece->getStartpoint()) &&
                     meet(previous->getEndpoint(), piece->getEndpoint());
        }
        else if (i + 1 < segments.size()) {
            // the first turns when it starts, rather than ends, where the second one is
            const RS_Entity* next = segments[i + 1];
            const auto atNext = [next](const RS_Vector& p) {
                return meet(p, next->getStartpoint()) || meet(p, next->getEndpoint());
            };
            turned = !atNext(piece->getEndpoint()) && atNext(piece->getStartpoint());
        }
        if (turned) {
            piece->revertDirection();
        }
        piece->setParent(chain.get());
        chain->RS_EntityContainer::addEntity(piece);
        previous = piece;
    }
    chain->setStartpoint(chain->firstEntity()->getStartpoint());
    chain->setEndpoint(previous->getEndpoint());
    chain->calculateBorders();
    return chain;
}

// Check before copying a segment, queuing a raw ellipse or falling back to
// a primitive offset. Those paths can lose the source's projection markers.
bool invalidPrimitive(const RS_Entity* source, bool polylineMember) {
    using LC_OffsetSourceDetail::finite;
    if (!polylineMember && !chainable(source)) {
        if (source->rtti() != RS2::EntityCircle && source->rtti() != RS2::EntityEllipse) return false;
        const auto geometry = LC_OffsetSourceGeometry::capture(*source);
        return !geometry || !LC_OffsetWorkerRequest::Values::isSourceGeometryEncodable(*geometry);
    }
    if (LC_OffsetSourceDetail::hasUnsupportedProjectionProvenance(*source)) return true;
    if (const auto* arc = dynamic_cast<const RS_Arc*>(source)) {
        const auto& d = arc->getData();
        // Full-turn DXF arcs can use the standalone primitive fallback. The
        // typed worker and polyline segments require distinct endpoints.
        const bool fullTurn = !polylineMember && d.angularLength == 360. &&
            std::abs(std::abs(d.angle2 - d.angle1) - 2 * M_PI) <= RS_TOLERANCE_ANGLE &&
            std::isfinite(d.radius) && d.radius > RS_TOLERANCE;
        return (!d.isValid() && !fullTurn) || !finite(d.center) || !std::isfinite(d.startAngleDegrees) ||
               !std::isfinite(d.otherAngleDegrees) || !std::isfinite(d.angularLength);
    }
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(source))
        return !finite(ellipse->getCenter()) || !finite(ellipse->getMajorP());
    // Keep the dedicated zero-length diagnostic for coincident endpoints.
    return source->rtti() == RS2::EntityLine &&
           (!finite(source->getStartpoint()) || !finite(source->getEndpoint()));
}

/**
 * The runs of the selected segments among @p sources, by the segments they
 * hold. A polyline that is itself among the sources takes its segments with
 * it, so they are not offset twice. A deleted segment, or a gap between two
 * segments, ends a run; an elliptic segment is a run of its own.
 */
std::vector<std::unique_ptr<LC_SegmentRun>> segmentRuns(const QList<RS_Entity*>& sources,
                                                        std::unordered_map<const RS_Entity*, LC_SegmentRun*>& runOf) {
    std::unordered_set<const RS_Entity*> selected{sources.cbegin(), sources.cend()};
    std::vector<RS_Polyline*> polylines;
    std::unordered_set<const RS_Polyline*> known;
    for (const RS_Entity* e : sources) {
        RS_Polyline* polyline = holdingPolyline(e);
        if (polyline != nullptr && selected.count(polyline) == 0 && known.insert(polyline).second) {
            polylines.push_back(polyline);
        }
    }
    std::vector<std::unique_ptr<LC_SegmentRun>> runs;
    for (RS_Polyline* polyline : polylines) {
        std::vector<RS_Entity*> segments;
        for (RS_Entity* segment : *polyline) {
            segments.push_back(segment);
        }
        const size_t n = segments.size();
        std::vector<bool> chosen(n);
        size_t count = 0;
        for (size_t i = 0; i < n; ++i) {
            chosen[i] = selected.count(segments[i]) != 0 && !segments[i]->isDeleted();
            count += chosen[i] ? 1 : 0;
        }
        if (count == 0) {
            continue;
        }
        // whether a run through segment a goes on into segment b
        const auto continues = [&](const size_t a, const size_t b) {
            return chosen[a] && chosen[b] && chainable(segments[a]) && chainable(segments[b]) &&
                   touches(segments[a], segments[b]);
        };
        // on a closed polyline, start where a run cannot come in from the
        // segment before, so that a run across the seam is one run
        size_t first = 0;
        if (polyline->isClosed()) {
            for (size_t i = 0; i < n; ++i) {
                if (!continues((i + n - 1) % n, i)) {
                    first = i;
                    break;
                }
            }
        }
        std::vector<std::vector<RS_Entity*>> found;
        for (size_t step = 0; step < n; ++step) {
            const size_t i = (first + step) % n;
            if (!chosen[i]) {
                continue;
            }
            if (step == 0 || !continues((i + n - 1) % n, i)) {
                found.emplace_back();
            }
            found.back().push_back(segments[i]);
        }
        // A partial chain loses the parent's XData.
        const bool projected = LC_OffsetSourceDetail::hasUnsupportedProjectionProvenance(*polyline);
        const auto invalidMember = [](const RS_Entity* member) { return invalidPrimitive(member, true); };
        for (const auto& members : found) {
            auto run = std::make_unique<LC_SegmentRun>();
            if (projected || std::any_of(members.begin(), members.end(), invalidMember)) {
                run->invalidSource = true;
            }
            else if (members.size() == n && n > 1) {
                run->chain.reset(plainCopy(*polyline)); // every segment: the polyline, closed if it is
                run->chain->setParent(polyline->getParent());
            }
            else if (members.size() > 1) {
                run->chain = chainThrough(*polyline, members);
            }
            for (const RS_Entity* member : members) {
                runOf[member] = run.get();
            }
            runs.push_back(std::move(run));
        }
    }
    return runs;
}

/** total += more, unless a count would overflow. */
bool addUsage(LC_OffsetOutputUsage& total, const LC_OffsetOutputUsage& more) {
    constexpr std::size_t max = std::numeric_limits<std::size_t>::max();
    if (more.cubicPieces > max - total.cubicPieces || more.outputEntities > max - total.outputEntities ||
        more.deepEntities > max - total.deepEntities) {
        return false;
    }
    total.cubicPieces += more.cubicPieces;
    total.outputEntities += more.outputEntities;
    total.deepEntities += more.deepEntities;
    return true;
}

/** What is left of @p budget after @p used; a field exhausted to zero makes it invalid. */
LC_OffsetSourceBudget remainingBudget(const LC_OffsetSourceBudget& budget, const LC_OffsetOutputUsage& used) {
    auto left = [](const std::size_t cap, const std::size_t spent) { return cap > spent ? cap - spent : 0; };
    return {left(budget.maxCubicPieces, used.cubicPieces), left(budget.maxOutputEntities, used.outputEntities),
            left(budget.maxDeepEntities, used.deepEntities)};
}

bool withinBudget(const LC_OffsetOutputUsage& used, const LC_OffsetSourceBudget& budget) {
    return used.cubicPieces <= budget.maxCubicPieces && used.outputEntities <= budget.maxOutputEntities &&
           used.deepEntities <= budget.maxDeepEntities;
}

LC_OffsetSourceStatus engineFailure(const LC_CurveOffsetStatus status) {
    return status == LC_CurveOffsetStatus::LimitExceeded ? LC_OffsetSourceStatus::LimitExceeded
                                                         : LC_OffsetSourceStatus::OffsetFailed;
}

/** Every field of @p a at most that of @p b. */
bool noLargerThan(const LC_OffsetSourceBudget& a, const LC_OffsetSourceBudget& b) {
    return a.maxCubicPieces <= b.maxCubicPieces && a.maxOutputEntities <= b.maxOutputEntities &&
           a.maxDeepEntities <= b.maxDeepEntities;
}

/** Whether @p polyline holds an elliptic segment, as a non-uniform scale makes. */
bool hasEllipticSegment(const RS_Polyline& polyline) {
    return std::any_of(polyline.begin(), polyline.end(),
                       [](const RS_Entity* child) { return child != nullptr && child->rtti() == RS2::EntityEllipse; });
}

// Freeze the chain, not its first selected member. A segment run is temporary
// and can disappear as soon as advance() yields to the worker.
std::unique_ptr<RS_Entity> ordinaryTarget(const RS_OffsetData& data, const RS_Entity& source,
                                     std::optional<LC_OffsetSourceGeometry>& geometry,
                                     LC_OffsetSourceOutcome& result) {
    result.status = LC_OffsetSourceStatus::OffsetFailed;
    const bool area = data.mode == LC_OffsetMode::Area;
    if ((area && data.fillRule != LC_CurveFillRule::NonZero && data.fillRule != LC_CurveFillRule::EvenOdd) ||
        (!area && (data.mode != LC_OffsetMode::Curve ||
                   (data.join != LC_OffsetJoin::Miter && data.join != LC_OffsetJoin::Round)))) {
        result.engineStatus = LC_CurveOffsetStatus::InvalidRequest;
        return {};
    }
    const auto* path = dynamic_cast<const RS_Polyline*>(&source);
    if (path && path->size() > LC_OffsetSourceDetail::MaximumSourceItems) {
        result.status = LC_OffsetSourceStatus::LimitExceeded;
        result.engineStatus = LC_CurveOffsetStatus::LimitExceeded;
        return {};
    }
    if (path && hasEllipticSegment(*path)) {
        result.detail = LC_OffsetFailureDetail::EllipticSegments;
        return {};
    }
    // An editable offset's display spline isn't a source outline.
    if (dynamic_cast<const LC_OffsetCurve*>(&source)) {
        result.detail = LC_OffsetFailureDetail::RequiresClosedOutline;
        return {};
    }
    geometry = path ? LC_OffsetSourceGeometry::captureOrdered(*path)
                    : LC_OffsetSourceGeometry::captureForGeneration(source);
    if (area && geometry && !geometry->supportsArea()) {
        result.detail = LC_OffsetFailureDetail::RequiresClosedOutline;
        return {};
    }
    auto target = geometry ? (area ? geometry->makeGenerationEntity() : geometry->makeEntity()) : nullptr;
    if (!target) {
        result.engineStatus = LC_CurveOffsetStatus::InvalidSource;
        return {};
    }
    namespace Values = LC_OffsetWorkerRequest::Values;
    if (path ? !Values::fitsPolylineRequest(*geometry, target->getMin().valid, target->getMax().valid,
                                            data.sideFallback.valid)
             : !Values::isSourceGeometryEncodable(*geometry)) {
        result.status = LC_OffsetSourceStatus::LimitExceeded;
        result.engineStatus = LC_CurveOffsetStatus::LimitExceeded;
        return {};
    }
    target->setPen(source.getPen(false));
    target->setLayer(source.getLayer(false));
    return target;
}

/**
 * Whether @p p lies on @p e, to rounding: on a line's infinite line, on a
 * circle's or an arc's circle. Such a point
 * gives no side. Only the types offset without the curve-offset engine,
 * which judges its own sources, are known here.
 */
bool sideIsAmbiguous(const RS_Entity& e, const RS_Vector& p) {
    if (!p.valid) {
        return true;
    }
    const double onIt = onEntityTolerance(e, p);
    switch (e.rtti()) {
        case RS2::EntityLine: {
            const RS_Vector a = e.getStartpoint();
            const RS_Vector along = e.getEndpoint() - a;
            const RS_Vector off = p - a;
            const double length = std::hypot(along.x, along.y);
            return length > 0.0 ? std::abs(along.x * off.y - along.y * off.x) / length <= onIt
                                : p.distanceTo(a) <= onIt;
        }
        case RS2::EntityCircle:
        case RS2::EntityArc:
            return std::abs(p.distanceTo(e.getCenter()) - e.getRadius()) <= onIt;
        default:
            return false;
    }
}
} // namespace

LC_OffsetBatchLimits LC_OffsetBatchLimits::preview() {
    LC_OffsetBatchLimits limits;
    limits.perSource = {kDefaultOffsetCubicPiecesPerSource / 8, kDefaultOffsetOutputEntitiesPerSource / 8,
                        kDefaultOffsetDeepEntitiesPerSource / 8};
    limits.maxDeepEntitiesPerRequest = kDefaultOffsetDeepEntitiesPerRequest / 8;
    limits.maxSamples = LC_CurveOffset::kDefaultMaxSamples / 8;
    limits.maxIntersectionPairs = LC_CurveOffset::kDefaultMaxIntersectionPairs / 8;
    return limits;
}

struct LC_OffsetPreviewCache::Entry {
    LC_OffsetSourceBudget budget;
    LC_CurveOffsetStatus status;
    LC_OffsetOutputUsage usage;
    LC_OffsetValidationLevel validationLevel;
    double maxObservedError;
    std::vector<std::unique_ptr<RS_Entity>> entities;
};

bool LC_OffsetPreviewSnapshot::admitted() const noexcept {
    if (revision >= std::uint64_t(std::numeric_limits<qint64>::max()) ||
        otherEntries > maximumEntries || entries.size() > maximumEntries - otherEntries) return false;
    const auto hard = makeDefaultOffsetSourceBudget();
    std::size_t values = 8;
    auto take = [&](std::size_t n) {
        if (n > maximumValues - values) return false;
        values += n; return true;
    };
    const auto point = [](const RS_Vector& p) { return LC_EllipseOffsetGeometry::isFinite2D(p); };
    std::optional<std::pair<int, double>> previous;
    for (const auto& e : entries) {
        if ((e.side != LC_CurveOffsetSide::Left && e.side != LC_CurveOffsetSide::Right) ||
            !std::isfinite(e.magnitude) || e.magnitude <= 0 || !take(20) ||
            !noLargerThan(e.budget, hard) || !withinBudget(e.usage, e.budget) ||
            int(e.status) < int(LC_CurveOffsetStatus::Ok) || int(e.status) > int(LC_CurveOffsetStatus::LimitExceeded) ||
            int(e.validation) < 0 || int(e.validation) > int(LC_OffsetValidationLevel::IntervalCertified) ||
            (e.observedError && (!std::isfinite(*e.observedError) || *e.observedError < 0))) return false;
        const auto key = std::make_pair(int(e.side), e.magnitude);
        if (previous && !(*previous < key)) return false;
        previous = key;
        if (e.geometry.size() > e.budget.maxOutputEntities ||
            (e.status == LC_CurveOffsetStatus::Ok ? e.geometry.size() != e.usage.outputEntities : !e.geometry.empty()))
            return false;
        for (const auto& value : e.geometry) {
            if (const auto* line = std::get_if<RS_LineData>(&value)) {
                if (!point(line->startpoint) || !point(line->endpoint) || !take(13)) return false;
            } else {
                const auto& d = std::get<RS_SplineData>(value);
                const auto controls = d.controlPoints.size();
                if ((d.degree != 1 && d.degree != 3) || controls < d.degree + 1 || controls > 16384 ||
                    (controls - 1) % d.degree || d.type != RS_SplineData::SplineType::ClampedOpen ||
                    d.savedOpenType != d.type || !d.fitPoints.empty() || !d.savedOpenKnots.empty() ||
                    d.weights.size() != controls || d.knotslist.size() != controls + d.degree + 1 ||
                    d.knotslist.size() > 32768 || !take(13 + 6 * controls + d.knotslist.size())) return false;
                for (const auto& p : d.controlPoints) if (!point(p)) return false;
                for (double w : d.weights) if (w != 1) return false;
                std::size_t index = 0;
                double last = 0;
                const auto spans = (controls - 1) / d.degree;
                if (spans > e.budget.maxCubicPieces) return false;
                for (std::size_t k = 0; k <= spans; ++k) {
                    const double knot = d.knotslist[index];
                    if (!std::isfinite(knot) || (k && !(last < knot))) return false;
                    const auto repeats = k == 0 || k == spans ? d.degree + 1 : d.degree;
                    for (std::size_t j = 0; j < repeats; ++j) if (d.knotslist[index++] != knot) return false;
                    last = knot;
                }
                const auto display = RS_Spline::displayEntityUpperBound(d);
                if (!display || *display > e.budget.maxDeepEntities) return false;
            }
        }
    }
    return true;
}

LC_OffsetPreviewCache::LC_OffsetPreviewCache() = default;
LC_OffsetPreviewCache::~LC_OffsetPreviewCache() = default;

bool LC_OffsetPreviewCache::find(const RS_Entity* source, const LC_CurveOffsetSide side, const double magnitude,
                                 const LC_OffsetSourceBudget& budget, LC_CurveOffsetMaterializationResult& out) const {
    const auto it = m_entries.find({source, static_cast<int>(side), magnitude});
    if (it == m_entries.end()) {
        return false;
    }
    const Entry& entry = *it->second;
    bool reusable = true; // a refusal on the geometry holds under any budget
    if (entry.status == LC_CurveOffsetStatus::Ok) {
        reusable = withinBudget(entry.usage, budget);
    }
    else if (entry.status == LC_CurveOffsetStatus::LimitExceeded) {
        reusable = noLargerThan(budget, entry.budget);
    }
    if (!reusable) {
        return false;
    }
    out = LC_CurveOffsetMaterializationResult{};
    out.status = entry.status;
    out.usage = entry.usage;
    out.validationLevel = entry.validationLevel;
    out.maxObservedError = entry.maxObservedError;
    for (const std::unique_ptr<RS_Entity>& entity : entry.entities) {
        out.entities.emplace_back(entity->clone());
    }
    return true;
}

void LC_OffsetPreviewCache::keep(const RS_Entity* source, const LC_CurveOffsetSide side, const double magnitude,
                                 const LC_OffsetSourceBudget& budget, const LC_CurveOffsetMaterializationResult& result) {
    if (m_revision >= std::uint64_t(std::numeric_limits<qint64>::max()) - 1)
        throw std::overflow_error("Offset preview cache revision exhausted");
    auto entry = std::make_unique<Entry>(
        Entry{budget, result.status, result.usage, result.validationLevel, result.maxObservedError, {}});
    for (const std::unique_ptr<RS_Entity>& entity : result.entities) {
        entry->entities.emplace_back(entity->clone());
    }
    // Allocate the map node before clearing/overwriting existing state.
    decltype(m_entries) staged;
    const auto key = std::make_tuple(source, static_cast<int>(side), magnitude);
    staged.emplace(key, std::move(entry));
    if (m_entries.size() + m_otherEntries >= LC_OffsetPreviewSnapshot::maximumEntries) {
        m_entries.clear(); m_otherEntries = 0; m_cleared = true;
    }
    m_entries.erase(key);
    m_entries.insert(staged.extract(staged.begin()));
    ++m_revision;
}

void LC_OffsetPreviewCache::clear() {
    if (m_revision >= std::uint64_t(std::numeric_limits<qint64>::max()) - 1)
        throw std::overflow_error("Offset preview cache revision exhausted");
    m_entries.clear(); m_otherEntries = 0; m_cleared = true; ++m_revision;
}

std::unique_ptr<LC_OffsetPreviewSnapshot> LC_OffsetPreviewCache::snapshot(const RS_Entity* source) const {
    auto out = std::make_unique<LC_OffsetPreviewSnapshot>();
    out->revision = m_revision; out->cleared = m_cleared; out->otherEntries = m_otherEntries;
    std::size_t values = 8;
    const auto take = [&](std::size_t n) {
        if (n > LC_OffsetPreviewSnapshot::maximumValues - values) return false;
        values += n; return true;
    };
    for (const auto& item : m_entries) {
        if (std::get<0>(item.first) != source) { ++out->otherEntries; continue; }
        const auto& entry = *item.second;
        if (!take(20)) return {};
        LC_OffsetPreviewSnapshot::Entry value;
        value.side = LC_CurveOffsetSide(std::get<1>(item.first)); value.magnitude = std::get<2>(item.first);
        value.budget = entry.budget; value.status = entry.status; value.usage = entry.usage;
        value.validation = entry.validationLevel;
        if (!std::isnan(entry.maxObservedError)) value.observedError = entry.maxObservedError;
        for (const auto& entity : entry.entities) {
            if (entity->rtti() == RS2::EntityLine) {
                if (!take(13)) return {};
                value.geometry.emplace_back(static_cast<const RS_Line&>(*entity).getData());
            } else if (entity->rtti() == RS2::EntitySpline) {
                const auto& d = static_cast<const RS_Spline&>(*entity).getData();
                if (d.controlPoints.size() > 16384 || d.knotslist.size() > 32768 ||
                    d.weights.size() != d.controlPoints.size() || !d.fitPoints.empty() || !d.savedOpenKnots.empty() ||
                    !take(13 + 6 * d.controlPoints.size() + d.knotslist.size())) return {};
                value.geometry.emplace_back(d);
            } else return {}; // Never transport an editable native cache as authority.
        }
        out->entries.push_back(std::move(value));
    }
    return out->admitted() ? std::move(out) : nullptr;
}

bool LC_OffsetPreviewCache::restore(const RS_Entity* source, const LC_OffsetPreviewSnapshot& snapshot) {
    if (!snapshot.admitted()) return false;
    LC_OffsetPreviewCache staged;
    for (const auto& value : snapshot.entries) {
        auto entry = std::make_unique<Entry>(Entry{value.budget, value.status, value.usage,
            value.validation, value.observedError.value_or(std::numeric_limits<double>::quiet_NaN()), {}});
        for (const auto& geometry : value.geometry) {
            if (const auto* line = std::get_if<RS_LineData>(&geometry))
                entry->entities.push_back(std::make_unique<RS_Line>(nullptr, *line));
            else {
                const auto& data = std::get<RS_SplineData>(geometry);
                auto spline = std::make_unique<RS_Spline>(nullptr, data);
                if (!spline->validate() || RS_Spline::geometryFingerprint(data) !=
                    RS_Spline::geometryFingerprint(spline->getData())) return false;
                entry->entities.push_back(std::move(spline));
            }
        }
        staged.m_entries.emplace(std::make_tuple(source, int(value.side), value.magnitude), std::move(entry));
    }
    m_entries.swap(staged.m_entries); m_otherEntries = snapshot.otherEntries;
    m_revision = snapshot.revision; m_cleared = false;
    return true;
}

bool LC_OffsetPreviewCache::merge(const RS_Entity* source, const LC_OffsetPreviewSnapshot& before,
    const LC_OffsetPreviewSnapshot& after) {
    if (m_otherEntries || before.revision != m_revision || !before.admitted() || !after.admitted() ||
        after.revision < before.revision || after.revision - before.revision > RS_OffsetData::kMaximumOffsetCopies ||
        after.otherEntries != (after.cleared ? 0 : before.otherEntries)) return false;
    LC_OffsetPreviewCache staged;
    if (!staged.restore(source, after)) return false;
    if (!after.cleared) {
        std::size_t other = 0;
        for (const auto& item : m_entries) if (std::get<0>(item.first) != source) {
            staged.m_entries.emplace(item.first, nullptr); ++other;
        }
        if (other != before.otherEntries) return false;
        for (auto& item : m_entries) if (std::get<0>(item.first) != source)
            staged.m_entries.find(item.first)->second = std::move(item.second);
    }
    m_entries.swap(staged.m_entries); m_revision = after.revision;
    m_cleared |= after.cleared;
    return true;
}

/**
 * Offset all selected entities with the given mouse position and distance
 *
 *@Author: Dongxu Li
 */
bool RS_Modification::offset(const RS_OffsetData& data, const QList<RS_Entity*>& entitiesList, const bool forPreviewOnly,
                             LC_DocumentModificationBatch& ctx) {
    return offsetWithOutcome(data, entitiesList, forPreviewOnly, LC_OffsetBatchLimits{}, ctx).anySourceSucceeded();
}

LC_OffsetSourceStatus RS_Modification::prepareOffsetSource(const RS_OffsetData& data, RS_Entity& e,
    const bool forPreviewOnly, const LC_OffsetBatchLimits& limits, const std::size_t requestDeepLeft,
    const LC_OffsetSourceContext sourceContext, std::vector<std::unique_ptr<RS_Entity>>& roots,
    LC_OffsetSourceOutcome& result, LC_OffsetPreviewCache* const cache) {
    const int numberOfCopies = data.obtainNumberOfCopies();
    result.copiesRequested = numberOfCopies;
    const auto discard = [&]() noexcept {
        roots.clear(); result.copiesMade = result.copiesKeptPlain = 0;
        result.copyOutputCounts.clear(); result.keptPlain.clear(); result.usage = {};
    };
    try {
        const auto status = prepareOffsetSourceImpl(data, e, forPreviewOnly, limits, requestDeepLeft, roots, result,
            cache, &sourceContext, numberOfCopies);
        if (status != LC_OffsetSourceStatus::Succeeded) discard();
        return status;
    } catch (...) {
        discard();
        throw;
    }
}

LC_OffsetSourceStatus RS_Modification::prepareOffsetSourceImpl(const RS_OffsetData& data, RS_Entity& source,
    const bool forPreviewOnly, const LC_OffsetBatchLimits& limits, const std::size_t requestDeepLeft,
    std::vector<std::unique_ptr<RS_Entity>>& roots, LC_OffsetSourceOutcome& result,
    LC_OffsetPreviewCache* cache, const LC_OffsetSourceContext* const sourceContext, const int numberOfCopies,
    const bool cacheOnly) {
    const bool area = data.mode != LC_OffsetMode::Curve;
    std::unique_ptr<RS_Entity> owned;
    const auto* path = dynamic_cast<const RS_Polyline*>(&source);
    if (area || path) {
        std::optional<LC_OffsetSourceGeometry> geometry;
        owned = ordinaryTarget(data, source, geometry, result);
        if (!owned) return result.status;
        cache = nullptr; // The preview cache has no join or fill rule in its key.
    }
    auto& e = owned ? *owned : source;
    // All copies stay provisional until the caller accepts the source as a whole.
    LC_OffsetOutputUsage& usage = result.usage;
    LC_OffsetSourceBudget budget = limits.perSource;
    budget.maxDeepEntities = std::min(budget.maxDeepEntities, requestDeepLeft);
    auto measureAll = [&roots, &budget]() {
        std::vector<const RS_Entity*> all;
        for (const std::unique_ptr<RS_Entity>& root : roots) {
            all.push_back(root.get());
        }
        return measureOffsetOutput(all, budget.maxDeepEntities);
    };
    // whether a copy that cannot be made ends the series rather than fails the source
    auto stopsSeries = [&result]() {
        if (result.copiesMade == 0) {
            return false;
        }
        result.stoppedBy = LC_OffsetSourceStatus::OffsetFailed;
        return true;
    };
    // the synchronous adapter reads the drawing live; a prepared source carries what was frozen for it
    const auto topLevel = [&]() { return sourceContext ? sourceContext->topLevel : isListedInDocument(e); };
    const auto adoptProduced = [&](LC_CurveOffsetMaterializationResult& copy, const int ordinal,
                                   const double magnitude, const LC_CurveOffsetSide side,
                                   const LC_OffsetSourceBudget& left,
                                   const LC_OffsetPlainReason nativeFallback,
                                   const std::optional<LC_OffsetCheckResult::Reason> nativeCheck) {
        if (area || !data.asOffsetCurve || forPreviewOnly ||
            (e.rtti() != RS2::EntityEllipse && e.rtti() != RS2::EntityOffsetCurve &&
                !(sourceContext && sourceContext->nativeSource))) return;
        const auto kept = [&](const LC_OffsetPlainReason reason,
                              std::optional<LC_OffsetCheckResult::Reason> checked = std::nullopt) {
            result.keptPlain.push_back({ordinal, reason, checked});
            ++result.copiesKeptPlain;
        };
        for (auto& entity : copy.entities) copyOffsetAttributes(*entity, e);
        if (!topLevel()) {
            kept(LC_OffsetPlainReason::NotTopLevel); return;
        }
        if (copy.entities.size() != 1) { kept(LC_OffsetPlainReason::SeveralPieces); return; }
        const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&e);
        if (!ellipse) { kept(nativeFallback, nativeCheck); return; }
        // A one-leaf LINE expands to a native spline's display children.
        if (left.maxDeepEntities < kOffsetDeepEntitiesPerOutputSpline) {
            kept(LC_OffsetPlainReason::OutputBudget); return;
        }
        LC_EllipseOffsetDefinition definition;
        definition.basis = ellipse->getData(); definition.distance = magnitude;
        definition.towardCentre = (side == LC_CurveOffsetSide::Left) != definition.basis.reversed;
        definition.relTolerance = LC_CurveOffset::kEllipseRelativeOffsetTolerance;
        const double tolerance = LC_CurveOffset::toleranceFor(e, magnitude, definition.relTolerance);
        LC_OffsetCheckResult checked;
        LC_OffsetCurveRefusal refusal;
        if (result.adoptionAttempts == std::size_t(RS_OffsetData::kMaximumOffsetCopies))
            throw std::overflow_error("Offset adoption attempt count exceeded");
        ++result.adoptionAttempts;
        auto native = LC_OffsetCurve::adopt(*copy.entities.front(), definition, tolerance, &checked, {}, &refusal);
        auto total = result.adoptionCheckWork;
        const LC_OffsetCheckLimits hard;
        const auto add = [&](std::size_t& value, std::size_t more, std::size_t perCheck) {
            const auto cap = result.adoptionAttempts * perCheck;
            if (value > cap || more > cap - value)
                throw std::overflow_error("Offset adoption work exceeded");
            value += more;
        };
        add(total.cacheSpans, checked.work.cacheSpans, hard.maxCacheSpans);
        add(total.vertices, checked.work.vertices, hard.maxVertices);
        add(total.distancePairs, checked.work.distancePairs, hard.maxDistancePairs);
        add(total.orderingComparisons, checked.work.orderingComparisons, hard.maxOrderingComparisons);
        if (checked.work.deepest > hard.maxDepth)
            throw std::overflow_error("Offset adoption depth exceeded");
        total.deepest = std::max(total.deepest, checked.work.deepest);
        result.adoptionCheckWork = total;
        if (!native) {
            const auto reason = refusal == LC_OffsetCurveRefusal::CheckFailed || checked ?
                std::optional<LC_OffsetCheckResult::Reason>{checked.reason} : std::nullopt;
            kept(refusal == LC_OffsetCurveRefusal::CheckFailed ? LC_OffsetPlainReason::CheckFailed :
                 LC_OffsetPlainReason::NotCacheRepresentable, reason);
            return;
        }
        const auto cost = measureOffsetOutput({native.get()}, left.maxDeepEntities);
        if (cost.status != LC_OffsetTreeStatus::Ok) {
            kept(LC_OffsetPlainReason::OutputBudget, checked.reason); return;
        }
        copy.usage.deepEntities = cost.deepEntities;
        copy.entities.front() = std::move(native);
    };

    // causes known before anything is offset
    if (e.rtti() == RS2::EntityLine && (e.getEndpoint() - e.getStartpoint()).magnitude() < RS_TOLERANCE) {
        result.detail = LC_OffsetFailureDetail::ZeroLength;
        return LC_OffsetSourceStatus::OffsetFailed;
    }
    if (const auto* hyperbola = dynamic_cast<const LC_Hyperbola*>(&e);
        hyperbola != nullptr && hyperbola->isInfinite()) {
        result.detail = LC_OffsetFailureDetail::Unbounded;
        return LC_OffsetSourceStatus::OffsetFailed;
    }

    // A disk offset is an exact concentric circle. Use the primitive's
    // boundary-pick and disappearance rules, without fitting a spline.
    if ((owned && e.rtti() != RS2::EntityCircle) || LC_CurveOffset::isSupportedSource(e)) {
        const auto optionsFor = [&](double magnitude) {
            auto options = area ? LC_CurveOffset::makeDirectOptions(e, magnitude)
                                : LC_CurveOffset::makeOffsetOptions(e, magnitude);
            if (area) {
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                options.fillRule = data.fillRule;
            }
            if (limits.maxSamples) options.maxSamples = std::min(options.maxSamples, limits.maxSamples);
            if (limits.maxIntersectionPairs)
                options.maxIntersectionPairs = std::min(options.maxIntersectionPairs, limits.maxIntersectionPairs);
            return options;
        };
        // Winding and nearest-normal picks can disagree. Resolve at the first
        // distance and keep the same grow/shrink decision across all copies.
        const double first = std::abs(data.distance);
        const auto sideOptions = owned ? optionsFor(first) : LC_CurveOffset::makeOffsetOptions(e, first);
        auto side = area ? LC_CurveOffset::resolveRegionSide(e, LC_CurveOffset::makeDirectionRequest(data.coord, first),
                                                             sideOptions, data.sideFallback)
                         : LC_CurveOffset::resolveSide(e, data.coord, sideOptions);
        if (!area && data.sideFallback.valid &&
            (side.status == LC_CurveOffsetStatus::AmbiguousSide ||
             (!path && side.status == LC_CurveOffsetStatus::Ok && side.distance <= drawnCurveTolerance(e, data.coord)))) {
            const auto fallback = LC_CurveOffset::resolveSide(e, data.sideFallback, sideOptions);
            if (fallback.status == LC_CurveOffsetStatus::Ok) side = fallback;
        }
        if (side.status != LC_CurveOffsetStatus::Ok) {
            result.engineStatus = side.status;
            return engineFailure(side.status);
        }
        result.resolvedSide = side.side;
        for (int num = 1; num <= numberOfCopies; ++num) {
            const LC_OffsetSourceBudget left = remainingBudget(budget, usage);
            if (!isValidOffsetBudget(left)) {
                return LC_OffsetSourceStatus::LimitExceeded;
            }
            const double magnitude = std::abs(num * data.distance);
            LC_CurveOffsetMaterializationResult copy;
            auto options = optionsFor(magnitude);
            std::size_t samplesLeft = options.maxSamples, pairsLeft = options.maxIntersectionPairs;
            const auto* nativeSource = sourceContext ? nullptr : dynamic_cast<const LC_OffsetCurve*>(&e);
            const bool nativeRequested = !area && data.asOffsetCurve && !forPreviewOnly &&
                (sourceContext ? sourceContext->nativeSource : nativeSource != nullptr);
            bool rebased = false;
            auto plainReason = LC_OffsetPlainReason::NotCacheRepresentable;
            std::optional<LC_OffsetCheckResult::Reason> nativeCheck;
            if (nativeRequested) {
                LC_OffsetRebaseOutcome attempt; attempt.copy = num;
                plainReason = LC_OffsetPlainReason::RebaseRefused;
                if (!topLevel()) {
                    plainReason = LC_OffsetPlainReason::NotTopLevel;
                } else if (sourceContext ? !sourceContext->nativeDefinition.has_value() :
                    !nativeSource->hasEditableDefinition()) {
                    plainReason = LC_OffsetPlainReason::UndefinedDefinition;
                } else {
                    const auto& savedDefinition = sourceContext ? *sourceContext->nativeDefinition : nativeSource->definition();
                    const auto proposal = LC_OffsetCurveAgain::propose(savedDefinition, side.side, magnitude);
                    attempt.proposalRefusal = proposal.refusal;
                    if (!proposal) {
                        if (proposal.refusal == LC_OffsetCurveAgain::Refusal::ZeroSum)
                            plainReason = LC_OffsetPlainReason::ZeroSum;
                    } else if (samplesLeft && pairsLeft >= 2) {
                        const auto& definition = proposal.proposal->definition;
                        RS_Ellipse source{nullptr, definition.basis};
                        source.RS_Entity::operator=(e);
                        LC_OffsetRunLimits run; run.outputBudget = left; run.maxSamples = samplesLeft;
                        // Reserve per-query ceilings, not observed total boxes.
                        // Each attempt can run several independently bounded queries.
                        run.maxIntersectionPairs = pairsLeft / 2;
                        auto made = LC_OffsetCurve::create(source, definition.distance, definition.towardCentre,
                            run, definition.relTolerance, definition.cacheReversed);
                        attempt.engineRuns = made.engineRuns; attempt.sampleUnits = made.sampleUnits;
                        attempt.nativeRefusal = made.refusal; attempt.engineStatus = made.engineStatus;
                        attempt.checkReason = made.checkReason; attempt.checkWork = made.checkWork;
                        nativeCheck = made.checkReason;
                        result.rebaseEngineRuns += made.engineRuns; result.sampleUnits += made.sampleUnits;
                        if (made.engineRuns) {
                            attempt.intersectionPairAllowance = run.maxIntersectionPairs;
                            result.intersectionPairAllowance += run.maxIntersectionPairs;
                            pairsLeft -= run.maxIntersectionPairs;
                            samplesLeft -= std::min(samplesLeft, made.sampleUnits);
                        }
                        if (!addUsage(result.attemptedOutputUsage, made.attemptedOutputUsage))
                            return LC_OffsetSourceStatus::LimitExceeded;
                        result.attemptedDeepCountComplete &= made.attemptedDeepCountComplete;
                        if (made) {
                            copy.status = LC_CurveOffsetStatus::Ok; copy.usage = made.outputUsage;
                            copy.entities.emplace_back(std::move(made.entity));
                            rebased = attempt.adopted = true;
                        }
                    }
                }
                result.rebases.push_back(std::move(attempt));
            }
            if (!rebased) {
                bool reused = cache && cache->find(&e, side.side, magnitude, left, copy);
                // A preview refusal carries no sample/pair allowance provenance.
                // Native retries may reuse geometry, never an effort-based refusal.
                if (reused && nativeRequested && copy.status != LC_CurveOffsetStatus::Ok) reused = false;
                if (reused) { ++result.reusedCacheCopies; result.reusedCopies.push_back({num, left}); }
                else {
                    if (cacheOnly) return LC_OffsetSourceStatus::OffsetFailed;
                    copy = LC_CurveOffsetMaterializationResult{};
                    if (!samplesLeft || !pairsLeft) copy.status = LC_CurveOffsetStatus::LimitExceeded;
                    else {
                        options.maxSamples = samplesLeft; options.maxIntersectionPairs = pairsLeft;
                        ++result.cacheEngineRuns;
                        const auto request = LC_CurveOffset::makeSideRequest(side.side, magnitude);
                        copy = path && !area
                            ? LC_CurveOffsetInternal::createTrimmedPolylines(static_cast<const RS_Polyline&>(e),
                                  request, options, left, data.join == LC_OffsetJoin::Miter)
                            : LC_CurveOffset::createEntities(e, request, options, left);
                        result.sampleUnits += copy.sampleUnits;
                        result.intersectionPairAllowance += pairsLeft;
                        if (!addUsage(result.attemptedOutputUsage, copy.attemptedOutputUsage))
                            return LC_OffsetSourceStatus::LimitExceeded;
                        result.attemptedDeepCountComplete &= copy.attemptedDeepCountComplete;
                        if (cache && !nativeRequested) cache->keep(&e, side.side, magnitude, left, copy);
                    }
                }
            }
            if (copy.status != LC_CurveOffsetStatus::Ok) {
                result.engineStatus = copy.status;
                if (copy.status != LC_CurveOffsetStatus::LimitExceeded && stopsSeries()) {
                    break;
                }
                return engineFailure(copy.status);
            }
            if (copy.entities.empty()) {
                result.stoppedBy = LC_OffsetSourceStatus::Vanished;
                break; // trimmed away entirely, as it is at any larger distance on this side
            }
            if (!rebased) adoptProduced(copy, num, magnitude, side.side, left, plainReason, nativeCheck);
            else for (auto& entity : copy.entities) copyOffsetAttributes(*entity, e);
            if (!addUsage(usage, copy.usage)) {
                return LC_OffsetSourceStatus::LimitExceeded;
            }
            for (std::unique_ptr<RS_Entity>& entity : copy.entities) {
                roots.push_back(std::move(entity));
            }
            result.copyOutputCounts.push_back(copy.entities.size());
            ++result.copiesMade;
        }
    }
    else {
        // A point on the entity gives no side the user chose, and each
        // type would settle it its own way (a line to the left, a circle
        // inwards): the second click decides, and without one, nothing.
        RS_Vector coord = data.coord;
        if (sideIsAmbiguous(e, coord)) {
            if (!data.sideFallback.valid || sideIsAmbiguous(e, data.sideFallback)) {
                result.engineStatus = LC_CurveOffsetStatus::AmbiguousSide;
                result.detail = LC_OffsetFailureDetail::AmbiguousSide;
                return LC_OffsetSourceStatus::OffsetFailed;
            }
            coord = data.sideFallback;
        }
        // Inwards, a circle or an arc has nothing left once its radius is
        // within the band every exact offset vanishes in, relative to its size.
        const bool circular = e.rtti() == RS2::EntityCircle || e.rtti() == RS2::EntityArc;
        const bool inwards = circular && coord.distanceTo(e.getCenter()) < e.getRadius();
        const double extent = e.getMin().valid && e.getMax().valid ? e.getMin().distanceTo(e.getMax()) : 0.0;
        for (int num = 1; num <= numberOfCopies; ++num) {
            if (!isValidOffsetBudget(remainingBudget(budget, usage))) {
                return LC_OffsetSourceStatus::LimitExceeded;
            }
            const double magnitude = std::abs(num * data.distance);
            if (inwards && e.getRadius() - magnitude <= kOffsetVanishBand * std::max(extent, magnitude)) {
                result.stoppedBy = LC_OffsetSourceStatus::Vanished;
                break; // as it is at any larger distance inwards
            }
            std::vector<std::unique_ptr<RS_Entity>> copy;
            // First try the type-changing path (e.g. ellipse → spline).
            auto produced = e.createOffset(coord, magnitude);
            struct UnclaimedOffsets {
                std::vector<RS_Entity*>& entities;
                ~UnclaimedOffsets() { for (auto* entity : entities) delete entity; }
            } unclaimed{produced};
            copy.reserve(produced.size());
            for (RS_Entity*& off : produced) {
                copy.emplace_back(off);
                off = nullptr;
            }
            if (copy.empty()) {
                // Fall back to the in-place clone+offset path.
                std::unique_ptr<RS_Entity> clone{getClone(forPreviewOnly, &e)};
                if (!clone->offset(coord, magnitude)) {
                    if (e.rtti() == RS2::EntityCircle || e.rtti() == RS2::EntityArc) {
                        result.stoppedBy = LC_OffsetSourceStatus::Vanished;
                        break; // the radius would vanish, as it does at any larger distance inwards
                    }
                    if (stopsSeries()) {
                        break;
                    }
                    return LC_OffsetSourceStatus::OffsetFailed;
                }
                copy.push_back(std::move(clone));
            }
            std::vector<const RS_Entity*> copyRoots;
            for (const std::unique_ptr<RS_Entity>& entity : copy) {
                copyRoots.push_back(entity.get());
            }
            // against what the earlier copies left, as for splines
            const LC_OffsetTreeCost cost =
                measureOffsetOutput(copyRoots, remainingBudget(budget, usage).maxDeepEntities);
            if (cost.status != LC_OffsetTreeStatus::Ok ||
                !addUsage(usage, LC_OffsetOutputUsage{0, copy.size(), cost.deepEntities}) ||
                !withinBudget(usage, budget)) {
                return LC_OffsetSourceStatus::LimitExceeded;
            }
            for (std::unique_ptr<RS_Entity>& entity : copy) {
                roots.push_back(std::move(entity));
            }
            result.copyOutputCounts.push_back(copy.size());
            ++result.copiesMade;
        }
    }
    if (result.copiesMade == 0) {
        return LC_OffsetSourceStatus::Vanished;
    }
    // the whole provisional set: within the source's limits, and no root
    // or child shared between copies
    const LC_OffsetTreeCost all = measureAll();
    if (all.status != LC_OffsetTreeStatus::Ok || !withinBudget(usage, budget)) {
        return LC_OffsetSourceStatus::LimitExceeded;
    }
    usage.deepEntities = all.deepEntities;
    if (!owned && !sourceContext && data.asOffsetCurve && !forPreviewOnly && result.resolvedSide &&
        e.rtti() != RS2::EntityEllipse && e.rtti() != RS2::EntityOffsetCurve) {
        const auto snapshot = LC_OffsetSourceGeometry::capture(e);
        adoptTypedCopies(e, snapshot ? &*snapshot : nullptr, data.distance, budget.maxDeepEntities, roots, result);
    }
    return LC_OffsetSourceStatus::Succeeded;
}

struct LC_OffsetBatchPreparation::Data {
    struct Row {
        LC_OffsetSourceOutcome outcome;
        std::vector<std::unique_ptr<RS_Entity>> roots;
        std::size_t remaining = 0;
    };
    RS_OffsetData data;
    QList<RS_Entity*> sources;
    bool preview = false, ready = false, released = false;
    LC_OffsetBatchLimits limits;
    std::map<const RS_Entity*, Row> rows;
    RS_Entity* pending = nullptr; // outcome key, possibly just the first selected child
    std::unique_ptr<RS_Entity> pendingOrdinary;
    bool ordinaryTopLevel = false;
    std::optional<LC_OffsetSourceGeometry> pendingTypedSource;
    std::size_t remaining = 0;
    LC_OffsetPreviewCache* pendingCache = nullptr;
    std::unique_ptr<LC_OffsetWorkerRequest::Request> expected;
    LC_OffsetBatchOutcome outcome;
    std::vector<RS_Entity*> finalAdded;
};

LC_OffsetBatchPreparation::LC_OffsetBatchPreparation(const RS_OffsetData& data, const QList<RS_Entity*>& sources, bool preview,
                                                     const LC_OffsetBatchLimits& limits) : m_data(std::make_unique<Data>()) {
    if (sources.size() > maximumSources)
        throw std::length_error("Offset source inventory exceeded");
    m_data->data = data;
    m_data->sources = sources;
    m_data->preview = preview;
    m_data->limits = limits;
}
LC_OffsetBatchPreparation::~LC_OffsetBatchPreparation() = default;

bool LC_OffsetBatchPreparation::advance(LC_DocumentModificationBatch& batch, LC_OffsetPreviewCache* cache) {
    auto& d = *m_data;
    if (d.released)
        throw std::logic_error("Offset staging already published");
    d.pending = nullptr;
    d.pendingOrdinary.reset();
    d.pendingTypedSource.reset();
    d.pendingCache = nullptr;
    d.expected.reset();
    d.ready = false;
    batch = {};
    d.outcome = RS_Modification::offsetWithOutcomeImpl(d.data, d.sources, d.preview, d.limits, batch, cache, this);
    if (d.pending) {
        batch = {};
        return false;
    }
    d.finalAdded.assign(batch.entitiesToAdd.begin(), batch.entitiesToAdd.end());
    std::sort(d.finalAdded.begin(), d.finalAdded.end(), std::less<RS_Entity*>{});
    if (std::adjacent_find(d.finalAdded.begin(), d.finalAdded.end()) != d.finalAdded.end())
        throw std::logic_error("Offset staging shares an output root");
    d.ready = true;
    return true;
}
const RS_Entity* LC_OffsetBatchPreparation::pendingSource() const noexcept {
    return m_data->pending;
}
const LC_OffsetBatchOutcome& LC_OffsetBatchPreparation::outcome() const noexcept {
    return m_data->outcome;
}

std::unique_ptr<LC_OffsetWorkerRequest::Request> LC_OffsetBatchPreparation::request(const LC_OffsetWorkerRequest::Token& token,
                                                                                    LC_OffsetPreviewCache* cache) {
    namespace req = LC_OffsetWorkerRequest;
    auto& d = *m_data;
    if (!d.pending || d.released)
        return {};
    const auto& source = d.pendingOrdinary ? *d.pendingOrdinary : *d.pending;
    req::Produce op;
    if (d.pendingOrdinary)
        op.source = *d.pendingTypedSource;
    else if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source))
        op.source = ellipse->getData();
    else if (const auto* native = dynamic_cast<const LC_OffsetCurve*>(&source)) {
        const auto& raw = native->getData();
        if (raw.controlPoints.size() > 16384 || raw.knotslist.size() > 32768 || raw.weights.size() > 16384 || raw.fitPoints.size() > 4096 ||
            raw.savedOpenKnots.size() > 32768)
            return {};
        op.source = raw;
        op.context.nativeSource = true;
        if (native->hasEditableDefinition())
            op.context.nativeDefinition = native->definition();
    }
    // Ordinary splines use the legacy raw packet. Editable requests keep the
    // frozen fit data, including tangents, in the typed source packet.
    else if (const auto* spline = dynamic_cast<const RS_Spline*>(&source); spline && !d.data.asOffsetCurve) {
        const auto& raw = spline->getData();
        if (raw.controlPoints.size() > 16384 || raw.knotslist.size() > 32768 || raw.weights.size() > 16384 || raw.fitPoints.size() > 4096 ||
            raw.savedOpenKnots.size() > 32768)
            return {};
        op.source = raw;
    }
    else if (d.pendingTypedSource) {
        op.source = *d.pendingTypedSource;
    }
    else {
        return {};
    }
    op.context.topLevel = d.pendingOrdinary ? d.ordinaryTopLevel : isListedInDocument(source);
    if (source.getMin().valid)
        op.minimum = source.getMin();
    if (source.getMax().valid)
        op.maximum = source.getMax();
    op.coordinate = d.data.coord;
    if (d.data.sideFallback.valid)
        op.fallback = d.data.sideFallback;
    op.distance = d.data.distance;
    op.copies = d.data.obtainNumberOfCopies();
    op.mode = d.data.mode;
    if (d.pendingOrdinary) {
        if (op.mode == LC_OffsetMode::Area) op.fillRule = d.data.fillRule;
        else op.join = d.data.join;
        cache = nullptr;
    }
    else op.asOffsetCurve = d.data.asOffsetCurve;
    op.preview = d.preview;
    op.limits = d.limits;
    op.limits.maxDeepEntitiesPerRequest = d.remaining;
    auto value = std::make_unique<req::Request>();
    value->token = token;
    if (cache) {
        auto snapshot = cache->snapshot(d.pending);
        if (!snapshot)
            return {};
        value->operation = req::CachedProduce{std::move(op), std::move(*snapshot)};
    }
    else
        value->operation = std::move(op);
    if (!req::admitted(*value))
        return {};
    d.expected = std::make_unique<req::Request>(*value);
    d.pendingCache = cache;
    return value;
}

bool LC_OffsetBatchPreparation::accept(const LC_OffsetWorkerCompletion& completion) {
    namespace req = LC_OffsetWorkerRequest;
    auto& d = *m_data;
    if (!d.pending || !d.expected || d.released || !completion.isJoined())
        return false;
    if (req::encode(*d.expected) != req::encode(completion.request()))
        return false;
    auto prepared = completion.produced(d.pendingOrdinary ? *d.pendingOrdinary : *d.pending);
    if (!prepared)
        return false;
    Data::Row row;
    row.outcome = std::move(prepared->outcome);
    row.roots = std::move(prepared->entities);
    row.outcome.source = d.pending;
    if (!d.pendingOrdinary && d.pendingTypedSource && d.data.asOffsetCurve && !d.preview && row.outcome.succeeded())
        adoptTypedCopies(*d.pending, &*d.pendingTypedSource, d.data.distance,
            std::min(d.remaining, d.limits.perSource.maxDeepEntities), row.roots, row.outcome);
    row.remaining = d.remaining;
    decltype(d.rows) staged;
    staged.emplace(d.pending, std::move(row));
    if (d.pendingCache && !completion.updatePreviewCache(*d.pendingCache, d.pending))
        return false;
    d.rows.insert(staged.extract(staged.begin()));
    d.pending = nullptr;
    d.expected.reset();
    d.pendingCache = nullptr;
    return true;
}

void LC_OffsetBatchPreparation::release() noexcept {
    auto& d = *m_data;
    if (!d.ready || d.released)
        return;
    for (auto& row : d.rows)
        for (auto& root : row.second.roots)
            if (std::binary_search(d.finalAdded.begin(), d.finalAdded.end(), root.get(), std::less<RS_Entity*>{}))
                root.release();
    d.released = true;
}

LC_OffsetBatchOutcome RS_Modification::offsetWithOutcome(const RS_OffsetData& data, const QList<RS_Entity*>& entitiesList,
                                                         const bool forPreviewOnly, const LC_OffsetBatchLimits& limits,
                                                         LC_DocumentModificationBatch& ctx, LC_OffsetPreviewCache* const cache) {
    // Keep generated roots owned until every caller-batch allocation succeeds.
    // A failed request must not leave partial additions or changed flags in ctx.
    struct StagedBatch {
        LC_DocumentModificationBatch batch;
        bool published = false;
        ~StagedBatch() { if (!published) qDeleteAll(batch.entitiesToAdd); }
    } staged;
    auto outcome = offsetWithOutcomeImpl(data, entitiesList, forPreviewOnly, limits, staged.batch, cache, nullptr);
    auto added = ctx.entitiesToAdd;
    auto removed = ctx.entitiesToDelete;
    added.append(staged.batch.entitiesToAdd);
    removed.append(staged.batch.entitiesToDelete);
    ctx.entitiesToAdd.swap(added);
    ctx.entitiesToDelete.swap(removed);
    ctx.setActiveLayer = staged.batch.setActiveLayer;
    ctx.setActivePen = staged.batch.setActivePen;
    ctx.success = staged.batch.success;
    staged.published = true;
    return outcome;
}

LC_OffsetBatchOutcome RS_Modification::offsetWithOutcomeImpl(const RS_OffsetData& data, const QList<RS_Entity*>& entitiesList,
                                                             const bool forPreviewOnly, const LC_OffsetBatchLimits& limits,
                                                             LC_DocumentModificationBatch& ctx, LC_OffsetPreviewCache* const cache,
                                                             LC_OffsetBatchPreparation* preparation) {
    LC_OffsetBatchOutcome outcome;
    ctx.setActiveLayer = data.useCurrentLayer;
    ctx.setActivePen = data.useCurrentAttributes;

    // each identity once, in the order given
    QList<RS_Entity*> sources;
    std::unordered_set<const RS_Entity*> seen;
    for (RS_Entity* e : entitiesList) {
        if (seen.insert(e).second) {
            sources.append(e);
        }
    }

    const int numberOfCopies = data.obtainNumberOfCopies();
    bool distancesFinite = std::isfinite(data.distance);
    for (int num = 1; distancesFinite && num <= numberOfCopies; ++num) {
        distancesFinite = std::isfinite(num * data.distance);
    }

    // The current layer, when asked for, is resolved once: a missing, frozen or
    // locked layer would receive entities the user cannot see or edit.
    bool targetUsable = true;
    if (data.useCurrentLayer) {
        for (const RS_Entity* e : sources) {
            if (e == nullptr) {
                continue;
            }
            if (RS_Graphic* graphic = e->getGraphic()) {
                const RS_Layer* layer = graphic->getActiveLayer();
                targetUsable = layer != nullptr && !layer->isFrozen() && !layer->isLocked();
            }
            break;
        }
    }

    // Selected segments of a polyline: each run of consecutive ones is offset
    // once, as a chain; its other segments report the same outcome. A
    // segment is never removed, whatever the options say: that would cut
    // its polyline.
    std::unordered_map<const RS_Entity*, LC_SegmentRun*> runOf;
    const std::vector<std::unique_ptr<LC_SegmentRun>> runs = segmentRuns(sources, runOf);
    std::unordered_map<const LC_SegmentRun*, LC_OffsetSourceOutcome> runOutcome;
    // a segment whose polyline is a source too, and that polyline
    std::unordered_map<const RS_Entity*, const RS_Polyline*> coveredByPolyline;
    for (RS_Entity* e : sources) {
        const RS_Polyline* polyline = holdingPolyline(e);
        if (polyline != nullptr && seen.count(polyline) != 0) {
            coveredByPolyline.emplace(e, polyline);
        }
    }

    std::size_t requestDeepLeft = limits.maxDeepEntitiesPerRequest;
    QList<RS_Entity*> offsetOriginals;
    for (RS_Entity* e : sources) {
        if (coveredByPolyline.count(e) != 0) {
            continue; // offset with its polyline, and reported after it
        }
        const auto run = runOf.find(e);
        LC_SegmentRun* const segmentRun = run != runOf.end() ? run->second : nullptr;
        if (segmentRun != nullptr) {
            const auto done = runOutcome.find(segmentRun);
            if (done != runOutcome.end()) {
                LC_OffsetSourceOutcome member = done->second;
                member.source = e;
                member.createdEntities.clear(); // handed over once, with the run's first segment
                outcome.sources.append(member);
                continue;
            }
        }
        RS_Entity* const target = (segmentRun != nullptr && segmentRun->chain != nullptr) ? segmentRun->chain.get() : e;
        LC_OffsetSourceOutcome result;
        result.source = e;
        result.copiesRequested = numberOfCopies;
        std::vector<std::unique_ptr<RS_Entity>> roots;
        auto* ownedRoots = &roots;
        if (e == nullptr) {
            result.status = LC_OffsetSourceStatus::InvalidSource;
        }
        else if (e->isDeleted() || !e->isVisible() || e->isLocked()) {
            result.status = LC_OffsetSourceStatus::NotVisibleOrLocked;
        }
        else if (segmentRun && segmentRun->invalidSource) {
            result.status = LC_OffsetSourceStatus::OffsetFailed;
            result.engineStatus = LC_CurveOffsetStatus::InvalidSource;
        }
        else if (!targetUsable) {
            result.status = LC_OffsetSourceStatus::TargetLayerUnavailable;
        }
        else if (!distancesFinite || !isValidOffsetBudget(limits.perSource)) {
            result.status = LC_OffsetSourceStatus::OffsetFailed;
        }
        else if (std::abs(data.distance) <= RS_TOLERANCE) {
            // the distance is its size, whatever its sign; none makes a duplicate
            result.status = LC_OffsetSourceStatus::OffsetFailed;
            result.detail = LC_OffsetFailureDetail::InvalidDistance;
        }
        else if (requestDeepLeft == 0) {
            result.status = LC_OffsetSourceStatus::LimitExceeded; // not evaluated
        }
        else {
            auto* staged = preparation ? preparation->m_data.get() : nullptr;
            const auto stored = staged ? staged->rows.find(e) : decltype(staged->rows)::iterator{};
            if (staged && stored != staged->rows.end()) {
                if (stored->second.remaining != requestDeepLeft)
                    throw std::logic_error("Offset source allowance changed");
                result = stored->second.outcome;
                ownedRoots = &stored->second.roots;
            } else if (!segmentRun && data.mode == LC_OffsetMode::Curve && invalidPrimitive(e, false)) {
                result.status = LC_OffsetSourceStatus::OffsetFailed;
                result.engineStatus = LC_CurveOffsetStatus::InvalidSource;
            } else if (staged && (data.mode != LC_OffsetMode::Curve || dynamic_cast<const RS_Polyline*>(target))) {
                staged->pendingOrdinary = ordinaryTarget(data, *target, staged->pendingTypedSource, result);
                if (staged->pendingOrdinary) {
                    staged->pending = e;
                    staged->ordinaryTopLevel = isListedInDocument(*target);
                    staged->remaining = requestDeepLeft;
                    return outcome;
                }
            } else if (staged && (dynamic_cast<const RS_Ellipse *>(target) ||
                                   dynamic_cast<const LC_OffsetCurve *>(target))) {
                // Replay only a complete, already joined ellipse preview. Any
                // miss still sends the whole source to the worker, as does a click.
                if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(target);
                    forPreviewOnly && cache && !cache->empty() && sources.size() == 1 && ellipse &&
                    !ellipse->isEllipticArc() && LC_EllipseOffsetGeometry::isFinite2D(data.coord) &&
                    (!data.sideFallback.valid || LC_EllipseOffsetGeometry::isFinite2D(data.sideFallback))) {
                    result.status = prepareOffsetSourceImpl(data, *target, true, limits, requestDeepLeft,
                        roots, result, cache, nullptr, numberOfCopies, true);
                }
                if (!result.complete()) {
                    staged->pending = e;
                    staged->remaining = requestDeepLeft;
                    return outcome; // Owned numeric prefixes remain staged, never published or recomputed.
                }
                for (auto& root : roots) {
                    root->setPen(target->getPen(false));
                    root->setLayer(target->getLayer(false));
                    root->calculateBorders();
                }
            } else if (staged) {
                auto typedSource = LC_OffsetSourceGeometry::captureForGeneration(*target);
                const bool deferSimpleLine = dynamic_cast<const RS_Line *>(target) && entitiesList.size() > 1;
                if (typedSource && !deferSimpleLine) {
                    staged->pending = e;
                    staged->pendingTypedSource = std::move(*typedSource);
                    staged->remaining = requestDeepLeft;
                    return outcome;
                }
                result.status = prepareOffsetSourceImpl(data, *target, forPreviewOnly, limits, requestDeepLeft,
                    roots, result, cache, nullptr, numberOfCopies);
            } else result.status = prepareOffsetSourceImpl(data, *target, forPreviewOnly, limits, requestDeepLeft,
                roots, result, cache, nullptr, numberOfCopies);
            if (!result.succeeded()) {
                result.copiesMade = 0; // none is handed over
                result.copyOutputCounts.clear();
                result.copiesKeptPlain = 0; result.keptPlain.clear();
                result.usage = {}; // committed output only; attempted work stays separate
            }
            if (staged && stored == staged->rows.end()) {
                LC_OffsetBatchPreparation::Data::Row row;
                row.outcome = result; row.roots = std::move(roots); row.remaining = requestDeepLeft;
                const auto added = staged->rows.emplace(e, std::move(row));
                ownedRoots = &added.first->second.roots;
            }
        }
        if (result.succeeded()) {
          // only a source that succeeded is handed over, and only then debits
          // the request
          requestDeepLeft -=
              std::min(requestDeepLeft, result.usage.deepEntities);
          for (std::unique_ptr<RS_Entity> &root : *ownedRoots) {
            // highlight is used by trim actions. do not carry over flag
            root->setHighlighted(false);
            result.createdEntities.append(root.get());
            ctx += root.get();
            if (!preparation) root.release();
          }
          if (result.complete() && segmentRun == nullptr &&
              (!e->getParent() || (e->getParent()->isDocument() &&
                                   e->getParent()->findEntityIndex(e) >= 0))) {
            offsetOriginals.append(e); // a source short of copies is kept
            result.sourceRemoved = !data.keepOriginals && !forPreviewOnly;
          }
        }
        if (segmentRun != nullptr) {
            runOutcome[segmentRun] = result;
        }
        outcome.sources.append(result);
    }
    // a segment offset with its polyline fares as the polyline does
    for (RS_Entity* e : sources) {
        const auto covered = coveredByPolyline.find(e);
        if (covered == coveredByPolyline.end()) {
            continue;
        }
        const auto done = std::find_if(outcome.sources.cbegin(), outcome.sources.cend(),
                                       [&covered](const LC_OffsetSourceOutcome& o) { return o.source == covered->second; });
        if (done != outcome.sources.cend()) {
            LC_OffsetSourceOutcome member = *done;
            member.source = e;
            member.createdEntities.clear(); // handed over once, with the polyline
            outcome.sources.append(member);
        }
    }

    if (!data.keepOriginals && !forPreviewOnly) {
        ctx -= offsetOriginals;
    }
    ctx.success = outcome.anySourceSucceeded();
    return outcome;
}
