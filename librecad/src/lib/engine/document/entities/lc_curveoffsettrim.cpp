/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trimming: end caps, local loops, cutters and the visibility of offset branches.

#include "lc_curveoffsetengine.h"
#include "lc_curveoffsetinternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>
#include "lc_curvejet.h"

namespace LC_CurveOffsetInternal {

/** Circular arcs of one radius, one open branch each over its own angles. */
class ArcCurves final : public LC_ParametricCurves {
public:
    struct Arc {
        RS_Vector centre;
        double a0;
        double a1;
        /** Runs from a1 back to a0: its parameter t is the angle a0 + a1 - t. */
        bool reversed{false};
    };

    ArcCurves(std::vector<Arc> arcs, const double radius)
        : m_arcs{std::move(arcs)},
          m_radius{radius} {
        for (size_t b = 0; b < m_arcs.size(); ++b) {
            m_segments.push_back({b, m_arcs[b].a0, m_arcs[b].a1});
        }
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_arcs.size();
    }

    std::ptrdiff_t next(const std::size_t) const override {
        return -1;
    }

    const Arc& arc(const std::size_t index) const {
        return m_arcs[index];
    }

    std::size_t arcCount() const {
        return m_arcs.size();
    }

    double radius() const {
        return m_radius;
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        const Arc& arc = m_arcs[segment];
        const double angle = arc.reversed ? arc.a0 + arc.a1 - t : t;
        point = arc.centre + RS_Vector{std::cos(angle), std::sin(angle)} * m_radius;
        derivative = RS_Vector{-std::sin(angle), std::cos(angle)} * (arc.reversed ? -m_radius : m_radius);
        return true;
    }

    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        const Arc& arc = m_arcs[segment];
        const double from = arc.reversed ? arc.a0 + arc.a1 - b : a;
        const double to = arc.reversed ? arc.a0 + arc.a1 - a : b;
        const LC_Interval r = LC_Interval::point(m_radius);
        const LC_Interval c = boundCos(from, to);
        const LC_Interval s = boundCos(from - 0.5 * M_PI, to - 0.5 * M_PI); // sin t = cos(t - pi/2)
        const LC_Interval pad = LC_Interval::hull(-8.0 * g_eps, 8.0 * g_eps);
        x = LC_Interval::point(arc.centre.x) + r * (c + pad);
        y = LC_Interval::point(arc.centre.y) + r * (s + pad);
        dx = -(r * (s + pad));
        dy = r * (c + pad);
        if (arc.reversed) {
            dx = -dx;
            dy = -dy;
        }
        return true;
    }

private:
    std::vector<Arc> m_arcs;
    double m_radius;
    std::vector<LC_ParametricSegment> m_segments;
};

