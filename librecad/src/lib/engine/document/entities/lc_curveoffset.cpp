/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org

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

#include "lc_curveoffset.h"
#include "lc_curveoffsetinternal.h"
#include "lc_curveoffsetengine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>

#include "lc_curvejet.h"
#include "lc_hyperbola.h"
#include "lc_offsetcurve.h"
#include "lc_offsetresultcheck.h"
#include "lc_offsetsource.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_spline.h"

using namespace LC_CurveOffsetInternal;

namespace LC_CurveOffsetInternal {

constexpr double kMaxToleranceToOffsetRatio = 0.1;

bool computeScale(const OffsetSource& source, const double distanceMagnitude, SourceScale& scale) {
    const std::vector<RS_Vector>& hull = source.hull();
    if (hull.empty() || !std::isfinite(distanceMagnitude)) {
        return false;
    }
    RS_Vector lo = hull.front();
    RS_Vector hi = hull.front();
    double coordinate = 0.0;
    for (const RS_Vector& v : hull) {
        if (!isFinite(v)) {
            return false;
        }
        lo = RS_Vector::minimum(lo, v);
        hi = RS_Vector::maximum(hi, v);
        coordinate = std::max({coordinate, std::abs(v.x), std::abs(v.y)});
    }
    const double diagonal = std::hypot(hi.x - lo.x, hi.y - lo.y);
    scale.feature = std::max(diagonal, std::abs(distanceMagnitude));
    scale.coordinate = std::max(coordinate, scale.feature);
    scale.numericFloor = 64.0 * g_eps * std::max(scale.coordinate, std::numeric_limits<double>::min());
    scale.tangentFloor = 64.0 * g_eps * std::max(scale.feature, std::numeric_limits<double>::min());
    return std::isfinite(scale.feature) && std::isfinite(scale.coordinate) && scale.feature > 0.0;
}

double defaultGeometryTolerance(const SourceScale& scale, const double distanceMagnitude, const double relativeFactor) {
    // Do not let a scale-relative tolerance swallow the requested offset itself.
    const double requested = std::min(relativeFactor * scale.feature, kMaxToleranceToOffsetRatio * std::abs(distanceMagnitude));
    return std::isfinite(requested) && requested > scale.numericFloor ? requested : std::numeric_limits<double>::quiet_NaN();
}

bool isPlanar(const OffsetSource& source, const double numericFloor) {
    const std::vector<RS_Vector>& hull = source.hull();
    return std::all_of(hull.begin(), hull.end(),
                       [numericFloor](const RS_Vector& v) { return std::abs(v.z) <= numericFloor; });
}

bool isPositiveFinite(const double v) {
    return std::isfinite(v) && v > 0.0;
}

bool validDirectOptions(const LC_CurveOffsetOptions& o) {
    const LC_CurveOffsetTolerances& t = o.tolerance;
    return (o.mode == LC_CurveOffsetMode::Direct || o.mode == LC_CurveOffsetMode::Trimmed ||
            (o.mode == LC_CurveOffsetMode::RegionBoundary &&
             (o.fillRule == LC_CurveFillRule::NonZero || o.fillRule == LC_CurveFillRule::EvenOdd))) &&
           isPositiveFinite(t.requestedGeometry) &&
           isPositiveFinite(t.evaluation) && isPositiveFinite(t.fit) && isPositiveFinite(t.nodeMerge) &&
           isPositiveFinite(t.parameter) && isPositiveFinite(t.rootResidual) &&
           isPositiveFinite(t.classification) && isPositiveFinite(o.angleTolerance) && o.angleTolerance < M_PI &&
           o.sourceRoundoff >= 0.0 && o.sourceRoundoff <= t.evaluation &&
           o.maxSubdivisionDepth > 0 && o.maxSamples > 0 && o.maxOutputBranches > 0 && o.maxIntersectionPairs > 0 &&
           o.maxDistanceMapBoxes > 0 && o.maxArrangementEdges > 0 && o.maxArrangementFaces > 0;
}

// ---------------------------------------------------------------------------
// Stationary stretches: repeated control points
// ---------------------------------------------------------------------------
/**
 * The source without its stationary stretches: the spans over which it does
 * not move, as between repeated control points, and about each point where
 * its tangent vanishes, the stretch from it over which the curve moves less
 * than a sixteenth of the merge tolerance. What is left keeps its parameter,
 * shifted down past each cut, so that the engine sees a curve with a tangent
 * everywhere and a cut as a break, where the tangents on either side meet as
 * at a join of spans: smoothly where the vanishing tangent's limit is the
 * same from both sides, at a corner where it is not. Either way what was cut
 * is a point to within the tolerance, and its offset the arc of radius |d|
 * about it that such a corner gets, or a gap below the merge tolerance.
 * sourceParameter() maps the engine's parameters back.
 */
class RegularSource final : public OffsetSource {
public:
    /**
     * The regular part of @p base into @p out, or nothing (@p out empty) when
     * no stretch needs cutting. A cut is also kept short enough that the
     * offset at @p radius (zero if unknown) turns about it by less than a
     * quarter of the merge tolerance, so that a vanishing tangent whose limit
     * is the same from both sides leaves a smooth join, where rounding allows
     * the tangent next to it to be known that well. UndefinedTangent
     * where no direction can be found: the source is stationary throughout,
     * or a vanishing tangent has not recovered by the end of a cut.
     */
    static LC_CurveOffsetStatus make(const OffsetSource& base, const SourceScale& scale,
                                     const LC_CurveOffsetTolerances& tolerance, const double radius,
                                     std::unique_ptr<RegularSource>& out) {
        out.reset();
        const std::vector<double>& breaks = base.breaks();
        const double still = tolerance.nodeMerge / 16.0;
        // how far the curve moves over [a, b] inside one span, at most: its box's diagonal
        const auto motion = [&base](const double a, const double b) {
            LC_CurveJetBounds c;
            if (!(a < b) || !base.boundJet(a, b, c)) {
                return std::numeric_limits<double>::infinity();
            }
            return std::hypot(c.x.width(), c.y.width());
        };
        const auto speed = [&base](const double t, const LC_CurveEvaluationSide side) {
            LC_CurveJet c;
            return base.jet(t, side, c) ? c.first.magnitude() : std::numeric_limits<double>::quiet_NaN();
        };
        // The longest stretch from u towards `other`, in one span, over which
        // the curve moves less than still, and its offset, as far as the
        // tangent is known, turns about it by less than a quarter of the merge
        // tolerance: the tangent turns about as much over the stretch's first
        // half as over its second.
        const auto reach = [&](const double u, const double other) {
            const double width = std::abs(other - u);
            const auto at = [&](const double h) {
                return (h >= width) ? other : (other > u) ? u + h : u - h;
            };
            // from inside the stretch
            const LC_CurveEvaluationSide inward =
                (other > u) ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right;
            const auto moves = [&](const double h) {
                return motion(std::min(u, at(h)), std::max(u, at(h))) <= still;
            };
            const auto turns = [&](const double h) {
                LC_CurveJet half;
                LC_CurveJet end;
                return base.jet(at(0.5 * h), LC_CurveEvaluationSide::Interior, half) &&
                       base.jet(at(h), inward, end) && dot(half.first, half.first) > 0.0 &&
                       dot(end.first, end.first) > 0.0 &&
                       radius * 2.0 * angleBetweenVectors(half.first, end.first) <= 0.25 * tolerance.nodeMerge;
            };
            const auto longest = [&](const auto& keeps) {
                double lo = 0.0;
                double hi = width;
                if (keeps(hi)) {
                    return hi;
                }
                for (int iteration = 0; iteration < 80 && hi - lo > tolerance.parameter; ++iteration) {
                    const double mid = lo + 0.5 * (hi - lo);
                    (keeps(mid) ? lo : hi) = mid;
                }
                return lo;
            };
            const double h = longest([&](const double v) { return moves(v) && (radius == 0.0 || turns(v)); });
            // Rounding of an eighth of numericFloor / width in a tangent turns it
            // by that over its length, and the offset by radius times that: the
            // tangent must be long enough for that to stay within an eighth of the
            // merge tolerance. Where it is not yet, the cut runs on as far as the
            // curve moves little, and the offset rounds its turn as a corner.
            const double precise = radius * scale.tangentFloor / (width * tolerance.nodeMerge);
            return (speed(at(h), inward) >= precise) ? h : longest(moves);
        };

        std::vector<std::pair<double, double>> cuts;
        // a tangent no longer than rounding can make it in the span vanishes
        const auto vanishing = [&](const size_t span) {
            return 16.0 * scale.tangentFloor / (breaks[span + 1] - breaks[span]);
        };
        for (size_t span = 0; span + 1 < breaks.size(); ++span) {
            const double a = breaks[span];
            const double b = breaks[span + 1];
            LC_CurveJetBounds box;
            if (!base.boundJetWithProducts(a, b, box)) {
                return LC_CurveOffsetStatus::InvalidSource;
            }
            if (std::hypot(box.x.width(), box.y.width()) <= still) {
                cuts.emplace_back(a, b); // stationary throughout
                continue;
            }
            const double zero = vanishing(span);
            if (box.speedSquared().lo() > zero * zero) {
                continue; // a tangent throughout, as most spans prove at once
            }
            const auto vanishes = [&](const double v) {
                return !(v > zero);
            };
            if (vanishes(speed(a, LC_CurveEvaluationSide::Right))) {
                cuts.emplace_back(a, a + reach(a, b));
            }
            if (vanishes(speed(b, LC_CurveEvaluationSide::Left))) {
                cuts.emplace_back(b - reach(b, a), b);
            }
            // inside the span, at a minimum of the speed: bracketed by samples, found by golden sections
            constexpr int samples = 64;
            std::array<double, samples + 1> ts{};
            std::array<double, samples + 1> vs{};
            double fastest = 0.0;
            for (int k = 0; k <= samples; ++k) {
                ts[k] = (k == samples) ? b : a + (b - a) * k / samples;
                vs[k] = speed(ts[k], (k == 0)         ? LC_CurveEvaluationSide::Right
                                     : (k == samples) ? LC_CurveEvaluationSide::Left
                                                      : LC_CurveEvaluationSide::Interior);
                if (!std::isfinite(vs[k])) {
                    return LC_CurveOffsetStatus::InvalidSource;
                }
                fastest = std::max(fastest, vs[k]);
            }
            for (int k = 0; k <= samples; ++k) {
                // A polynomial span's speed that dips to zero between samples
                // 1/64 of the span apart is below an eighth of its largest there.
                const bool minimum = (k == 0 || vs[k] < vs[k - 1]) && (k == samples || vs[k] <= vs[k + 1]);
                if (!minimum || vs[k] > fastest / 8.0) {
                    continue;
                }
                double lo = ts[std::max(k, 1) - 1];
                double hi = ts[std::min(k + 1, samples)];
                constexpr double golden = 0.3819660112501051;
                double x1 = lo + golden * (hi - lo);
                double x2 = hi - golden * (hi - lo);
                double f1 = speed(x1, LC_CurveEvaluationSide::Interior);
                double f2 = speed(x2, LC_CurveEvaluationSide::Interior);
                for (int iteration = 0; iteration < 100 && x1 < x2; ++iteration) {
                    if (f1 <= f2) {
                        hi = x2;
                        x2 = x1;
                        f2 = f1;
                        x1 = lo + golden * (hi - lo);
                        f1 = speed(x1, LC_CurveEvaluationSide::Interior);
                    }
                    else {
                        lo = x1;
                        x1 = x2;
                        f1 = f2;
                        x2 = hi - golden * (hi - lo);
                        f2 = speed(x2, LC_CurveEvaluationSide::Interior);
                    }
                }
                const double t = (f1 <= f2) ? x1 : x2;
                if (t > a && t < b && vanishes(std::min(f1, f2))) {
                    cuts.emplace_back(t - reach(t, a), t + reach(t, b));
                }
            }
        }
        if (cuts.empty()) {
            return LC_CurveOffsetStatus::Ok;
        }

        // the stretches left between the cuts, each inside one span
        std::sort(cuts.begin(), cuts.end());
        std::vector<Part> parts;
        size_t next = 0;
        double cutTo = -std::numeric_limits<double>::infinity();
        for (size_t span = 0; span + 1 < breaks.size(); ++span) {
            double from = breaks[span];
            const double to = breaks[span + 1];
            while (true) {
                from = std::max(from, cutTo);
                if (next < cuts.size() && cuts[next].first < to) {
                    if (cuts[next].first > from) {
                        parts.push_back({from, cuts[next].first, span});
                    }
                    cutTo = std::max(cutTo, cuts[next].second);
                    ++next;
                    continue;
                }
                break;
            }
            if (from < to) {
                parts.push_back({from, to, span});
            }
        }
        // a stretch that moves no more than a cut is cut too
        parts.erase(std::remove_if(parts.begin(), parts.end(),
                                   [&](const Part& p) { return motion(p.lo, p.hi) <= still; }),
                    parts.end());
        if (parts.empty()) {
            return LC_CurveOffsetStatus::UndefinedTangent; // it never moves: no direction anywhere
        }
        for (const Part& p : parts) {
            // where a cut ends, the tangent must have recovered
            const double zero = vanishing(p.span);
            if (!(speed(p.lo, LC_CurveEvaluationSide::Right) > zero) ||
                !(speed(p.hi, LC_CurveEvaluationSide::Left) > zero)) {
                return LC_CurveOffsetStatus::UndefinedTangent;
            }
        }

        // the engine's parameter: the source's up to the first cut, shifted down past each
        std::unique_ptr<RegularSource> regular{new RegularSource{base}};
        regular->m_parts = std::move(parts);
        regular->m_breaks.push_back(regular->m_parts.front().lo);
        for (size_t k = 0; k < regular->m_parts.size(); ++k) {
            const Part& p = regular->m_parts[k];
            const double s0 = regular->m_breaks.back();
            const double shift = p.lo - s0;
            const double s1 = (shift == 0.0) ? p.hi : p.hi - shift;
            if (!(s1 > s0)) {
                return LC_CurveOffsetStatus::UndefinedTangent;
            }
            regular->m_shift.push_back(shift);
            regular->m_breaks.push_back(s1);
        }
        out = std::move(regular);
        return LC_CurveOffsetStatus::Ok;
    }