/** Isolate intersections between an offset branch and the endpoint circles. */
LC_IntersectionStatus findCapIntersections(const OffsetCurves& offsets, const ArcCurves& caps,
                                          const std::vector<LC_OffsetBranch>& branches,
                                          const std::size_t branchOffset, const std::size_t segmentOffset,
                                          const double tolerance,
                                          std::size_t& remainingPairs,
                                          std::vector<LC_ParametricIntersection>& intersections,
                                          LC_IntersectionWorkStats& work,
                                          LC_IntersectionDomain& failureDomain, bool& hasFailureDomain,
                                          unsigned& failureDepth) {
    const auto parameterOnArc = [](const ArcCurves::Arc& arc, const RS_Vector& point, const double angularTolerance,
                                   double& parameter) {
        double angle = std::atan2(point.y - arc.centre.y, point.x - arc.centre.x);
        for (int turn = -2; turn <= 2; ++turn) {
            const double candidateAngle = angle + turn * 2.0 * M_PI;
            if (candidateAngle < arc.a0 - angularTolerance || candidateAngle > arc.a1 + angularTolerance) {
                continue;
            }
            parameter = arc.reversed ? arc.a0 + arc.a1 - candidateAngle : candidateAngle;
            return true;
        }
        return false;
    };

    const auto appendRoot = [&](const std::size_t segment, const std::size_t cap,
                                double lo, double hi, double fLo, double fHi,
                                LC_ParametricIntersection& root, bool& onArc) {
        const LC_ParametricSegment& sourceSegment = offsets.segments()[segment];
        const ArcCurves::Arc& arc = caps.arc(cap);
        RS_Vector point;
        RS_Vector derivative;
        double t = lo;
        if (fLo == 0.0) {
            t = lo;
        }
        else if (fHi == 0.0) {
            t = hi;
        }
        else {
            for (int iteration = 0; iteration < 80; ++iteration) {
                const double mid = lo + 0.5 * (hi - lo);
                if (!(mid > lo && mid < hi)) {
                    break;
                }
                if (!offsets.evaluate(segment, mid, point, derivative)) {
                    return false;
                }
                const double x = point.x - arc.centre.x;
                const double y = point.y - arc.centre.y;
                const double fMid = x * x + y * y - caps.radius() * caps.radius();
                if (fMid == 0.0) {
                    lo = hi = mid;
                    break;
                }
                if (std::signbit(fMid) == std::signbit(fLo)) {
                    lo = mid;
                    fLo = fMid;
                }
                else {
                    hi = mid;
                    fHi = fMid;
                }
                LC_Interval xBound, yBound, dxBound, dyBound;
                if (!offsets.bound(segment, lo, hi, xBound, yBound, dxBound, dyBound)) {
                    return false;
                }
                const double speed = std::hypot(std::max(std::abs(dxBound.lo()), std::abs(dxBound.hi())),
                                                std::max(std::abs(dyBound.lo()), std::abs(dyBound.hi())));
                if (speed * (hi - lo) <= 0.125 * tolerance) {
                    break;
                }
            }
            t = lo + 0.5 * (hi - lo);
        }
        if (!offsets.evaluate(segment, t, point, derivative) || !isFinite(point)) {
            return false;
        }
        double capParameter = 0.0;
        const double angularTolerance = tolerance / caps.radius();
        if (!parameterOnArc(arc, point, angularTolerance, capParameter)) {
            onArc = false;
            return true; // the circle root is outside this half-circle
        }
        onArc = true;
        capParameter = std::clamp(capParameter, arc.a0, arc.a1);
        root = {sourceSegment.branch, t, branchOffset + cap, capParameter, point,
                LC_ParametricIntersection::Kind::Transverse};
        root.point.z = 0.0;
        return true;
    };

    const std::vector<LC_ParametricSegment>& segments = offsets.segments();
    LC_ParametricIntersection lastCapRoot;
    bool hasLastCapRoot = false;
    for (std::size_t cap = 0; cap < caps.arcCount(); ++cap) {
        const ArcCurves::Arc& arc = caps.arc(cap);
        for (std::size_t segment = 0; segment < segments.size(); ++segment) {
            struct IntervalWork {
                double lo;
                double hi;
                unsigned depth;
            };
            const auto recordFailure = [&](const IntervalWork& failed) {
                failureDomain = {segment, segmentOffset + cap, LC_Interval::hull(failed.lo, failed.hi),
                                 LC_Interval::hull(arc.a0, arc.a1)};
                hasFailureDomain = true;
                failureDepth = failed.depth;
            };
            std::vector<IntervalWork> pending{{segments[segment].t0, segments[segment].t1, 0}};
            while (!pending.empty()) {
                const IntervalWork interval = pending.back();
                pending.pop_back();
                if (remainingPairs == 0) {
                    recordFailure(interval);
                    return LC_IntersectionStatus::LimitExceeded;
                }
                --remainingPairs;
                ++work.refinementBoxPairs;
                ++work.totalBoxPairs;

                LC_Interval x, y, dx, dy;
                if (!offsets.bound(segment, interval.lo, interval.hi, x, y, dx, dy)) {
                    recordFailure(interval);
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                const std::size_t branch = segments[segment].branch;
                const bool linkedStart = cap == 0 && branch == 0 &&
                                         branches.front().startEnd == LC_OffsetBranchEnd::Free &&
                                         interval.lo == segments[segment].t0;
                const bool linkedEnd = cap == 1 && branch + 1 == branches.size() &&
                                       branches.back().endEnd == LC_OffsetBranchEnd::Free &&
                                       interval.hi == segments[segment].t1;
                if (linkedStart || linkedEnd) {
                    RS_Vector join;
                    RS_Vector derivative;
                    const double t = linkedStart ? segments[segment].t0 : segments[segment].t1;
                    if (!offsets.evaluate(segment, t, join, derivative)) {
                        recordFailure(interval);
                        return LC_IntersectionStatus::AmbiguousTopology;
                    }
                    const double farX = std::max(std::abs(x.lo() - join.x), std::abs(x.hi() - join.x));
                    const double farY = std::max(std::abs(y.lo() - join.y), std::abs(y.hi() - join.y));
                    if (std::hypot(farX, farY) <= 2.0 * tolerance) {
                        continue;
                    }
                }
                const LC_Interval rx = x - LC_Interval::point(arc.centre.x);
                const LC_Interval ry = y - LC_Interval::point(arc.centre.y);
                const double middleAngle = arc.a0 + 0.5 * (arc.a1 - arc.a0);
                const LC_Interval inHalfCircle = LC_Interval::point(std::cos(middleAngle)) * rx +
                                                 LC_Interval::point(std::sin(middleAngle)) * ry;
                if (inHalfCircle.hi() < 0.0) {
                    continue;
                }
                const LC_Interval radiusSquared = LC_Interval::point(caps.radius() * caps.radius());
                if (!radiusSquared.isValid()) {
                    return LC_IntersectionStatus::InvalidInput;
                }
                const LC_Interval value = sqr(rx) + sqr(ry) - radiusSquared;
                if (!value.containsZero()) {
                    continue;
                }
                const LC_Interval derivative = LC_Interval::point(2.0) * (rx * dx + ry * dy);
                if (derivative.isPositive() || derivative.isNegative()) {
                    RS_Vector first, firstDerivative, last, lastDerivative;
                    if (!offsets.evaluate(segment, interval.lo, first, firstDerivative) ||
                        !offsets.evaluate(segment, interval.hi, last, lastDerivative)) {
                        recordFailure(interval);
                        return LC_IntersectionStatus::AmbiguousTopology;
                    }
                    const auto squaredDistance = [&arc, &caps](const RS_Vector& point) {
                        const double x = point.x - arc.centre.x;
                        const double y = point.y - arc.centre.y;
                        return x * x + y * y - caps.radius() * caps.radius();
                    };
                    const double fLo = squaredDistance(first);
                    const double fHi = squaredDistance(last);
                    if (!std::isfinite(fLo) || !std::isfinite(fHi)) {
                        recordFailure(interval);
                        return LC_IntersectionStatus::AmbiguousTopology;
                    }
                    if (fLo == 0.0 || fHi == 0.0 || std::signbit(fLo) != std::signbit(fHi)) {
                        LC_ParametricIntersection root;
                        bool onArc = false;
                        if (!appendRoot(segment, cap, interval.lo, interval.hi, fLo, fHi, root, onArc)) {
                            recordFailure(interval);
                            return LC_IntersectionStatus::AmbiguousTopology;
                        }
                        if (onArc) {
                            const bool duplicate = hasLastCapRoot && lastCapRoot.branchA == root.branchA &&
                                                   lastCapRoot.branchB == root.branchB &&
                                                   std::abs(lastCapRoot.parameterA - root.parameterA) <=
                                                       32.0 * g_eps * std::max(1.0, std::abs(root.parameterA));
                            if (!duplicate) {
                                intersections.push_back(root);
                                lastCapRoot = root;
                                hasLastCapRoot = true;
                            }
                        }
                    }
                    continue;
                }
                const double mid = interval.lo + 0.5 * (interval.hi - interval.lo);
                if (interval.depth >= 48 || !(mid > interval.lo && mid < interval.hi)) {
                    recordFailure(interval);
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                pending.push_back({mid, interval.hi, interval.depth + 1});
                pending.push_back({interval.lo, mid, interval.depth + 1});
            }
        }
    }
    return LC_IntersectionStatus::Ok;
}



/**
 * Whether @p p is definitely farther than @p rho from the source, definitely
 * nearer, or neither to within the box budget: branch and bound over the
 * source's spans, with lower bounds from their boxes and upper bounds from
 * exact points refined by projection.
 */
Visibility visibility(const OffsetSource& source, const std::vector<std::pair<double, double>>& intervals,
                      const RS_Vector& p, const double rho, std::size_t& boxes, const std::size_t maxBoxes) {
    struct Box {
        double lower;
        size_t span;
        double a;
        double b;
    };
    const auto farther = [](const Box& l, const Box& r) {
        return std::tie(l.lower, l.span, l.a) > std::tie(r.lower, r.span, r.a);
    };
    const auto lowerOf = [&p](const LC_CurveJetBounds& c) {
        const double gx = std::max({0.0, c.x.lo() - p.x, p.x - c.x.hi()});
        const double gy = std::max({0.0, c.y.lo() - p.y, p.y - c.y.hi()});
        return std::hypot(gx, gy);
    };
    double upper = std::numeric_limits<double>::infinity();
    // the nearest point of a box, from its middle by Newton steps within it
    const auto project = [&](const double a, const double b) {
        double t = a + 0.5 * (b - a);
        for (int iteration = 0; iteration < 8; ++iteration) {
            LC_CurveJet c;
            if (!source.jet(t, LC_CurveEvaluationSide::Interior, c)) {
                return;
            }
            upper = std::min(upper, c.point.distanceTo(p));
            const RS_Vector r = c.point - p;
            const double h = dot(c.first, c.first) + dot(r, c.second);
            if (!(h > 0.0)) {
                return;
            }
            const double next = std::clamp(t - dot(r, c.first) / h, a, b);
            if (next == t) {
                return;
            }
            t = next;
        }
    };
    std::vector<Box> heap;
    const std::vector<double>& breaks = source.breaks();
    for (size_t span = 0; span + 1 < breaks.size(); ++span) {
        // the parts of the span the intervals cover; all of it without intervals
        std::vector<std::pair<double, double>> parts;
        if (intervals.empty()) {
            parts.emplace_back(breaks[span], breaks[span + 1]);
        }
        for (const auto& [from, to] : intervals) {
            const double a = std::max(from, breaks[span]);
            const double b = std::min(to, breaks[span + 1]);
            if (a < b) {
                parts.emplace_back(a, b);
            }
        }
        for (const auto& [a, b] : parts) {
            LC_CurveJetBounds c;
            if (!source.boundJet(a, b, c)) {
                return Visibility::Undecided;
            }
            heap.push_back({lowerOf(c), span, a, b});
            project(a, b);
        }
    }
    std::make_heap(heap.begin(), heap.end(), farther);
    while (true) {
        if (upper < rho) {
            return Visibility::Hidden;
        }
        if (heap.empty() || heap.front().lower >= rho) {
            return Visibility::Visible;
        }
        std::pop_heap(heap.begin(), heap.end(), farther);
        const Box box = heap.back();
        heap.pop_back();
        const double mid = box.a + 0.5 * (box.b - box.a);
        if (++boxes > maxBoxes || !(mid > box.a && mid < box.b)) {
            return Visibility::Undecided;
        }
        for (const auto& [a, b] : {std::pair{box.a, mid}, std::pair{mid, box.b}}) {
            LC_CurveJetBounds c;
            if (!source.boundJet(a, b, c)) {
                return Visibility::Undecided;
            }
            project(a, b);
            const double lower = lowerOf(c);
            if (lower < upper) {
                heap.push_back({lower, box.span, a, b});
                std::push_heap(heap.begin(), heap.end(), farther);
            }
        }
    }
}

/**
 * Removes the offset's local loops, for trimming: each reversed branch between
 * two cusps, with the stretches of its neighbours from where they cross to the
 * cusps, the swallowtail's wings. The crossing is found by walking along the
 * neighbour after it and tracking which side of the neighbour before it that
 * point lies on: the side changes sign where they cross, however shallow the
 * crossing, where intersection boxes could not tell the two apart. Only the
 * neighbours' offset pieces next to the cusps are walked; one that ends first,
 * or turns a corner, leaves the loop to noding and trimming. A loop next to a
 * round corner is a curl of the source into the corner, as where its tangent
 * vanishes there: the arc about the corner passes the other neighbour's cusp,
 * to within the square of the curl's size over d, and the two neighbours join
 * there, the arc cut where it passes; they touch rather than cross, which
 * noding cannot resolve.
 */
LC_CurveOffsetStatus removeLocalLoops(const OffsetSource& source, const double d, const double speedFloor,
                                      const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                      std::size_t& removed) {
    // A closed source's own domain wraps: a piece ending exactly at
    // breaks().back() runs on, without a gap, into one starting at
    // breaks().front() (the same seam OffsetCurves's own "shift" continues
    // past, in buildDirectBranches). Kept 0 for an open source, where no
    // stretch or parameter ever legitimately reaches either end.
    const double period = source.closed() ? source.breaks().back() - source.breaks().front() : 0.0;
    // a parameter stretch() carried past the seam, brought back into the
    // source's own domain so it can be evaluated, or compared to a piece
    const auto wrapSeam = [&source, period](double t) {
        if (period > 0.0 && (t < source.breaks().front() || t > source.breaks().back())) {
            t = source.breaks().front() + std::fmod(t - source.breaks().front(), period);
            if (t < source.breaks().front()) {
                t += period;
            }
        }
        return t;
    };
    // the source parameters of a branch's offset pieces next to one end, as long
    // as they run on without a gap or a corner; continued, for a closed source,
    // past its own seam rather than stopping there like any other gap
    const auto stretch = [&source, period](const LC_OffsetBranch& branch, const bool atEnd, double& from,
                                           double& to) {
        const std::vector<LC_OffsetCubicPiece>& pieces = branch.cubicPieces;
        const size_t n = pieces.size();
        const LC_OffsetCubicPiece& first = atEnd ? pieces[n - 1] : pieces[0];
        if (first.provenance.arcCentre.valid) {
            return false;
        }
        from = first.provenance.sourceT0;
        to = first.provenance.sourceT1;
        double shift = 0.0;
        for (size_t k = 1; k < n; ++k) {
            const LC_OffsetBranchProvenance& p = pieces[atEnd ? n - 1 - k : k].provenance;
            if (p.arcCentre.valid) {
                break;
            }
            if (atEnd) {
                double t1 = p.sourceT1 + shift;
                if (t1 != from) {
                    if (!(period > 0.0 && from == source.breaks().front() && p.sourceT1 == source.breaks().back())) {
                        break;
                    }
                    shift -= period;
                }
                from = p.sourceT0 + shift;
            }
            else {
                double t0 = p.sourceT0 + shift;
                if (t0 != to) {
                    if (!(period > 0.0 && to == source.breaks().back() && p.sourceT0 == source.breaks().front())) {
                        break;
                    }
                    shift += period;
                }
                to = p.sourceT1 + shift;
            }
        }
        return true;
    };
    const auto offsetAt = [&](const double t, OffsetJet& q) {
        return computeOffsetJet(source, d, speedFloor, wrapSeam(t), LC_CurveEvaluationSide::Interior, q) ==
               LC_CurveOffsetStatus::Ok;
    };
    // the nearest point of the stretch [lo, hi] to p: the nearest of samples
    // from its end back, in doubling steps, and of t, then projection steps;
    // next to the cusp at hi the offset all but stops, too slow to step from
    const auto project = [&](const RS_Vector& p, double t, const double lo, const double hi, OffsetJet& at) {
        double best = std::numeric_limits<double>::infinity();
        for (double back = std::ldexp(hi - lo, -40); back <= 2.0 * (hi - lo); back *= 2.0) {
            const double candidate = std::max(lo, hi - back);
            if (offsetAt(candidate, at) && at.point.distanceTo(p) < best) {
                best = at.point.distanceTo(p);
                t = candidate;
            }
        }
        for (int iteration = 0; iteration < 40; ++iteration) {
            if (!offsetAt(t, at)) {
                return std::numeric_limits<double>::quiet_NaN();
            }
            const double speed2 = dot(at.first, at.first);
            if (!(speed2 > 0.0)) {
                break;
            }
            const double next = std::clamp(t + dot(p - at.point, at.first) / speed2, lo, hi);
            if (std::abs(next - t) <= options.tolerance.parameter) {
                t = next;
                break;
            }
            t = next;
        }
        return offsetAt(t, at) ? t : std::numeric_limits<double>::quiet_NaN();
    };

    // The arc pieces at the front (or back) of a branch, about one corner: the
    // point of them nearest to p, as the piece and the angle there.
    const auto nearestOnArc = [&](const std::vector<LC_OffsetCubicPiece>& pieces, const bool atFront,
                                  const RS_Vector& p, size_t& index, double& angle) {
        double best = std::numeric_limits<double>::infinity();
        const size_t n = pieces.size();
        for (size_t j = 0; j < n; ++j) {
            const size_t i = atFront ? j : n - 1 - j;
            const LC_OffsetBranchProvenance& v = pieces[i].provenance;
            if (!v.arcCentre.valid || v.arcCentre != pieces[atFront ? 0 : n - 1].provenance.arcCentre) {
                break;
            }
            const double lo = std::min(v.sourceT0, v.sourceT1);
            const double hi = std::max(v.sourceT0, v.sourceT1);
            const double middle = 0.5 * (lo + hi);
            const double phi = std::clamp(
                middle + std::remainder(std::atan2(p.y - v.arcCentre.y, p.x - v.arcCentre.x) - middle, 2.0 * M_PI),
                lo, hi);
            const double distance =
                p.distanceTo(v.arcCentre + RS_Vector{std::cos(phi), std::sin(phi)} * std::abs(v.signedDistance));
            if (distance < best) {
                best = distance;
                index = i;
                angle = phi;
            }
        }
        return best;
    };
    // Joins the branch before a loop to the one after it where the end of one
    // touches the other's round corner arc next to the loop, cutting the arc
    // there; false, changing nothing, where it does not.
    const auto joinAtCornerArc = [&](const size_t before, const size_t after) {
        LC_OffsetBranch a = branches[before];
        LC_OffsetBranch b = (before == after) ? a : branches[after];
        size_t index = 0;
        double angle = 0.0;
        // the arc after the loop, which a's end touches
        const bool arcAfter = b.cubicPieces.front().provenance.arcCentre.valid;
        const RS_Vector touch = arcAfter ? a.cubicPieces.back().bezier[3] : b.cubicPieces.front().bezier[0];
        std::vector<LC_OffsetCubicPiece>& arc = arcAfter ? b.cubicPieces : a.cubicPieces;
        if (!(nearestOnArc(arc, arcAfter, touch, index, angle) <= options.tolerance.nodeMerge)) {
            return false;
        }
        LC_OffsetCubicPiece& piece = arc[index];
        LC_OffsetBranchProvenance& v = piece.provenance;
        const double radius = std::abs(v.signedDistance);
        if (arcAfter) {
            // what is left of the arc runs from the touch on
            if (angle == v.sourceT1) {
                arc.erase(arc.begin(), arc.begin() + static_cast<std::ptrdiff_t>(index + 1));
            }
            else {
                const std::array<RS_Vector, 4> kept = arcPiece(v.arcCentre, radius, angle, v.sourceT1);
                piece.bezier = {kept[0], kept[1], kept[2], piece.bezier[3]};
                v.sourceT0 = angle;
                arc.erase(arc.begin(), arc.begin() + static_cast<std::ptrdiff_t>(index));
            }
            if (arc.empty()) {
                return false;
            }
            arc.front().bezier[0] = touch;
        }
        else {
            if (angle == v.sourceT0) {
                arc.erase(arc.begin() + static_cast<std::ptrdiff_t>(index), arc.end());
            }
            else {
                const std::array<RS_Vector, 4> kept = arcPiece(v.arcCentre, radius, v.sourceT0, angle);
                piece.bezier = {piece.bezier[0], kept[1], kept[2], kept[3]};
                v.sourceT1 = angle;
                arc.erase(arc.begin() + static_cast<std::ptrdiff_t>(index + 1), arc.end());
            }
            if (arc.empty()) {
                return false;
            }
            arc.back().bezier[3] = touch;
        }
        if (before == after) {
            // the only other branch runs out of the loop and back into it: a ring
            LC_OffsetBranch& ring = arcAfter ? b : a;
            ring.closed = true;
            ring.startEnd = LC_OffsetBranchEnd::Free;
            ring.endEnd = LC_OffsetBranchEnd::Free;
            LC_OffsetBranch closed = std::move(ring);
            branches.assign(1, std::move(closed));
            return true;
        }
        a.cubicPieces.insert(a.cubicPieces.end(), b.cubicPieces.begin(), b.cubicPieces.end());
        a.endEnd = b.endEnd;
        const size_t loop = (before + 1) % branches.size();
        branches[before] = std::move(a);
        for (const size_t gone : {std::max(loop, after), std::min(loop, after)}) {
            branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(gone));
        }
        return true;
    };

    // a branch up to the crossing at @p at, offset @p q there (keepFront), or from it
    const auto cut = [&](LC_OffsetBranch& branch, const double at, const OffsetJet& q, const RS_Vector& meet,
                         const bool keepFront) {
        std::vector<LC_OffsetCubicPiece>& pieces = branch.cubicPieces;
        for (size_t j = 0; j < pieces.size(); ++j) {
            LC_OffsetCubicPiece& piece = pieces[j];
            const LC_OffsetBranchProvenance p = piece.provenance;
            if (p.arcCentre.valid || at < p.sourceT0 || at > p.sourceT1) {
                continue;
            }
            OffsetJet end;
            if (keepFront) {
                if (at > p.sourceT0 && computeOffsetJet(source, d, speedFloor, p.sourceT0,
                                                        LC_CurveEvaluationSide::Right, end) ==
                                           LC_CurveOffsetStatus::Ok) {
                    piece.bezier = hermitePiece(piece.bezier[0], end.first, meet, q.first, at - p.sourceT0);
                    piece.provenance.sourceT1 = at;
                    pieces.resize(j + 1);
                }
                else {
                    pieces.resize(j); // the crossing is this piece's start
                    if (pieces.empty()) {
                        return false;
                    }
                }
                pieces.back().bezier[3] = meet;
            }
            else {
                if (at < p.sourceT1 && computeOffsetJet(source, d, speedFloor, p.sourceT1,
                                                        LC_CurveEvaluationSide::Left, end) ==
                                           LC_CurveOffsetStatus::Ok) {
                    piece.bezier = hermitePiece(meet, q.first, piece.bezier[3], end.first, p.sourceT1 - at);
                    piece.provenance.sourceT0 = at;
                    pieces.erase(pieces.begin(), pieces.begin() + static_cast<std::ptrdiff_t>(j));
                }
                else {
                    pieces.erase(pieces.begin(), pieces.begin() + static_cast<std::ptrdiff_t>(j + 1));
                    if (pieces.empty()) {
                        return false;
                    }
                }
                pieces.front().bezier[0] = meet;
            }
            return true;
        }
        return false;
    };
    // Removes loop @p k, joining the branch before it, cut at @p t, to the one
    // after it, cut at @p u, where they cross; a ring if they are one branch.
    const auto splice = [&](const size_t k, const double t, const OffsetJet& qa, const double u,
                            const OffsetJet& qb) {
        const size_t n = branches.size();
        const size_t before = (k + n - 1) % n;
        const size_t after = (k + 1) % n;
        const RS_Vector meet = (qa.point + qb.point) * 0.5;
        if (before == after) {
            // the only other branch runs out of the loop and back into it: a ring
            LC_OffsetBranch ring = branches[before];
            if (!cut(ring, wrapSeam(t), qa, meet, true) || !cut(ring, wrapSeam(u), qb, meet, false)) {
                return false;
            }
            ring.closed = true;
            ring.startEnd = LC_OffsetBranchEnd::Free;
            ring.endEnd = LC_OffsetBranchEnd::Free;
            removed += 3; // the loop and its two wings
            branches.assign(1, std::move(ring));
            return true;
        }
        LC_OffsetBranch front = branches[before];
        LC_OffsetBranch back = branches[after];
        if (!cut(front, wrapSeam(t), qa, meet, true) || !cut(back, wrapSeam(u), qb, meet, false)) {
            return false;
        }
        removed += 3; // the loop and its two wings
        front.cubicPieces.insert(front.cubicPieces.end(), back.cubicPieces.begin(), back.cubicPieces.end());
        front.endEnd = back.endEnd;
        branches[before] = std::move(front);
        for (const size_t gone : {std::max(k, after), std::min(k, after)}) {
            branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(gone));
        }
        return true;
    };
    // A swallowtail no wider than twice the merge tolerance is collapsed
    // otherwise, but the sides on either side of it still cross: a loop below
    // any tolerance, which the walk cannot tell from a touch. Next to its cusps
    // at @p cusp0 and @p cusp1 the offset is a cubic in the parameter about the
    // curvature's extremum between them, whose sides cross sqrt(3) times as far
    // out as the cusps lie; Newton steps on the exact offset refine that.
    const auto swallowtailCrossing = [&](const double cusp0, const double cusp1, const double from, const double to,
                                         double& t, double& u, OffsetJet& qa, OffsetJet& qb) {
        if (!(cusp0 < cusp1)) {
            return false; // across a closed source's seam
        }
        const double middle = cusp0 + 0.5 * (cusp1 - cusp0);
        const double reach = std::sqrt(3.0) * 0.5 * (cusp1 - cusp0);
        t = std::max(from, middle - reach);
        u = std::min(to, middle + reach);
        for (int iteration = 0; iteration < 32; ++iteration) {
            if (!offsetAt(t, qa) || !offsetAt(u, qb)) {
                return false;
            }
            const RS_Vector f = qa.point - qb.point;
            const double det = qb.first.x * qa.first.y - qa.first.x * qb.first.y;
            if (!std::isfinite(det) || det == 0.0) {
                return false;
            }
            const double nextT = std::clamp(t + (f.x * qb.first.y - qb.first.x * f.y) / det, from, cusp0);
            const double nextU = std::clamp(u + (qa.first.y * f.x - qa.first.x * f.y) / det, cusp1, to);
            const bool settled = std::abs(nextT - t) <= options.tolerance.parameter &&
                                 std::abs(nextU - u) <= options.tolerance.parameter;
            t = nextT;
            u = nextU;
            if (settled) {
                break;
            }
        }
        return t < cusp0 && u > cusp1 && offsetAt(t, qa) && offsetAt(u, qb) &&
               qa.point.distanceTo(qb.point) <= options.tolerance.evaluation;
    };

    for (size_t k = 0; k < branches.size() && branches.size() > 1; ++k) {
        const size_t n = branches.size();
        const LC_OffsetBranch& loop = branches[k];
        if (!loop.reversed || loop.closed || loop.startEnd != LC_OffsetBranchEnd::Cusp ||
            loop.endEnd != LC_OffsetBranchEnd::Cusp) {
            continue;
        }
        const size_t before = (k + n - 1) % n;
        const size_t after = (k + 1) % n;
        LC_OffsetBranch& a = branches[before];
        LC_OffsetBranch& b = branches[after];
        double a0 = 0.0;
        double a1 = 0.0;
        double b0 = 0.0;
        double b1 = 0.0;
        if (!a.reversed && !b.reversed &&
            (a.cubicPieces.back().provenance.arcCentre.valid || b.cubicPieces.front().provenance.arcCentre.valid)) {
            if (joinAtCornerArc(before, after)) {
                ++removed; // the loop; with the stretch of the arc it cut, which a fragment would count
                ++removed;
                if (before == after) {
                    return LC_CurveOffsetStatus::Ok; // a ring
                }
                k = static_cast<size_t>(-1); // indices moved: start over
            }
            continue;
        }
        if (a.reversed || b.reversed || !stretch(a, true, a0, a1) || !stretch(b, false, b0, b1)) {
            continue;
        }
        double extent = 0.0;
        for (const LC_OffsetCubicPiece& piece : loop.cubicPieces) {
            for (const RS_Vector& v : piece.bezier) {
                extent = std::max(extent, v.distanceTo(loop.cubicPieces.front().bezier[0]));
            }
        }
        if (extent <= 2.0 * options.tolerance.nodeMerge) {
            double crossA = a1;
            double crossB = b0;
            OffsetJet atA;
            OffsetJet atB;
            if (swallowtailCrossing(loop.cubicPieces.front().provenance.sourceT0,
                                    loop.cubicPieces.back().provenance.sourceT1, a0, b1, crossA, crossB, atA, atB)) {
                if (splice(k, crossA, atA, crossB, atB)) {
                    k = static_cast<size_t>(-1); // indices moved: start over
                    continue;
                }
            }
        }
        // walk along b away from its cusp; the side is unreliable where a all but stops
        const auto sideAt = [&](const double u, double& t, RS_Vector& point) {
            OffsetJet qb;
            OffsetJet qa;
            if (!offsetAt(u, qb) || std::isnan(t = project(qb.point, t, a0, a1, qa))) {
                return std::numeric_limits<double>::quiet_NaN();
            }
            point = qb.point;
            const double speed = qa.first.magnitude();
            if (!(speed > 0.0) || t <= a0) {
                return std::numeric_limits<double>::quiet_NaN(); // a ended before b crossed it
            }
            return cross(qa.first, qb.point - qa.point) / speed;
        };
        double t = a1;
        double sign = 0.0;
        double lo = b0;
        double hi = b0;
        double loT = a1;
        bool found = false;
        // the last point before any reliable side, still within the evaluation
        // tolerance of a: a crossing there is as good as anywhere nearer
        double nearU = std::numeric_limits<double>::quiet_NaN();
        double nearT = a1;
        // from the cusp outwards, in doubling steps: a small loop's crossing is near it
        const double first = std::max(std::ldexp(b1 - b0, -40), 4.0 * options.tolerance.parameter);
        for (double reach = first; !found && reach < 2.0 * (b1 - b0); reach *= 2.0) {
            const double u = std::min(b1, b0 + reach);
            RS_Vector point;
            const double side = sideAt(u, t, point);
            if (std::isnan(side)) {
                break;
            }
            if (std::abs(side) <= options.tolerance.evaluation) {
                if (sign == 0.0) {
                    nearU = u;
                    nearT = t;
                }
                continue; // too near a to tell
            }
            if (sign == 0.0) {
                sign = side;
                lo = u;
                loT = t;
                continue;
            }
            if (std::signbit(side) != std::signbit(sign)) {
                hi = u;
                found = true;
            }
            else {
                lo = u;
                loT = t;
            }
        }
        // The forward pass above walks outward from the cusp at b0 in doubling
        // steps; its very last pre-cap sample necessarily lands near the middle of
        // [b0,b1], and the next (over-)step clips straight to b1. In the ring
        // (before == after) resolution, b1 can itself be the exact point where a
        // already runs out (the earlier loop's own splice, seen from this
        // branch's far end), so sideAt(b1) is NaN and the forward pass gives up
        // there -- even when the true crossing sits well inside [b0,b1], past
        // that last sample. Mirror the same doubling idea from b1 inward, seeded
        // with the sign the forward pass already established; this never looks
        // outside [b0,b1]. Confined to the ring case, where this specific gap is
        // known to occur - the ordinary (two-distinct-branch) path already has
        // its full, un-consumed stretch on both sides and doesn't need it.
        if (before == after && !found && sign != 0.0 && lo < b1) {
            double t2 = t;
            const double first2 = std::max(std::ldexp(b1 - lo, -40), 4.0 * options.tolerance.parameter);
            for (double reach = first2; !found && reach < 2.0 * (b1 - lo); reach *= 2.0) {
                const double u = std::max(lo, b1 - reach);
                if (u >= b1) {
                    continue;
                }
                RS_Vector point;
                const double side = sideAt(u, t2, point);
                if (std::isnan(side) || std::abs(side) <= options.tolerance.evaluation) {
                    continue; // degenerate or too near to tell; widen reach and try again
                }
                if (std::signbit(side) != std::signbit(sign)) {
                    hi = u;
                    found = true;
                }
                // a same-signed sample here is farther from `lo` than `lo` already
                // is, so it is discarded rather than used to move `lo` outward.
            }
        }
        const bool below = !found && !std::isnan(nearU) && sign != 0.0;
        if (!found && !below) {
            continue;
        }
        if (below) {
            // the loop is below the evaluation tolerance: cut where b last was
            lo = nearU;
            hi = nearU;
        }
        t = below ? nearT : loT;
        RS_Vector point;
        for (int iteration = 0; iteration < 80 && hi - lo > options.tolerance.parameter; ++iteration) {
            const double mid = lo + 0.5 * (hi - lo);
            double tm = t;
            const double side = sideAt(mid, tm, point);
            if (std::isnan(side)) {
                break;
            }
            if (side != 0.0 && std::signbit(side) == std::signbit(sign)) {
                lo = mid;
                t = tm;
            }
            else {
                hi = mid;
            }
        }
        OffsetJet qb;
        OffsetJet qa;
        const double u = hi;
        if (!offsetAt(u, qb) || std::isnan(t = project(qb.point, t, a0, a1, qa)) ||
            qa.point.distanceTo(qb.point) > (below ? options.tolerance.evaluation : options.tolerance.nodeMerge)) {
            continue;
        }
        if (splice(k, t, qa, u, qb)) {
            k = static_cast<size_t>(-1); // indices moved: start over
        }
    }
    return LC_CurveOffsetStatus::Ok;
}