    bool closed() const override {
        return m_base.closed();
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(const double s, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        out = LC_CurveJet{};
        size_t part = 0;
        LC_CurveEvaluationSide sourceSide = side;
        double t = 0.0;
        return locate(s, side, part, t, sourceSide) && m_base.jet(t, sourceSide, out);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        out = LC_CurveJetBounds{};
        if (!(a < b) || a < m_breaks.front() || b > m_breaks.back()) {
            return false;
        }
        const size_t part = partOf(a);
        if (b > m_breaks[part + 1]) {
            return false; // across a break
        }
        LC_CurveEvaluationSide ignored;
        const double ta = sourceParameter(part, a, ignored);
        const double tb = sourceParameter(part, b, ignored);
        // next to a cut the tangent all but vanishes: the products resolve the curvature there
        return ta < tb && m_base.boundJetWithProducts(ta, tb, out);
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_base.hull();
    }

    bool straightSegment(RS_Vector&, RS_Vector&) const override {
        return false;
    }

    bool cubicSpans() const override {
        return m_base.cubicSpans(); // its spans are parts of the base's, at the same speed
    }

    /** The source's parameter for @p s, a parameter of span @p part; exact at the span's ends. */
    double sourceParameter(const size_t part, const double s) const {
        LC_CurveEvaluationSide ignored;
        return sourceParameter(part, s, ignored);
    }

    /** The source's parameter for @p s, taken at a break as the start of the span after it. */
    double sourceParameter(const double s) const {
        size_t part = 0;
        LC_CurveEvaluationSide ignored = LC_CurveEvaluationSide::Interior;
        double t = s;
        return locate(s, LC_CurveEvaluationSide::Interior, part, t, ignored) ? t : s;
    }

    /** The source's span that holds span @p part. */
    size_t sourceSpan(const size_t part) const {
        return m_parts[std::min(part, m_parts.size() - 1)].span;
    }

private:
    /** A stretch of the source kept, inside its span. */
    struct Part {
        double lo;
        double hi;
        size_t span;
    };

    explicit RegularSource(const OffsetSource& base)
        : m_base{base} {
    }

    /** The span holding @p s, the later one at a break. */
    size_t partOf(const double s) const {
        const auto at = std::upper_bound(m_breaks.begin(), m_breaks.end(), s);
        const auto index = static_cast<size_t>(std::max<std::ptrdiff_t>(1, at - m_breaks.begin())) - 1;
        return std::min(index, m_parts.size() - 1);
    }

    /**
     * The source's parameter for @p s in span @p part, exact at the span's
     * ends, and the side to evaluate it from so as to stay inside the span.
     */
    double sourceParameter(const size_t part, const double s, LC_CurveEvaluationSide& side) const {
        const Part& p = m_parts[part];
        double t = 0.0;
        if (s <= m_breaks[part]) {
            t = p.lo;
        }
        else if (s >= m_breaks[part + 1]) {
            t = p.hi;
        }
        else {
            t = std::clamp(s + m_shift[part], p.lo, p.hi);
        }
        side = (t == p.lo) ? LC_CurveEvaluationSide::Right
               : (t == p.hi) ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Interior;
        return t;
    }

    /** Where the engine's @p s, from @p side, lies in the source: its span, parameter and side there. */
    bool locate(double s, LC_CurveEvaluationSide side, size_t& part, double& t,
                LC_CurveEvaluationSide& sourceSide) const {
        const double front = m_breaks.front();
        const double back = m_breaks.back();
        // a parameter computed from the domain ends can miss them by a few ulps
        const double slack = 4.0 * g_eps * std::max({std::abs(front), std::abs(back), back - front});
        if (!std::isfinite(s) || s < front - slack || s > back + slack) {
            return false;
        }
        s = std::clamp(s, front, back);
        if (side == LC_CurveEvaluationSide::Interior) {
            side = (s < back) ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
        }
        if ((side == LC_CurveEvaluationSide::Right && s == back) ||
            (side == LC_CurveEvaluationSide::Left && s == front)) {
            return false;
        }
        part = partOf(s);
        if (side == LC_CurveEvaluationSide::Left && s == m_breaks[part]) {
            --part; // the end of the span before
        }
        t = sourceParameter(part, s, sourceSide);
        return true;
    }

    const OffsetSource& m_base;
    std::vector<Part> m_parts;
    /** The engine's breaks: span k runs from m_breaks[k] to m_breaks[k + 1] and is m_parts[k]. */
    std::vector<double> m_breaks;
    /** The source's parameter less the engine's, in each span. */
    std::vector<double> m_shift;
};

} // namespace LC_CurveOffsetInternal

namespace {

/**
 * The branches' pieces and the offset's nodes in the source's own parameters
 * and spans, from those of its regular part; a round corner's arcs keep their
 * angles.
 */
void toSourceParameters(const RegularSource& regular, std::vector<LC_OffsetBranch>& branches,
                        std::vector<LC_ParametricIntersection>& intersections) {
    for (LC_OffsetBranch& branch : branches) {
        for (LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            LC_OffsetBranchProvenance& p = piece.provenance;
            if (p.arcCentre.valid) {
                continue;
            }
            p.sourceT0 = regular.sourceParameter(p.sourceSpan, p.sourceT0);
            p.sourceT1 = regular.sourceParameter(p.sourceSpan, p.sourceT1);
            p.sourceSpan = regular.sourceSpan(p.sourceSpan);
        }
    }
    for (LC_ParametricIntersection& x : intersections) {
        x.parameterA = regular.sourceParameter(x.parameterA);
        x.parameterB = regular.sourceParameter(x.parameterB);
    }
}

} // namespace

namespace LC_CurveOffset {

bool isSupportedSource(const RS_Entity& source) {
    return dynamic_cast<const RS_Spline*>(&source) != nullptr ||
           dynamic_cast<const LC_SplinePoints*>(&source) != nullptr ||
           dynamic_cast<const LC_Hyperbola*>(&source) != nullptr || dynamic_cast<const RS_Ellipse*>(&source) != nullptr;
}

double relativeOffsetTolerance(const RS_Entity& source) {
    return dynamic_cast<const RS_Ellipse*>(&source) != nullptr ? kEllipseRelativeOffsetTolerance
                                                             : kDefaultRelativeOffsetTolerance;
}

double toleranceFor(const RS_Entity& source, const double distanceMagnitude, const double relativeFactor,
                    double* scaleTolerance) {
    const std::unique_ptr<OffsetSource> adapter = makeSource(source);
    SourceScale scale;
    if (adapter == nullptr || !isPositiveFinite(distanceMagnitude) || !isPositiveFinite(relativeFactor) ||
        !computeScale(*adapter, distanceMagnitude, scale) || adapter->breaks().size() < 2) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (scaleTolerance) *scaleTolerance = relativeFactor * scale.feature;
    const double requested = defaultGeometryTolerance(scale, distanceMagnitude, relativeFactor);
    return std::isfinite(requested) && requested > 0.0
               ? requested : std::numeric_limits<double>::quiet_NaN();
}

LC_CurveOffsetOptions makeDirectOptions(const RS_Entity& source, const double distanceMagnitude,
                                        const double requestedTolerance) {
    const std::unique_ptr<OffsetSource> adapter = makeSource(source);
    SourceScale scale;
    if (adapter == nullptr || !isPositiveFinite(distanceMagnitude) ||
        !computeScale(*adapter, distanceMagnitude, scale) || adapter->breaks().size() < 2) {
        return {};
    }
    const auto* polyline = dynamic_cast<const RS_Polyline*>(&source);
    const auto* polylineAdapter = dynamic_cast<const PolylineOffsetSource*>(adapter.get());
    if (polyline != nullptr && polylineAdapter != nullptr &&
        scale.coordinate > 16.0 * scale.feature &&
        std::hypot(polyline->getStartpoint().x, polyline->getStartpoint().y) > 16.0 * scale.feature) {
        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
        const auto* polylineData = sourceGeometry
            ? std::get_if<LC_OffsetPolylineData>(&sourceGeometry->value)
            : nullptr;
        if (polylineData != nullptr &&
            LC_OffsetSourceDetail::hasNoNonAdjacentSegmentIntersections(*polylineData)) {
            std::unique_ptr<RS_Entity> localEntity{source.clone()};
            auto* localPolyline = dynamic_cast<RS_Polyline*>(localEntity.get());
            if (localPolyline == nullptr || !isFinite(polyline->getStartpoint())) return {};
            localPolyline->move({-polyline->getStartpoint().x, -polyline->getStartpoint().y});
            auto local = makeDirectOptions(*localPolyline, distanceMagnitude, requestedTolerance);
            // Two rounded endpoints can shift the measured width by one
            // coordinate step per axis, even after translation to the origin.
            const double step = scale.coordinate - std::nextafter(scale.coordinate, 0.0);
            local.sourceRoundoff = std::min(local.tolerance.evaluation, std::hypot(step, step));
            return local;
        }
    }
    const double relative = dynamic_cast<const RS_Ellipse*>(&source) != nullptr ? kEllipseRelativeOffsetTolerance
                                                                                 : kDefaultRelativeOffsetTolerance;
    const double requested = (requestedTolerance > 0.0)
                                 ? requestedTolerance
                                 : defaultGeometryTolerance(scale, distanceMagnitude, relative);
    if (!std::isfinite(requested) || !(requested > scale.numericFloor)) {
        return {}; // no tolerance the arithmetic can honour at this scale
    }
    LC_CurveOffsetOptions options;
    LC_CurveOffsetTolerances& t = options.tolerance;
    t.requestedGeometry = requested;
    t.evaluation = std::max(8.0 * g_eps * scale.coordinate, std::min(requested / 8.0, requested * 0.05));
    t.nodeMerge = std::min(requested * 0.10, requested - t.evaluation);
    t.fit = requested - t.evaluation - t.nodeMerge;
    t.classification = std::max(t.evaluation + t.nodeMerge, requested * 0.25);
    t.rootResidual = t.evaluation;
    const std::vector<double>& breaks = adapter->breaks();
    const double t0 = breaks.front();
    const double t1 = breaks.back();
    t.parameter = 16.0 * g_eps * std::max({std::abs(t0), std::abs(t1), t1 - t0});
    if (!isPositiveFinite(t.fit) || !isPositiveFinite(t.nodeMerge) || !isPositiveFinite(t.parameter)) {
        return {};
    }
    options.angleTolerance = kDefaultOffsetAngleTolerance;
    options.maxSubdivisionDepth = kDefaultMaxSubdivisionDepth;
    if (const auto* parabola = dynamic_cast<const LC_Parabola*>(&source)) {
        const auto& controls = parabola->getData().m_controlPoints;
        const RS_Vector chord = controls[2] - controls[0];
        const double chordLength = chord.magnitude();
        if (std::isfinite(chordLength) && chordLength > 0.0) {
            const RS_Vector unitChord = chord / chordLength;
            const RS_Vector control = controls[1] - controls[0];
            const double normalizedFlatness =
                std::abs(unitChord.x * control.y - unitChord.y * control.x) /
                chordLength;
            if (std::isfinite(normalizedFlatness) &&
                normalizedFlatness <= std::sqrt(g_eps)) {
                // Nearly collinear Bezier controls can produce small curvature
                // changes that need extra bounded fit refinement.
                options.maxSubdivisionDepth += 16;
            }
        }
    }
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source); ellipse != nullptr && std::abs(ellipse->getData().ratio) < 0.01) {
        // High eccentricity can need extra fit subdivision near the major-axis
        // vertices; the shared sample and output budgets still bound the work.
        options.maxSubdivisionDepth += 12;
    }
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source); spline != nullptr) {
        const std::vector<double>& weights = spline->getData().weights;
        if (!weights.empty()) {
            const auto [minimum, maximum] = std::minmax_element(weights.begin(), weights.end());
            if (*minimum > 0.0 && *maximum / *minimum >= 1e8) {
                // Strong rational conditioning can concentrate offset curvature
                // next to a cusp. Extra depth is bounded by the unchanged sample
                // and output budgets; positional tolerances are not relaxed.
                options.maxSubdivisionDepth += 20;
            }
        }
    }
    options.maxSamples = kDefaultMaxSamples;
    options.maxOutputBranches = kDefaultMaxOutputBranches;
    // not used by Direct, but part of a complete options object
    options.maxIntersectionPairs = kDefaultMaxIntersectionPairs;
    options.maxDistanceMapBoxes = 65536;
    options.maxArrangementEdges = 65536;
    options.maxArrangementFaces = 65536;
    return options;
}

LC_CurveOffsetOptions makeOffsetOptions(const RS_Entity& source, const double distanceMagnitude,
                                        const double requestedTolerance) {
    LC_CurveOffsetOptions options = makeDirectOptions(source, distanceMagnitude, requestedTolerance);
    // A reversed child can prevent capture in the local frame of a distant
    // drawing. Retry with the same ordered source used by exact trimming.
    if (const auto* path = dynamic_cast<const RS_Polyline*>(&source); path && !validDirectOptions(options)) {
        if (const auto ordered = normalizedPolyline(*path))
            options = makeDirectOptions(*ordered, distanceMagnitude, requestedTolerance);
    }
    options.mode = LC_CurveOffsetMode::Trimmed;
    return options;
}

LC_CurveOffsetRequest makeDirectionRequest(const RS_Vector& directionPoint, const double distanceMagnitude) {
    LC_CurveOffsetRequest request;
    request.side = LC_CurveOffsetSide::FromDirectionPoint;
    request.directionPoint = directionPoint;
    request.distanceMagnitude = distanceMagnitude;
    return request;
}

LC_CurveOffsetRequest makeSideRequest(const LC_CurveOffsetSide side, const double distanceMagnitude) {
    LC_CurveOffsetRequest request;
    request.side = side;
    request.distanceMagnitude = distanceMagnitude;
    return request;
}