/**
 * The offset at @p d as a cutter for trimming: only where it runs matters,
 * which OffsetCurves evaluates exactly, so each span is one piece, not fitted,
 * and cusps and stalls are no concern, since a cutter's pieces are never noded
 * with each other. A corner that turns away from it is rounded as a branch's
 * would be; where one turns towards it, a new branch starts.
 */
LC_CurveOffsetStatus cutterBranches(const OffsetSource& source, const double d, const LC_CurveOffsetOptions& options,
                                    const double speedFloor, std::vector<LC_OffsetBranch>& branches) {
    const std::vector<double>& breaks = source.breaks();
    std::vector<bool> cusps;
    std::vector<SourceJoin> joins;
    const LC_CurveOffsetStatus joined = checkJoins(source, d, options, KinkPolicy::Round, cusps, joins);
    if (joined != LC_CurveOffsetStatus::Ok) {
        return joined;
    }
    std::vector<LC_OffsetCubicPiece> spans;
    for (size_t span = 0; span + 1 < breaks.size(); ++span) {
        OffsetJet q0;
        OffsetJet q1;
        if (computeOffsetJet(source, d, speedFloor, breaks[span], LC_CurveEvaluationSide::Right, q0) !=
                LC_CurveOffsetStatus::Ok ||
            computeOffsetJet(source, d, speedFloor, breaks[span + 1], LC_CurveEvaluationSide::Left, q1) !=
                LC_CurveOffsetStatus::Ok) {
            return LC_CurveOffsetStatus::UndefinedTangent;
        }
        LC_OffsetCubicPiece piece;
        piece.provenance = {span, breaks[span], breaks[span + 1], d, true};
        piece.bezier = {q0.point, q0.point, q1.point, q1.point};
        spans.push_back(piece);
    }
    // the corner before span k, the seam's for a closed source at 0
    const auto corner = [&](const size_t k, LC_OffsetBranch& into, const LC_OffsetCubicPiece& next) {
        std::vector<LC_OffsetCubicPiece> arc;
        const SourceJoin& join = joins[k];
        if (join.kind != SourceJoin::Kind::Kink) {
            return true; // smooth, or closed within the merge tolerance
        }
        if (!cornerArc(join, into.cubicPieces.back().bezier[3], next.bezier[0], d, options, arc)) {
            return false;
        }
        into.cubicPieces.insert(into.cubicPieces.end(), arc.begin(), arc.end());
        return true;
    };
    branches.assign(1, LC_OffsetBranch{});
    branches.back().cubicPieces.push_back(spans.front());
    for (size_t k = 1; k < spans.size(); ++k) {
        if (!corner(k, branches.back(), spans[k])) {
            branches.back().endEnd = LC_OffsetBranchEnd::Kink;
            branches.emplace_back();
            branches.back().startEnd = LC_OffsetBranchEnd::Kink;
        }
        branches.back().cubicPieces.push_back(spans[k]);
    }
    if (source.closed()) {
        if (!corner(0, branches.back(), spans.front())) {
            branches.back().endEnd = LC_OffsetBranchEnd::Kink;
            branches.front().startEnd = LC_OffsetBranchEnd::Kink;
        }
        else if (branches.size() == 1) {
            branches.front().closed = true;
        }
        else {
            // the last branch runs on across the seam into the first
            std::vector<LC_OffsetCubicPiece>& wrapped = branches.back().cubicPieces;
            wrapped.insert(wrapped.end(), branches.front().cubicPieces.begin(), branches.front().cubicPieces.end());
            branches.front().cubicPieces = std::move(wrapped);
            branches.front().startEnd = branches.back().startEnd;
            branches.pop_back();
        }
    }
    return LC_CurveOffsetStatus::Ok;
}