LC_OffsetSideResolution resolveSide(const RS_Entity& source, const RS_Vector& directionPoint,
                                    const LC_CurveOffsetOptions& options) {
    LC_OffsetSideResolution result;
    if (!validDirectOptions(options) || options.mode == LC_CurveOffsetMode::RegionBoundary) {
        result.status = LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    const std::unique_ptr<OffsetSource> adapter = makeSource(source);
    SourceScale scale;
    if (adapter == nullptr || adapter->breaks().size() < 2 || !computeScale(*adapter, 0.0, scale)) {
        return result;
    }
    std::unique_ptr<RegularSource> regular;
    const LC_CurveOffsetStatus cut = RegularSource::make(*adapter, scale, options.tolerance, 0.0, regular);
    if (cut != LC_CurveOffsetStatus::Ok) {
        result.status = cut;
        return result;
    }
    if (regular == nullptr) {
        return resolveSideImpl(*adapter, directionPoint, options.tolerance);
    }
    result = resolveSideImpl(*regular, directionPoint, options.tolerance);
    for (double& t : result.occurrences) {
        t = regular->sourceParameter(t);
    }
    return result;
}

// Test the original outline. Removing stationary stretches can move both ends of a valid seam.
static bool closedAreaOutline(const RS_Entity& source, const OffsetSource& curve, double numericFloor) {
    if (!curve.closed()) return false;
    if (dynamic_cast<const RS_Polyline*>(&source)) return true; // Every stored joint was checked.
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) {
        const auto& data = spline->getData();
        // At a full interior knot the two limits are adjacent controls, even for rational splines.
        for (std::size_t i = data.degree + 1; i + data.degree < data.controlPoints.size(); ++i) {
            if (data.knotslist[i] != data.knotslist[i + data.degree]) continue;
            const auto& a = data.controlPoints[i - 1];
            const auto& b = data.controlPoints[i];
            if (a.x != b.x || a.y != b.y || a.z != b.z) return false;
        }
    }
    LC_CurveJet first, last;
    return curve.jet(curve.breaks().front(), LC_CurveEvaluationSide::Right, first) &&
           curve.jet(curve.breaks().back(), LC_CurveEvaluationSide::Left, last) &&
           first.point.distanceTo(last.point) <= numericFloor;
}

// A non-null fallback requests classification only, even when the fallback point is invalid.
static LC_CurveOffsetGeometryResult buildBranches(
    const RS_Entity& source, const LC_CurveOffsetRequest& request, const LC_CurveOffsetOptions& options,
    const LC_OffsetSourceBudget& budget, LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics,
    const RS_Vector* regionFallback) {
    if (cuspDiagnostics != nullptr) {
        *cuspDiagnostics = {};
    }
    LC_CurveOffsetGeometryResult result;
    if (!validDirectOptions(options) || !isValidOffsetBudget(budget)) {
        result.status = LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    if (!isPositiveFinite(request.distanceMagnitude)) {
        result.status = LC_CurveOffsetStatus::InvalidDistance;
        return result;
    }
    if (request.side != LC_CurveOffsetSide::Left && request.side != LC_CurveOffsetSide::Right &&
        (request.side != LC_CurveOffsetSide::FromDirectionPoint || !isFinite(request.directionPoint))) {
        result.status = LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    if (const auto* points = dynamic_cast<const LC_SplinePoints*>(&source);
        points && !LC_OffsetSourceDetail::fitPointChordsWellConditioned(points->getData())) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }
    if (const auto* points = dynamic_cast<const LC_SplinePoints*>(&source);
        points && points->getData().fitTangentsConstrained) {
        bool limitExceeded = false;
        if (!points->fitTangentsMatchCurve(
                LC_CurveOffsetInternal::MaxQuadraticFitPointSegmentChecks, limitExceeded)) {
            result.status = limitExceeded ? LC_CurveOffsetStatus::LimitExceeded
                                          : LC_CurveOffsetStatus::InvalidSource;
            return result;
        }
    }
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source);
        spline && spline->getData().fitTangentsConstrained &&
        !spline->fitTangentsMatchCurve()) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }

    const std::unique_ptr<OffsetSource> adapter = makeSource(source);
    SourceScale scale;
    if (adapter == nullptr || adapter->breaks().size() < 2 ||
        !computeScale(*adapter, request.distanceMagnitude, scale)) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }
    const auto restoreWorldFrame = [](LC_CurveOffsetGeometryResult& geometry, const RS_Vector& origin) {
        for (LC_OffsetBranch& branch : geometry.branches) {
            for (LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                for (RS_Vector& point : piece.bezier) point += origin;
                if (piece.provenance.arcCentre.valid) piece.provenance.arcCentre += origin;
            }
        }
        for (LC_ParametricIntersection& intersection : geometry.intersections)
            intersection.point += origin;
        auto& diagnostics = geometry.intersectionDiagnostics;
        if (diagnostics.cycleAssemblyOpenEnd.valid) diagnostics.cycleAssemblyOpenEnd += origin;
        if (diagnostics.cycleAssemblyNearestStart.valid) diagnostics.cycleAssemblyNearestStart += origin;
    };
    const auto buildLocal = [&](const RS_Entity& local, const RS_Vector& origin) {
        LC_CurveOffsetOptions localOptions = options;
        const auto recalibrated = makeDirectOptions(local, request.distanceMagnitude,
                                                     options.tolerance.requestedGeometry);
        if (!validDirectOptions(recalibrated)) {
            LC_CurveOffsetGeometryResult invalid;
            invalid.status = LC_CurveOffsetStatus::InvalidRequest;
            return invalid;
        }
        localOptions.tolerance = recalibrated.tolerance;
        LC_CurveOffsetRequest localRequest = request;
        if (localRequest.side == LC_CurveOffsetSide::FromDirectionPoint)
            localRequest.directionPoint -= origin;
        const RS_Vector fallback = regionFallback && isFinite(*regionFallback)
                                       ? *regionFallback - origin : RS_Vector{false};
        auto geometry = buildBranches(local, localRequest, localOptions, budget, cuspDiagnostics,
                                      regionFallback ? &fallback : nullptr);
        restoreWorldFrame(geometry, origin);
        return geometry;
    };
    const auto* polyline = dynamic_cast<const RS_Polyline*>(&source);
    const auto* polylineAdapter = dynamic_cast<const PolylineOffsetSource*>(adapter.get());
    bool localizeSimplePolyline = false;
    if (polyline != nullptr && polylineAdapter != nullptr &&
        scale.coordinate > 16.0 * scale.feature &&
        std::hypot(polyline->getStartpoint().x, polyline->getStartpoint().y) >
            16.0 * scale.feature) {
        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
        const auto* polylineData = sourceGeometry
            ? std::get_if<LC_OffsetPolylineData>(&sourceGeometry->value)
            : nullptr;
        localizeSimplePolyline = polylineData != nullptr &&
            LC_OffsetSourceDetail::hasNoNonAdjacentSegmentIntersections(*polylineData);
    }
    if (localizeSimplePolyline) {
        const RS_Vector origin = polyline->getStartpoint();
        if (!isFinite(origin)) {
            result.status = LC_CurveOffsetStatus::InvalidSource;
            return result;
        }
        std::unique_ptr<RS_Entity> localEntity{source.clone()};
        auto* localPolyline = dynamic_cast<RS_Polyline*>(localEntity.get());
        if (localPolyline == nullptr) {
            result.status = LC_CurveOffsetStatus::InvalidSource;
            return result;
        }
        localPolyline->move({-origin.x, -origin.y});

        return buildLocal(*localPolyline, origin);
    }
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source)) {
        const RS_Vector origin = ellipse->getCenter();
        if (std::abs(ellipse->getData().ratio) >= 0.001 &&
            std::abs(ellipse->getData().ratio) < 0.01 &&
            std::hypot(origin.x, origin.y) > 16.0 * scale.feature) {
            std::unique_ptr<RS_Entity> localEntity{source.clone()};
            auto* localEllipse = dynamic_cast<RS_Ellipse*>(localEntity.get());
            if (localEllipse == nullptr || !isFinite(origin)) {
                result.status = LC_CurveOffsetStatus::InvalidSource;
                return result;
            }
            localEllipse->move({-origin.x, -origin.y});
            return buildLocal(*localEllipse, origin);
        }
    }
    if (!isPlanar(*adapter, scale.numericFloor)) {
        result.status = LC_CurveOffsetStatus::UnsupportedNonPlanar;
        return result;
    }
    if (options.mode == LC_CurveOffsetMode::RegionBoundary && !closedAreaOutline(source, *adapter, scale.numericFloor)) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }
    // the engine offsets the source without its stationary stretches, if it has any
    std::unique_ptr<RegularSource> regular;
    const LC_CurveOffsetStatus cut =
        RegularSource::make(*adapter, scale, options.tolerance, request.distanceMagnitude, regular);
    if (cut != LC_CurveOffsetStatus::Ok) {
        result.status = cut;
        return result;
    }
    const OffsetSource& curve = (regular != nullptr) ? static_cast<const OffsetSource&>(*regular) : *adapter;

    if (options.mode == LC_CurveOffsetMode::RegionBoundary) {
        // grow from a point outside the region, shrink from one inside
        bool dilate = request.side == LC_CurveOffsetSide::Right;
        if (request.side == LC_CurveOffsetSide::FromDirectionPoint) {
            int winding = 0;
            std::size_t boxes = 0;
            const auto classify = [&](const RS_Vector& point) {
                return windingNumber(curve, point, winding, boxes, options.maxDistanceMapBoxes,
                                     options.tolerance.classification);
            };
            result.status = classify(request.directionPoint);
            if (result.status == LC_CurveOffsetStatus::AmbiguousSide && regionFallback && isFinite(*regionFallback))
                result.status = classify(*regionFallback);
            if (result.status != LC_CurveOffsetStatus::Ok) return result;
            dilate = !included(winding, options.fillRule);
        }
        result.signedDistance = dilate ? request.distanceMagnitude : -request.distanceMagnitude;
        if (regionFallback) return result;
        std::vector<LC_OffsetBranch> cycles;
        result.status = regionBoundary(curve, scale, request.distanceMagnitude, dilate,
                                       options, budget, cycles, result);
        if (result.status != LC_CurveOffsetStatus::Ok) return result;
        result.branches = std::move(cycles);
        if (regular != nullptr) {
            toSourceParameters(*regular, result.branches, result.intersections);
        }
        result.validationLevel = LC_OffsetValidationLevel::None;
        return result;
    }

    LC_CurveOffsetSide side = request.side;
    if (side == LC_CurveOffsetSide::FromDirectionPoint) {
        const LC_OffsetSideResolution resolution =
            resolveSideImpl(curve, request.directionPoint, options.tolerance);
        if (resolution.status != LC_CurveOffsetStatus::Ok) {
            result.status = resolution.status;
            return result;
        }
        side = resolution.side;
    }
    const double d = (side == LC_CurveOffsetSide::Left) ? request.distanceMagnitude : -request.distanceMagnitude;
    result.signedDistance = d;
    const bool trimmed = options.mode == LC_CurveOffsetMode::Trimmed;
    // Shrunk by its inradius or more, a closed curve has nothing left; within
    // the band trimming decides in, as it does. Asked of the curve itself: a
    // near-circle shrunk by about its radius barely moves anywhere, and the
    // offset could not be proved regular in any number of boxes.
    // A thin but long inset must not vanish just because the fit is loose.
    const double collapseBand = polylineAdapter
        ? std::min(options.tolerance.evaluation, std::max(scale.numericFloor, options.sourceRoundoff))
        : options.tolerance.requestedGeometry + options.tolerance.classification;
    if (trimmed && adapter->shrinksAway(d, collapseBand)) {
        result.status = LC_CurveOffsetStatus::Ok;
        return result;
    }

    // A strictly-convex polygon's Direct outward boundary is composed of
    // offset line spans and circular vertex joins. Build those exact primitives
    // directly; the materializer independently checks each emitted piece.
    if (!trimmed) {
        if (const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&curve)) {
            std::vector<RS_Vector> vertices;
            if (polyline->straightVertices(vertices)) {
                long double twiceArea = 0.0L;
                for (std::size_t i = 0; i < vertices.size(); ++i) {
                    const RS_Vector a = vertices[i] - vertices.front();
                    const RS_Vector b = vertices[(i + 1) % vertices.size()] - vertices.front();
                    twiceArea += static_cast<long double>(a.x) * b.y -
                                 static_cast<long double>(a.y) * b.x;
                }
                const bool outward = twiceArea != 0.0L &&
                    ((d > 0.0) != (twiceArea > 0.0L));
                if (outward) {
                    LC_OffsetPolylineData polygon;
                    polygon.startpoint = vertices.front();
                    polygon.endpoint = vertices.front();
                    polygon.closed = true;
                    polygon.segments.reserve(vertices.size());
                    for (std::size_t i = 0; i < vertices.size(); ++i) {
                        polygon.segments.emplace_back(
                            RS_LineData{vertices[i], vertices[(i + 1) % vertices.size()]});
                    }
                    if (LC_OffsetSourceDetail::hasNoNonAdjacentSegmentIntersections(polygon)) {
                        std::vector<LC_OffsetBranch> roundedCycle;
                        const auto roundedStatus = roundOffsetStrictlyConvexPolyline(
                            vertices, curve.breaks(), d, options, budget, roundedCycle);
                        if (roundedStatus) {
                            if (*roundedStatus != LC_CurveOffsetStatus::Ok ||
                                roundedCycle.size() > options.maxOutputBranches) {
                                result.status = *roundedStatus == LC_CurveOffsetStatus::Ok
                                    ? LC_CurveOffsetStatus::LimitExceeded : *roundedStatus;
                                return result;
                            }
                            result.branches = std::move(roundedCycle);
                            result.validationLevel = LC_OffsetValidationLevel::None;
                            result.status = LC_CurveOffsetStatus::Ok;
                            return result;
                        }
                    }
                }
            }
        }
    }

    const std::vector<double>& breaks = curve.breaks();
    const double speedFloor = scale.numericFloor / (breaks.back() - breaks.front());
    std::vector<LC_OffsetBranch> branches;
    double maxError = 0.0;
    LC_CurveOffsetStatus status =
        directBranches(curve, scale, d, options, budget, KinkPolicy::Round, branches, maxError,
                       result.exactSamples, cuspDiagnostics);
    if (status == LC_CurveOffsetStatus::Ok && trimmed) {
        std::size_t removed = 0;
        status = removeLocalLoops(curve, d, speedFloor, options, branches, removed);
        LC_CurveOffset::collapseTinyReversals(branches, options.tolerance.nodeMerge);
        // any reversed branch left is hidden throughout, and dropped before
        // noding: next to a cusp the offset's two arms are too close to tell
        // apart, far from the origin in particular
        const std::size_t before = branches.size();
        branches.erase(std::remove_if(branches.begin(), branches.end(),
                                      [](const LC_OffsetBranch& b) { return b.reversed; }),
                       branches.end());
        result.removedIntervals = removed + before - branches.size();
        if (branches.empty()) {
            result.status = LC_CurveOffsetStatus::Ok;
            return result;
        }
    }
    for (std::size_t branch = 0; branch < branches.size(); ++branch) {
        for (LC_OffsetCubicPiece& piece : branches[branch].cubicPieces) {
            piece.provenance.nodingBranch = branch;
        }
    }
    if (status == LC_CurveOffsetStatus::Ok && (options.nodeIntersections || trimmed) && !branches.front().straight) {
        status = nodeBranches(curve, d, speedFloor, options, branches, result);
    }
    if (status == LC_CurveOffsetStatus::Ok && trimmed) {
        status = trimBranches(curve, scale, d, options, branches, result);
    }
    if (status != LC_CurveOffsetStatus::Ok) {
        result.status = status;
        return result;
    }
    result.maxObservedError = maxError;
    size_t pieces = 0;
    for (const LC_OffsetBranch& branch : branches) {
        pieces += branch.cubicPieces.size();
    }
    if (pieces > budget.maxCubicPieces) {
        result.status = LC_CurveOffsetStatus::LimitExceeded;
        return result;
    }
    if (branches.size() > options.maxOutputBranches) {
        result.status = LC_CurveOffsetStatus::LimitExceeded;
        return result;
    }
    result.branches = std::move(branches);
    if (regular != nullptr) {
        toSourceParameters(*regular, result.branches, result.intersections);
    }
    // the pieces were compared with the offset only at their own parameters;
    // materialization adds the independent, two-way check
    result.validationLevel = LC_OffsetValidationLevel::None;
    result.status = LC_CurveOffsetStatus::Ok;
    return result;
}