/**
 * Removes the parts of the noded Direct offset nearer to the source than
 * rho = |d| minus the approximation and classification budget, and chains
 * what remains through its nodes. Visibility can change only at the offset's
 * nodes and cusps, where it meets the offset on the other side, and, for an
 * open source, where it crosses the half circles of radius |d| ahead of its
 * ends; the branches are split there. A reversed branch is hidden throughout.
 * Every other fragment is classified by the distance of an interior point,
 * certified by visibility(), or the request fails; one that ends at a cusp or
 * at the overlapping end of a corner, unless on a node or cut, is hidden,
 * since that end is and visibility cannot change on the way to it. For the
 * same reason a fragment kept so far is hidden when a probe of it is nearer
 * than |d| by more than the evaluation tolerance, or, if it is short enough
 * to be hidden by less than the budget throughout, when it leaves a transverse
 * crossing towards a source point the crossing is |d| from.
 */
LC_CurveOffsetStatus trimBranches(const OffsetSource& source, const SourceScale& scale, const double d,
                                  const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                  LC_CurveOffsetGeometryResult& result) {
    const double rho =
        std::abs(d) - (options.tolerance.requestedGeometry + options.tolerance.classification);
    if (!(rho > scale.numericFloor) || branches.front().straight) {
        return LC_CurveOffsetStatus::Ok; // nothing can be resolved as hidden: the Direct offset stands
    }
    const std::vector<double>& breaks = source.breaks();
    const double speedFloor = scale.numericFloor / (breaks.back() - breaks.front());

    // where the offset meets the other side's offset and the half circles ahead of the ends
    std::vector<LC_OffsetBranch> opposite;
    const LC_CurveOffsetStatus other = cutterBranches(source, -d, options, speedFloor, opposite);
    if (other != LC_CurveOffsetStatus::Ok) {
        return other;
    }
    // Past an open end E only the half plane ahead of it has E as its nearest
    // source point, so only the half circle there bounds what E hides. Its ends
    // are the two offsets' own ends, and it touches the offset there, where
    // the tangent contact is no crossing: each cap is joined to the offset's end.
    std::vector<ArcCurves::Arc> caps;
    if (!source.closed()) {
        LC_CurveJet first;
        LC_CurveJet last;
        if (!source.jet(breaks.front(), LC_CurveEvaluationSide::Right, first) ||
            !source.jet(breaks.back(), LC_CurveEvaluationSide::Left, last) ||
            !(dot(first.first, first.first) > 0.0) || !(dot(last.first, last.first) > 0.0)) {
            return LC_CurveOffsetStatus::InvalidSource;
        }
        // Q = E + d N lies at the start of the half circle ahead of the start for
        // d > 0, and at the end of the one ahead of the end: the start cap runs
        // into the offset and the end cap out of it, reversed for d > 0.
        for (const auto& [end, outward] : {std::pair{first.point, -first.first}, std::pair{last.point, last.first}}) {
            const double ahead = std::atan2(outward.y, outward.x);
            caps.push_back({end, ahead - 0.5 * M_PI, ahead + 0.5 * M_PI, d > 0.0});
        }
    }
    const OffsetCurves self{source, d, speedFloor, branches};
    const OffsetCurves across{source, -d, speedFloor, opposite};
    const ArcCurves capArcs{caps, std::abs(d)};
    const CompositeCurves all{{&self, &across}};
    const size_t own = branches.size();
    LC_IntersectionOptions query;
    query.tolerance = options.tolerance.nodeMerge;
    query.maxBoxPairs = options.maxIntersectionPairs;
    // how the other side's offset and the circles meet each other is not asked:
    // two arms' offsets on one line, or an open source whose ends coincide,
    // would make that ambiguous without bearing on this offset
    query.anchoredBranches = own;
    LC_IntersectionResult found = findIntersections(all, query);
    LC_IntersectionWorkStats capWork;
    LC_IntersectionDomain capFailure;
    bool capHasFailureDomain = false;
    unsigned capFailureDepth = 0;
    std::size_t remainingPairs = found.work.totalBoxPairs < query.maxBoxPairs
                                     ? query.maxBoxPairs - found.work.totalBoxPairs
                                     : 0;
    if (found.status == LC_IntersectionStatus::Ok) {
        const LC_IntersectionWorkStats offsetWork = found.work;
        const LC_IntersectionStatus capStatus =
            findCapIntersections(self, capArcs, branches, own + opposite.size(),
                                 self.segments().size() + across.segments().size(), query.tolerance, remainingPairs,
                                 found.intersections, capWork, capFailure, capHasFailureDomain, capFailureDepth);
        found.work.refinementBoxPairs += capWork.refinementBoxPairs;
        found.work.totalBoxPairs += capWork.totalBoxPairs;
        found.status = capStatus;
        if (capStatus == LC_IntersectionStatus::InvalidInput) {
            found.status = capStatus;
        }
        else if (capStatus != LC_IntersectionStatus::Ok) {
            std::vector<std::pair<std::size_t, std::size_t>> links;
            if (!caps.empty()) {
                const size_t firstCap = branches.size() + opposite.size();
                if (branches.front().startEnd == LC_OffsetBranchEnd::Free) {
                    links.emplace_back(firstCap, 0);
                }
                if (branches.back().endEnd == LC_OffsetBranchEnd::Free) {
                    links.emplace_back(branches.size() - 1, firstCap + 1);
                }
            }
            const CompositeCurves full{{&self, &across, &capArcs}, links};
            LC_IntersectionOptions fallbackQuery = query;
            fallbackQuery.maxBoxPairs = remainingPairs;
            LC_IntersectionResult fallback = findIntersections(full, fallbackQuery);
            const auto addWork = [](LC_IntersectionWorkStats& into, const LC_IntersectionWorkStats& from) {
                into.candidateBoxPairs += from.candidateBoxPairs;
                into.refinementBoxPairs += from.refinementBoxPairs;
                into.certificateBoxPairs += from.certificateBoxPairs;
                into.totalBoxPairs += from.totalBoxPairs;
                into.generatedLeaves += from.generatedLeaves;
                into.generatedItems += from.generatedItems;
                into.deepestPreparation = std::max(into.deepestPreparation, from.deepestPreparation);
                into.deepestPairRefinement = std::max(into.deepestPairRefinement, from.deepestPairRefinement);
                into.deepestOrderingRefinement = std::max(into.deepestOrderingRefinement, from.deepestOrderingRefinement);
                into.deepestRootRefinement = std::max(into.deepestRootRefinement, from.deepestRootRefinement);
                into.orderingComparisons += from.orderingComparisons;
                into.validationSegmentVisits += from.validationSegmentVisits;
                into.validationNextCalls += from.validationNextCalls;
                into.orientedProjectionExclusions += from.orientedProjectionExclusions;
                into.bvhUnanchoredPairs += from.bvhUnanchoredPairs;
                into.bvhDisjointPairs += from.bvhDisjointPairs;
                into.bvhMonotonePathPrunes += from.bvhMonotonePathPrunes;
                into.bvhLeafCandidates += from.bvhLeafCandidates;
                into.bvhExpandedPairs += from.bvhExpandedPairs;
                into.bvhInterruptedPairs += from.bvhInterruptedPairs;
            };
            addWork(fallback.work, offsetWork);
            addWork(fallback.work, capWork);
            if (!fallback.hasFailureDomain && capHasFailureDomain) {
                fallback.hasFailureDomain = true;
                fallback.failureDomain = capFailure;
                fallback.failureDepth = capFailureDepth;
            }
            found = std::move(fallback);
        }
    }
    recordIntersectionDiagnostics(result.intersectionDiagnostics, found,
                                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::TrimBoundary);
    if (found.status != LC_IntersectionStatus::Ok) {
        return fromIntersectionStatus(found.status);
    }
    std::vector<Occurrence> cuts;
    for (const LC_ParametricIntersection& x : found.intersections) {
        // one occurrence on this offset, the other elsewhere (its own crossings are nodes already)
        if (x.branchA < own && x.branchB >= own) {
            cuts.push_back({x.branchA, x.parameterA, x.point});
        }
    }
    LC_CurveOffsetStatus status = insertOccurrences(source, self, d, speedFloor, options, cuts, branches);
    if (status != LC_CurveOffsetStatus::Ok) {
        return status;
    }
    std::vector<RS_Vector> boundaries;
    for (const LC_ParametricIntersection& x : result.intersections) {
        boundaries.push_back(x.point);
    }
    for (const Occurrence& c : cuts) {
        boundaries.push_back(c.point);
    }
    const auto isBoundary = [&boundaries](const RS_Vector& v) {
        return std::find(boundaries.begin(), boundaries.end(), v) != boundaries.end();
    };

    // A transverse crossing lies at the distance from the source points its two
    // occurrences are offsets of, or from the end a cap is about: its witnesses.
    struct Witness {
        RS_Vector point;
        RS_Vector foot;
    };
    std::vector<Witness> witnesses;
    const auto witness = [&](const RS_Vector& point, const double t) {
        LC_CurveJet c;
        if (source.jet(t, LC_CurveEvaluationSide::Interior, c)) {
            witnesses.push_back({point, c.point});
        }
    };
    for (const LC_ParametricIntersection& x : result.intersections) {
        if (x.kind == LC_ParametricIntersection::Kind::Transverse) {
            witness(x.point, x.parameterA); // nodes are reported by source parameter
            witness(x.point, x.parameterB);
        }
    }
    for (const LC_ParametricIntersection& x : found.intersections) {
        if (x.branchA >= own || x.branchB < own || x.kind != LC_ParametricIntersection::Kind::Transverse) {
            continue;
        }
        OffsetCurves::Place place;
        if (self.locate(x.branchA, x.parameterA, place)) {
            witness(x.point, place.sourceParameter);
        }
        if (x.branchB < own + opposite.size()) {
            if (across.locate(x.branchB - own, x.parameterB, place)) {
                witness(x.point, place.sourceParameter);
            }
        }
        else {
            witnesses.push_back({x.point, caps[x.branchB - own - opposite.size()].centre});
        }
    }

    // fragments: runs of pieces between boundaries, and the ends of branches
    struct Fragment {
        std::vector<LC_OffsetCubicPiece> pieces;
        bool reversed{false};
        /** Ends at a cusp or a corner's overlapping end, on no boundary. */
        bool dangling{false};
        /** Within the merge tolerance of a point: its neighbours meet in its middle. */
        bool tiny{false};
        bool keep{false};
    };
    std::vector<Fragment> fragments;
    for (const LC_OffsetBranch& branch : branches) {
        const size_t first = fragments.size();
        fragments.emplace_back();
        for (size_t k = 0; k < branch.cubicPieces.size(); ++k) {
            fragments.back().pieces.push_back(branch.cubicPieces[k]);
            if (k + 1 < branch.cubicPieces.size() && isBoundary(branch.cubicPieces[k].bezier[3])) {
                fragments.emplace_back();
            }
        }
        // a closed branch's seam is not a boundary unless a node lies there
        if (branch.closed && fragments.size() - first > 1 && !isBoundary(branch.cubicPieces.front().bezier[0])) {
            std::vector<LC_OffsetCubicPiece>& wrapped = fragments.back().pieces;
            wrapped.insert(wrapped.end(), fragments[first].pieces.begin(), fragments[first].pieces.end());
            fragments[first].pieces = std::move(wrapped);
            fragments.pop_back();
        }
        for (size_t f = first; f < fragments.size(); ++f) {
            fragments[f].reversed = branch.reversed;
        }
        if (!branch.closed) {
            // a cusp or corner end snapped onto a node or cut is a proper join
            const auto turnsBack = [](const LC_OffsetBranchEnd end) { return end != LC_OffsetBranchEnd::Free; };
            fragments[first].dangling =
                turnsBack(branch.startEnd) && !isBoundary(branch.cubicPieces.front().bezier[0]);
            fragments.back().dangling =
                fragments.back().dangling ||
                (turnsBack(branch.endEnd) && !isBoundary(branch.cubicPieces.back().bezier[3]));
        }
    }

    // each fragment by the distance of interior points
    const double marginal =
        16.0 * std::sqrt(2.0 * std::abs(d) * (options.tolerance.requestedGeometry + options.tolerance.classification));
    // the exact offset in the middle of the fragment's piece a share @p where along it
    const auto probeAt = [&](const Fragment& fragment, const double where, RS_Vector& probe) {
        const LC_OffsetCubicPiece& piece =
            fragment.pieces[std::min(fragment.pieces.size() - 1,
                                     static_cast<size_t>(where * static_cast<double>(fragment.pieces.size())))];
        const LC_OffsetBranchProvenance& p = piece.provenance;
        const double t = 0.5 * (p.sourceT0 + p.sourceT1);
        if (p.arcCentre.valid) {
            probe = p.arcCentre + RS_Vector{std::cos(t), std::sin(t)} * std::abs(d);
            return true;
        }
        OffsetJet q;
        if (computeOffsetJet(source, d, speedFloor, t, LC_CurveEvaluationSide::Interior, q) !=
            LC_CurveOffsetStatus::Ok) {
            return false;
        }
        probe = q.point;
        return true;
    };
    // Whether a fragment leaves an end on a transverse crossing towards a
    // witness of it: the distance from the witness falls below |d| at once. A
    // node is where both its curves are to within the merge tolerance, which
    // turns the direction to a witness by up to that over the distance; the
    // fragment's own foot, which it leaves along its circle, turns least.
    const double turning = std::max(std::sin(options.angleTolerance), options.tolerance.nodeMerge / std::abs(d));
    const auto leavesInwards = [&](const Fragment& fragment) {
        for (const bool atStart : {true, false}) {
            const LC_OffsetCubicPiece& piece = atStart ? fragment.pieces.front() : fragment.pieces.back();
            const LC_OffsetBranchProvenance& p = piece.provenance;
            const RS_Vector& end = atStart ? piece.bezier[0] : piece.bezier[3];
            // the way it leaves, from the exact offset: an end moved onto a node
            // keeps its control points
            const double t = atStart ? p.sourceT0 : p.sourceT1;
            RS_Vector along;
            if (p.arcCentre.valid) {
                along = RS_Vector{-std::sin(t), std::cos(t)} * ((p.sourceT1 >= p.sourceT0) ? 1.0 : -1.0);
            }
            else {
                OffsetJet q;
                if (computeOffsetJet(source, d, speedFloor, t,
                                     atStart ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left,
                                     q) != LC_CurveOffsetStatus::Ok) {
                    continue;
                }
                along = q.first;
            }
            const double speed = along.magnitude();
            if (!(speed > 0.0)) {
                continue; // at a cusp
            }
            const RS_Vector out = along * ((atStart ? 1.0 : -1.0) / speed);
            std::vector<double> rates; // of the distance from each witness, per unit length
            for (const Witness& w : witnesses) {
                const RS_Vector away = w.point - w.foot;
                if (w.point == end && away.magnitude() > 0.0) {
                    rates.push_back(dot(out, away) / away.magnitude());
                }
            }
            if (rates.size() < 2) {
                continue;
            }
            const auto own = std::min_element(rates.begin(), rates.end(), [](const double l, const double r) {
                return std::abs(l) < std::abs(r);
            });
            const double noise = std::max(turning, 2.0 * std::abs(*own));
            for (auto rate = rates.begin(); rate != rates.end(); ++rate) {
                if (rate != own && *rate < -noise) {
                    return true;
                }
            }
        }
        return false;
    };
    // A short search for a source point nearer to a probe than |d| by more than
    // evaluation: the projections it starts from find one at once where there
    // is one; to show there is none, the distance to every box would have to be
    // bounded that closely, which is costly, and is not needed.
    constexpr std::size_t searchBoxes = 64;
    std::size_t boxes = 0;
    for (Fragment& fragment : fragments) {
        if (fragment.reversed) {
            continue; // nearer than the distance throughout
        }
        double size = 0.0;
        for (const LC_OffsetCubicPiece& piece : fragment.pieces) {
            for (const RS_Vector& v : piece.bezier) {
                size = std::max(size, v.distanceTo(fragment.pieces.front().bezier[0]));
            }
        }
        if (size <= options.tolerance.nodeMerge) {
            fragment.tiny = true; // below the resolution: dropped either way
            continue;
        }
        Visibility seen = Visibility::Undecided;
        RS_Vector probe;
        for (const double where : {0.5, 0.25, 0.75}) {
            if (!probeAt(fragment, where, probe)) {
                return LC_CurveOffsetStatus::FitFailed;
            }
            seen = visibility(source, {}, probe, rho, boxes, options.maxDistanceMapBoxes);
            if (seen != Visibility::Undecided) {
                break;
            }
            if (boxes > options.maxDistanceMapBoxes) {
                return LC_CurveOffsetStatus::LimitExceeded;
            }
        }
        // Visibility changes only at the boundaries: a fragment hidden anywhere
        // is hidden throughout, though the tolerance keeps it if it is hidden by
        // less where it was probed, as a sliver past a corner, the stub of an
        // end just past one, or a fragment probed next to an end where it
        // touches the offset across.
        if (seen != Visibility::Hidden && size <= marginal && leavesInwards(fragment)) {
            seen = Visibility::Hidden;
        }
        if (seen == Visibility::Visible && (!fragment.dangling || size > marginal)) {
            for (const double where : {0.5, 0.25, 0.75}) {
                std::size_t searched = 0;
                if (probeAt(fragment, where, probe) &&
                    visibility(source, {}, probe, std::abs(d) - options.tolerance.evaluation, searched, searchBoxes) ==
                        Visibility::Hidden) {
                    seen = Visibility::Hidden;
                    break;
                }
            }
        }
        if (seen == Visibility::Undecided && !fragment.dangling) {
            return LC_CurveOffsetStatus::AmbiguousTopology;
        }
        if (seen != Visibility::Hidden && fragment.dangling) {
            // A cusp is nearer than the distance, and visibility changes only
            // at boundaries: this fragment is hidden, though by less than the
            // tolerance can show. A stretch hidden by less than tolerance h
            // spans about sqrt(2 |d| h); one much longer means a missed boundary.
            if (size > marginal) {
                return LC_CurveOffsetStatus::AmbiguousTopology;
            }
            seen = Visibility::Hidden;
        }
        fragment.keep = seen == Visibility::Visible;
    }

    // a fragment too small to keep closes up: its neighbours meet in its middle
    for (size_t f = 0; f < fragments.size(); ++f) {
        if (!fragments[f].tiny || f == 0 || f + 1 == fragments.size()) {
            continue;
        }
        RS_Vector& end = fragments[f - 1].pieces.back().bezier[3];
        RS_Vector& start = fragments[f + 1].pieces.front().bezier[0];
        if (end == fragments[f].pieces.front().bezier[0] && start == fragments[f].pieces.back().bezier[3]) {
            const RS_Vector middle = (end + start) * 0.5;
            end = middle;
            start = middle;
        }
    }

    // what remains, chained where one fragment ends on the next one's start
    std::vector<LC_OffsetBranch> kept;
    size_t removed = 0;
    for (Fragment& fragment : fragments) {
        if (!fragment.keep) {
            ++removed;
            continue;
        }
        if (!kept.empty() && kept.back().cubicPieces.back().bezier[3] == fragment.pieces.front().bezier[0]) {
            kept.back().cubicPieces.insert(kept.back().cubicPieces.end(), fragment.pieces.begin(),
                                           fragment.pieces.end());
            continue;
        }
        LC_OffsetBranch branch;
        branch.cubicPieces = std::move(fragment.pieces);
        kept.push_back(std::move(branch));
    }
    if (kept.size() > 1 && kept.back().cubicPieces.back().bezier[3] == kept.front().cubicPieces.front().bezier[0]) {
        std::vector<LC_OffsetCubicPiece>& wrapped = kept.back().cubicPieces;
        wrapped.insert(wrapped.end(), kept.front().cubicPieces.begin(), kept.front().cubicPieces.end());
        kept.front().cubicPieces = std::move(wrapped);
        kept.pop_back();
    }
    result.removedIntervals += removed;
    // a loop that trimming closed, as a lens beside a piece apart from it, which
    // leaves a node and comes back to it, or a closed offset trimming left whole
    for (LC_OffsetBranch& loop : kept) {
        if (loop.cubicPieces.back().bezier[3] == loop.cubicPieces.front().bezier[0] &&
            (result.removedIntervals > 0 || branches.front().closed)) {
            loop.closed = true;
        }
    }
    branches = std::move(kept);
    return LC_CurveOffsetStatus::Ok;
}

// ---------------------------------------------------------------------------
// Region boundary (plan 5.13)
// ---------------------------------------------------------------------------


} // namespace LC_CurveOffsetInternal