LC_CurveOffsetGeometryResult buildDirectBranches(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                                 const LC_CurveOffsetOptions& options,
                                                 const LC_OffsetSourceBudget& budget,
                                                 LC_CurveOffsetCuspIsolationDiagnostics* cuspDiagnostics) {
    return buildBranches(source, request, options, budget, cuspDiagnostics, nullptr);
}

LC_OffsetSideResolution resolveRegionSide(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                          const LC_CurveOffsetOptions& options, const RS_Vector& fallback) {
    LC_OffsetSideResolution resolution;
    if (options.mode != LC_CurveOffsetMode::RegionBoundary || request.side != LC_CurveOffsetSide::FromDirectionPoint) {
        resolution.status = LC_CurveOffsetStatus::InvalidRequest;
        return resolution;
    }
    const auto result = buildBranches(source, request, options, makeDirectSourceBudget(), nullptr, &fallback);
    resolution.status = result.status;
    if (result.status == LC_CurveOffsetStatus::Ok)
        resolution.side = result.signedDistance < 0.0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    return resolution;
}

LC_CurveOffsetMaterializationResult createEntities(const RS_Entity& source, const LC_CurveOffsetRequest& request,
                                                   const LC_CurveOffsetOptions& options,
                                                   const LC_OffsetSourceBudget& budget) {
    const LC_CurveOffsetGeometryResult geometry = buildDirectBranches(source, request, options, budget);
    if (geometry.status != LC_CurveOffsetStatus::Ok) {
        LC_CurveOffsetMaterializationResult result;
        result.status = geometry.status;
        result.sampleUnits = geometry.exactSamples;
        result.intersectionDiagnostics = geometry.intersectionDiagnostics;
        return result;
    }
    LC_CurveOffsetMaterializationResult result = materializeBranches(source, geometry, options, budget);
    if (result.intersectionDiagnostics.stage == LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::None) {
        result.intersectionDiagnostics = geometry.intersectionDiagnostics;
    }
    return result;
}

/**
 * Removes reversed branches too small to keep: a swallowtail between two
 * cusps within twice the merge tolerance, whose neighbours then meet at its
 * middle and run on as one branch; or a tail at an open end within the
 * merge tolerance, whose neighbour then ends where the offset does. Done
 * before noding, so that a crossing of the neighbours inside it is their
 * join, not a node.
 */
void collapseTinyReversals(
        std::vector<LC_OffsetBranch>& branches, const double merge,
        std::vector<LC_CurveOffsetTinyReversalCollapse>* diagnostics) {
    const auto extent = [](const LC_OffsetBranch& branch) {
        double e = 0.0;
        const RS_Vector& origin = branch.cubicPieces.front().bezier[0];
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            for (const RS_Vector& v : piece.bezier) {
                e = std::max(e, v.distanceTo(origin));
            }
        }
        return e;
    };
    for (size_t k = 0; k < branches.size() && branches.size() > 1; ++k) {
        const LC_OffsetBranch& r = branches[k];
        if (!r.reversed || r.closed) {
            continue;
        }
        const size_t n = branches.size();
        const bool cuspBefore = r.startEnd == LC_OffsetBranchEnd::Cusp;
        const bool cuspAfter = r.endEnd == LC_OffsetBranchEnd::Cusp;
        const double size = extent(r);
        if (cuspBefore && cuspAfter && size <= 2.0 * merge) {
            const size_t before = (k + n - 1) % n;
            const size_t after = (k + 1) % n;
            const RS_Vector middle = (r.cubicPieces.front().bezier[0] + r.cubicPieces.back().bezier[3]) * 0.5;
            if (diagnostics != nullptr) {
                diagnostics->push_back({
                    r.cubicPieces.front().provenance.sourceT0,
                    r.cubicPieces.back().provenance.sourceT1,
                    size,
                    r.cubicPieces.front().bezier[0],
                    r.cubicPieces.back().bezier[3],
                    middle,
                    true});
            }
            LC_OffsetBranch& a = branches[before];
            if (before == after) {
                // the only other branch closes on itself
                a.cubicPieces.back().bezier[3] = middle;
                a.cubicPieces.front().bezier[0] = middle;
                a.closed = true;
                a.startEnd = LC_OffsetBranchEnd::Free;
                a.endEnd = LC_OffsetBranchEnd::Free;
                branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(k));
                return;
            }
            LC_OffsetBranch& b = branches[after];
            a.cubicPieces.back().bezier[3] = middle;
            b.cubicPieces.front().bezier[0] = middle;
            a.cubicPieces.insert(a.cubicPieces.end(), b.cubicPieces.begin(), b.cubicPieces.end());
            a.endEnd = b.endEnd;
            for (const size_t gone : {std::max(k, after), std::min(k, after)}) {
                branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(gone));
            }
            k = static_cast<size_t>(-1); // indices moved: start over
        }
        else if (!cuspBefore && cuspAfter && size <= merge) {
            // the branch after it, which on a closed source's last branch is
            // the first one: every end of a cyclic chain is a cusp or a kink
            LC_OffsetBranch& after = branches[(k + 1) % n];
            if (diagnostics != nullptr) {
                diagnostics->push_back({
                    r.cubicPieces.front().provenance.sourceT0,
                    r.cubicPieces.back().provenance.sourceT1,
                    size,
                    r.cubicPieces.front().bezier[0],
                    r.cubicPieces.back().bezier[3],
                    r.cubicPieces.front().bezier[0],
                    false});
            }
            after.cubicPieces.front().bezier[0] = r.cubicPieces.front().bezier[0];
            after.startEnd = LC_OffsetBranchEnd::Free;
            branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(k));
            k = static_cast<size_t>(-1);
        }
        else if (cuspBefore && !cuspAfter && size <= merge) {
            LC_OffsetBranch& before = branches[(k + n - 1) % n];
            if (diagnostics != nullptr) {
                diagnostics->push_back({
                    r.cubicPieces.front().provenance.sourceT0,
                    r.cubicPieces.back().provenance.sourceT1,
                    size,
                    r.cubicPieces.front().bezier[0],
                    r.cubicPieces.back().bezier[3],
                    r.cubicPieces.back().bezier[3],
                    false});
            }
            before.cubicPieces.back().bezier[3] = r.cubicPieces.back().bezier[3];
            before.endEnd = LC_OffsetBranchEnd::Free;
            branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(k));
            k = static_cast<size_t>(-1);
        }
    }
}

std::vector<RS_Entity*> createLegacyOffset(const RS_Entity& source, const RS_Vector& coord, const double distance,
                                            const bool editable) {
    const double magnitude = std::abs(distance);
    const auto options = makeOffsetOptions(source, magnitude);
    const auto budget = makeDirectSourceBudget();
    const auto geometry = buildDirectBranches(source, makeDirectionRequest(coord, magnitude), options, budget);
    if (geometry.status != LC_CurveOffsetStatus::Ok) return {};
    auto result = materializeBranches(source, geometry, options, budget);
    if (result.status != LC_CurveOffsetStatus::Ok) return {};
    if (editable && source.rtti() != RS2::EntityOffsetCurve && result.entities.size() == 1) {
        if (const auto snapshot = LC_OffsetSourceGeometry::capture(source)) {
            auto& cache = result.entities.front();
            if (auto native = LC_OffsetCurve::adoptTrimmed(*cache, *snapshot, geometry.signedDistance,
                                                          options.tolerance.requestedGeometry))
                cache = std::move(native);
        }
    }
    std::vector<RS_Entity*> entities;
    entities.reserve(result.entities.size());
    for (auto& entity : result.entities) entities.push_back(entity.release());
    return entities;
}

std::vector<RS_Entity*> createPreviewOffset(const RS_Entity& source, const RS_Vector& coord, const double distance) {
    const double magnitude = std::abs(distance);
    LC_CurveOffsetOptions options = makeOffsetOptions(source, magnitude);
    options.maxSamples = std::max<std::size_t>(1, options.maxSamples / 8);
    options.maxIntersectionPairs = std::max<std::size_t>(1, options.maxIntersectionPairs / 8);
    LC_OffsetSourceBudget budget = makeDirectSourceBudget();
    budget.maxCubicPieces = std::max<std::size_t>(1, budget.maxCubicPieces / 8);
    budget.maxOutputEntities = std::max<std::size_t>(1, budget.maxOutputEntities / 8);
    budget.maxDeepEntities = std::max<std::size_t>(1, budget.maxDeepEntities / 8);
    LC_CurveOffsetMaterializationResult result =
        createEntities(source, makeDirectionRequest(coord, magnitude), options, budget);
    std::vector<RS_Entity*> entities;
    if (result.status == LC_CurveOffsetStatus::Ok) {
        for (std::unique_ptr<RS_Entity>& entity : result.entities) {
            entities.push_back(entity.release());
        }
    }
    return entities;
}

} // namespace LC_CurveOffset
