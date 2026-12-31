/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Offset curves for intersection queries, noding and materialization of validated branches.

#include "lc_curveoffsetengine.h"
#include "lc_curveoffsetinternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>
#include "lc_curvejet.h"
#include "lc_offsetsource.h"
#include "rs_line.h"
#include "rs_spline.h"

namespace LC_CurveOffsetInternal {



LC_CurveOffsetStatus insertOccurrences(const OffsetSource& source, const OffsetCurves& curves, const double d,
                                       const double speedFloor, const LC_CurveOffsetOptions& options,
                                       const std::vector<Occurrence>& occurrences,
                                       std::vector<LC_OffsetBranch>& branches) {
    auto insert = [&](const size_t b, const double s, const RS_Vector& node) {
        OffsetCurves::Place place;
        if (!curves.locate(b, s, place)) {
            return LC_CurveOffsetStatus::FitFailed;
        }
        const double t = place.own;
        std::vector<LC_OffsetCubicPiece>& pieces = branches[b].cubicPieces;
        for (size_t k = 0; k < pieces.size(); ++k) {
            LC_OffsetCubicPiece& piece = pieces[k];
            const LC_OffsetBranchProvenance p = piece.provenance;
            const bool arc = p.arcCentre.valid;
            // an arc's angles may run down, from sourceT0 to a smaller sourceT1
            const double lo = std::min(p.sourceT0, p.sourceT1);
            const double hi = std::max(p.sourceT0, p.sourceT1);
            if (arc != place.arc || (arc && p.arcCentre != place.centre) || t < lo || t > hi) {
                continue;
            }
            // at an end of the piece, or so close that splitting would leave nothing
            const bool atStart = piece.bezier[0].distanceTo(node) <= options.tolerance.nodeMerge;
            const bool atEnd = piece.bezier[3].distanceTo(node) <= options.tolerance.nodeMerge;
            if (atStart || atEnd || !(t > lo && t < hi)) {
                const bool start = atStart || (!atEnd && std::abs(t - p.sourceT0) <= std::abs(p.sourceT1 - t));
                // the neighbouring end moves with it, across the seam of a closed branch too
                const bool closed = branches[b].closed;
                if (start) {
                    piece.bezier[0] = node;
                    if (k > 0 || closed) {
                        pieces[(k + pieces.size() - 1) % pieces.size()].bezier[3] = node;
                    }
                }
                else {
                    piece.bezier[3] = node;
                    if (k + 1 < pieces.size() || closed) {
                        pieces[(k + 1) % pieces.size()].bezier[0] = node;
                    }
                }
                return LC_CurveOffsetStatus::Ok;
            }
            LC_OffsetCubicPiece left = piece;
            LC_OffsetCubicPiece right = piece;
            left.provenance.sourceT1 = t;
            right.provenance.sourceT0 = t;
            if (arc) {
                const double radius = std::abs(p.signedDistance);
                left.bezier = arcPiece(p.arcCentre, radius, p.sourceT0, t);
                right.bezier = arcPiece(p.arcCentre, radius, t, p.sourceT1);
                left.bezier[0] = piece.bezier[0];
                left.bezier[3] = node;
                right.bezier[0] = node;
                right.bezier[3] = piece.bezier[3];
            }
            else {
                OffsetJet q0;
                OffsetJet qt;
                OffsetJet q1;
                LC_CurveOffsetStatus status =
                    computeOffsetJet(source, d, speedFloor, p.sourceT0, LC_CurveEvaluationSide::Right, q0);
                if (status == LC_CurveOffsetStatus::Ok) {
                    status = computeOffsetJet(source, d, speedFloor, t, LC_CurveEvaluationSide::Interior, qt);
                }
                if (status == LC_CurveOffsetStatus::Ok) {
                    status = computeOffsetJet(source, d, speedFloor, p.sourceT1, LC_CurveEvaluationSide::Left, q1);
                }
                if (status != LC_CurveOffsetStatus::Ok) {
                    return status;
                }
                left.bezier = hermitePiece(piece.bezier[0], q0.first, node, qt.first, t - p.sourceT0);
                right.bezier = hermitePiece(node, qt.first, piece.bezier[3], q1.first, p.sourceT1 - t);
            }
            pieces[k] = left;
            pieces.insert(pieces.begin() + static_cast<std::ptrdiff_t>(k) + 1, right);
            return LC_CurveOffsetStatus::Ok;
        }
        return LC_CurveOffsetStatus::FitFailed; // no piece holds the parameter
    };
    for (const Occurrence& o : occurrences) {
        if (o.branch >= branches.size()) {
            return LC_CurveOffsetStatus::FitFailed;
        }
        const LC_CurveOffsetStatus status = insert(o.branch, o.t, o.point);
        if (status != LC_CurveOffsetStatus::Ok) {
            return status;
        }
    }
    return LC_CurveOffsetStatus::Ok;
}

LC_CurveOffsetStatus fromIntersectionStatus(const LC_IntersectionStatus status) {
    switch (status) {
        case LC_IntersectionStatus::Ok:
            return LC_CurveOffsetStatus::Ok;
        case LC_IntersectionStatus::AmbiguousTopology:
            return LC_CurveOffsetStatus::AmbiguousTopology;
        case LC_IntersectionStatus::LimitExceeded:
            return LC_CurveOffsetStatus::LimitExceeded;
        case LC_IntersectionStatus::InvalidInput:
            break;
    }
    return LC_CurveOffsetStatus::FitFailed;
}

/** Cubic Bezier pieces as consecutively parameterized segments of each branch. */
class PieceCurves final : public LC_ParametricCurves {
public:
    PieceCurves(const std::vector<std::vector<std::array<RS_Vector, 4>>>& branches, std::vector<std::ptrdiff_t> next)
        : m_next{std::move(next)} {
        for (size_t b = 0; b < branches.size(); ++b) {
            for (size_t i = 0; i < branches[b].size(); ++i) {
                const std::array<RS_Vector, 4>& piece = branches[b][i];
                m_segments.push_back(LC_ParametricSegment{b, static_cast<double>(i), static_cast<double>(i + 1)});
                m_pieces.push_back(piece);
            }
        }
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_next.size();
    }

    std::ptrdiff_t next(const std::size_t branch) const override {
        return m_next[branch];
    }

    LC_AnalyticLeafCertificate certifyInjective(const std::size_t segment,
                                               const LC_Interval& parameter) const override {
        if (segment >= m_pieces.size() || !parameter.isValid() ||
            parameter.lo() < m_segments[segment].t0 || parameter.hi() > m_segments[segment].t1) {
            return {};
        }
        const auto& p = m_pieces[segment];
        if (!std::all_of(p.begin(), p.end(), [](const RS_Vector& point) { return isFinite(point); })) return {};
        const auto monotone = [&](const bool useX) {
            bool nondecreasing = true;
            bool nonincreasing = true;
            bool changes = false;
            for (std::size_t i = 1; i < m_pieces[segment].size(); ++i) {
                const double a = useX ? m_pieces[segment][i - 1].x : m_pieces[segment][i - 1].y;
                const double b = useX ? m_pieces[segment][i].x : m_pieces[segment][i].y;
                if (!std::isfinite(a) || !std::isfinite(b)) {
                    return false;
                }
                nondecreasing = nondecreasing && a <= b;
                nonincreasing = nonincreasing && a >= b;
                changes = changes || a != b;
            }
            return changes && (nondecreasing || nonincreasing);
        };
        if (monotone(true) || monotone(false)) return {true, segment, parameter};
        const auto pt = [](double value) { return LC_Interval::point(value); };
        const auto prove = [&](bool reverse) {
            const auto coefficients = [&](bool x) {
                const auto value = [&](std::size_t i) {
                    const auto& point = p[reverse ? 3 - i : i];
                    return pt(x ? point.x : point.y);
                };
                const LC_Interval d0 = value(1) - value(0);
                const LC_Interval d1 = value(2) - value(1);
                const LC_Interval d2 = value(3) - value(2);
                return std::array<LC_Interval, 3>{{pt(3.0) * d0, pt(3.0) * (d1 - d0), d2 - pt(2.0) * d1 + d0}};
            };
            const auto x = coefficients(true);
            const auto y = coefficients(false);
            const LC_Interval denominator = x[1] * y[2] - y[1] * x[2];
            if (!denominator.excludesZero()) return false;
            // For distinct t,u on a cubic, A + B(t+u) + C((t+u)^2-tu) = 0.
            const LC_Interval sum = -(x[0] * y[2] - y[0] * x[2]) / denominator;
            LC_Interval local = parameter - pt(m_segments[segment].t0);
            if (reverse) local = pt(1.0) - local;
            if (!local.isValid()) return false;
            const double lo = std::max(0.0, local.lo());
            const double hi = std::min(1.0, local.hi());
            if (lo > hi) return false;
            local = LC_Interval::hull(lo, hi);
            const LC_Interval possibleSums = local + local;
            if (sum.isValid() && (sum.hi() < possibleSums.lo() || sum.lo() > possibleSums.hi())) return true;
            const auto rulesOut = [&](const auto& axis) {
                if (!axis[2].excludesZero()) return false;
                const LC_Interval product = sqr(sum) + (axis[0] + axis[1] * sum) / axis[2];
                const LC_Interval possibleProducts = sqr(local);
                const LC_Interval discriminant = sqr(sum) - pt(4.0) * product;
                return product.isValid() &&
                    (product.hi() < possibleProducts.lo() || product.lo() > possibleProducts.hi() ||
                     discriminant.isNegative());
            };
            return rulesOut(x) || rulesOut(y);
        };
        return (prove(false) || prove(true)) ? LC_AnalyticLeafCertificate{true, segment, parameter}
                                             : LC_AnalyticLeafCertificate{};
    }

    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& domain) const override {
        if (domain.segmentA >= m_segments.size() || domain.segmentB >= m_segments.size() ||
            domain.segmentA == domain.segmentB || !domain.parameterA.isValid() || !domain.parameterB.isValid()) {
            return {};
        }
        const auto& sa = m_segments[domain.segmentA];
        const auto& sb = m_segments[domain.segmentB];
        if (domain.parameterA.lo() < sa.t0 || domain.parameterA.hi() > sa.t1 ||
            domain.parameterB.lo() < sb.t0 || domain.parameterB.hi() > sb.t1) {
            return {};
        }
        const auto joined = [&](const std::size_t a, const std::size_t b) {
            const auto& first = m_segments[a];
            const auto& second = m_segments[b];
            if (first.branch == second.branch && a + 1 == b) {
                return true;
            }
            const bool last = a + 1 == m_segments.size() || m_segments[a + 1].branch != first.branch;
            const bool firstOfBranch = b == 0 || m_segments[b - 1].branch != second.branch;
            return last && firstOfBranch && first.branch < m_next.size() &&
                   m_next[first.branch] == static_cast<std::ptrdiff_t>(second.branch);
        };
        const auto proveOrdered = [&](const std::size_t before, const std::size_t after) {
            const auto& p = m_pieces[before];
            const auto& q = m_pieces[after];
            const auto same = [](const RS_Vector& a, const RS_Vector& b) {
                return isFinite(a) && isFinite(b) && a.x == b.x && a.y == b.y;
            };
            if (!same(p[3], q[0]) || !isFinite(p[0]) || !isFinite(p[1]) || !isFinite(p[2]) ||
                !isFinite(q[1]) || !isFinite(q[2]) || !isFinite(q[3])) {
                return false;
            }
            const auto local = [](const LC_Interval& parameter, const LC_ParametricSegment& segment, bool reverse) {
                LC_Interval value = parameter - LC_Interval::point(segment.t0);
                if (reverse) value = LC_Interval::point(1.0) - value;
                const double lo = std::max(0.0, value.lo());
                const double hi = std::min(1.0, value.hi());
                return value.isValid() && lo <= hi ? LC_Interval::hull(lo, hi) : LC_Interval{};
            };
            const LC_Interval beforeParameter = before == domain.segmentA ? domain.parameterA : domain.parameterB;
            const LC_Interval afterParameter = after == domain.segmentA ? domain.parameterA : domain.parameterB;
            const LC_Interval h = local(beforeParameter, m_segments[before], true);
            const LC_Interval s = local(afterParameter, m_segments[after], false);
            const auto factor = [](double first, double second, double third, double origin, const LC_Interval& t) {
                if (!t.isValid()) return LC_Interval{};
                const LC_Interval one = LC_Interval::point(1.0);
                const LC_Interval three = LC_Interval::point(3.0);
                const LC_Interval rest = one - t;
                return three * (LC_Interval::point(first) - LC_Interval::point(origin)) * sqr(rest) +
                       three * (LC_Interval::point(second) - LC_Interval::point(origin)) * t * rest +
                       (LC_Interval::point(third) - LC_Interval::point(origin)) * sqr(t);
            };
            const auto separated = [](const LC_Interval& a, const LC_Interval& b) {
                return (a.isPositive() && b.isNegative()) || (a.isNegative() && b.isPositive());
            };
            // The factors multiply nonnegative distances from the shared endpoint.
            // Opposite signs, a nonzero cross product, or a nonzero relative displacement
            // on either axis exclude every other contact.
            const LC_Interval ax = factor(p[2].x, p[1].x, p[0].x, p[3].x, h);
            const LC_Interval ay = factor(p[2].y, p[1].y, p[0].y, p[3].y, h);
            const LC_Interval bx = factor(q[1].x, q[2].x, q[3].x, q[0].x, s);
            const LC_Interval by = factor(q[1].y, q[2].y, q[3].y, q[0].y, s);
            const LC_Interval cross = ax * by - ay * bx;
            const LC_Interval differenceX = h * ax - s * bx;
            const LC_Interval differenceY = h * ay - s * by;
            if (separated(ax, bx) || separated(ay, by) || cross.excludesZero() ||
                differenceX.excludesZero() || differenceY.excludesZero()) {
                return true;
            }
            struct IntervalVector { LC_Interval x, y; };
            const auto difference = [](const RS_Vector& a, const RS_Vector& b) {
                return IntervalVector{LC_Interval::point(a.x) - LC_Interval::point(b.x),
                                      LC_Interval::point(a.y) - LC_Interval::point(b.y)};
            };
            const auto triple = [](const IntervalVector& v) {
                return IntervalVector{LC_Interval::point(3.0) * v.x, LC_Interval::point(3.0) * v.y};
            };
            const auto threeHalves = [](const IntervalVector& v) {
                return IntervalVector{LC_Interval::point(1.5) * v.x, LC_Interval::point(1.5) * v.y};
            };
            const auto crossProduct = [](const IntervalVector& a, const IntervalVector& b) {
                return a.x * b.y - a.y * b.x;
            };
            const bool beforeCusp = same(p[2], p[3]);
            const bool afterCusp = same(q[0], q[1]);
            if (h.isValid() && s.isValid()) {
                // Factor each endpoint distance once, or twice at an exact cusp.
                // Bound the cross product in Bernstein form to retain correlation.
                std::array<IntervalVector, 3> beforeVectors{{triple(difference(p[2], p[3])),
                    threeHalves(difference(p[1], p[3])), difference(p[0], p[3])}};
                std::array<IntervalVector, 3> afterVectors{{triple(difference(q[1], q[0])),
                    threeHalves(difference(q[2], q[0])), difference(q[3], q[0])}};
                if (beforeCusp) {
                    beforeVectors[0] = triple(difference(p[1], p[3]));
                    beforeVectors[1] = beforeVectors[2];
                }
                if (afterCusp) {
                    afterVectors[0] = triple(difference(q[2], q[0]));
                    afterVectors[1] = afterVectors[2];
                }
                const std::size_t beforeCount = beforeCusp ? 2 : 3;
                const std::size_t afterCount = afterCusp ? 2 : 3;
                const auto interpolate = [](const LC_Interval& a, const LC_Interval& b, const LC_Interval& t) {
                    return (LC_Interval::point(1.0) - t) * a + t * b;
                };
                const auto evaluate = [&](const std::array<LC_Interval, 3>& values,
                                          std::size_t count, const LC_Interval& t) {
                    const LC_Interval first = interpolate(values[0], values[1], t);
                    return count == 2 ? first : interpolate(first, interpolate(values[1], values[2], t), t);
                };
                std::array<LC_Interval, 3> rows;
                for (std::size_t i = 0; i < beforeCount; ++i) {
                    std::array<LC_Interval, 3> values;
                    for (std::size_t j = 0; j < afterCount; ++j) {
                        values[j] = crossProduct(beforeVectors[i], afterVectors[j]);
                    }
                    rows[i] = evaluate(values, afterCount, s);
                }
                if (evaluate(rows, beforeCount, h).excludesZero()) return true;
                // Any fixed separating direction is valid; the interval projections
                // prove separation even when the chosen direction was rounded.
                const std::array<RS_Vector, 6> directions{{p[2] - p[3], p[1] - p[3], p[0] - p[3],
                                                           q[1] - q[0], q[2] - q[0], q[3] - q[0]}};
                for (const RS_Vector& direction : directions) {
                    const double scale = std::max(std::abs(direction.x), std::abs(direction.y));
                    if (!std::isfinite(scale) || scale == 0.0) continue;
                    const LC_Interval nx = LC_Interval::point(direction.x / scale);
                    const LC_Interval ny = LC_Interval::point(direction.y / scale);
                    std::array<LC_Interval, 3> beforeProjection, afterProjection;
                    for (std::size_t i = 0; i < beforeCount; ++i) {
                        beforeProjection[i] = nx * beforeVectors[i].x + ny * beforeVectors[i].y;
                    }
                    for (std::size_t i = 0; i < afterCount; ++i) {
                        afterProjection[i] = nx * afterVectors[i].x + ny * afterVectors[i].y;
                    }
                    if (separated(evaluate(beforeProjection, beforeCount, h),
                                  evaluate(afterProjection, afterCount, s))) return true;
                }
            }
            if (!beforeCusp || !afterCusp) return false;
            // After factoring the squared distance from the join, each cubic is a
            // linear blend of these two endpoint-relative vectors.
            const std::array<IntervalVector, 2> a{{triple(difference(p[1], p[3])), difference(p[0], p[3])}};
            const std::array<IntervalVector, 2> b{{triple(difference(q[2], q[0])), difference(q[3], q[0])}};
            const auto blend = [](const std::array<IntervalVector, 2>& vectors, const LC_Interval& t) {
                const LC_Interval rest = LC_Interval::point(1.0) - t;
                return IntervalVector{rest * vectors[0].x + t * vectors[1].x,
                                      rest * vectors[0].y + t * vectors[1].y};
            };
            if (h.isValid() && s.isValid() && crossProduct(blend(a, h), blend(b, s)).excludesZero()) {
                return true;
            }
            bool positive = true;
            bool negative = true;
            for (const auto& u : a) {
                for (const auto& v : b) {
                    const LC_Interval cross = crossProduct(u, v);
                    positive = positive && cross.isPositive();
                    negative = negative && cross.isValid() && cross.hi() < 0.0;
                }
            }
            return positive || negative;
        };
        if (!(joined(domain.segmentA, domain.segmentB) && proveOrdered(domain.segmentA, domain.segmentB)) &&
            !(joined(domain.segmentB, domain.segmentA) && proveOrdered(domain.segmentB, domain.segmentA))) {
            return {};
        }
        LC_AnalyticIntersectionCertificate certificate;
        certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
        certificate.proof = LC_IntersectionProof::AnalyticExclusion;
        certificate.proofDomain = domain;
        return certificate;
    }

    bool evaluate(const std::size_t segment, const double s, RS_Vector& point, RS_Vector& derivative) const override {
        const std::array<RS_Vector, 4>& b = m_pieces[segment];
        const double u = s - m_segments[segment].t0;
        const double r = 1.0 - u;
        point = b[0] * (r * r * r) + b[1] * (3.0 * r * r * u) + b[2] * (3.0 * r * u * u) + b[3] * (u * u * u);
        derivative = ((b[1] - b[0]) * (r * r) + (b[2] - b[1]) * (2.0 * r * u) + (b[3] - b[2]) * (u * u)) * 3.0;
        return isFinite(point) && isFinite(derivative);
    }

    /** From the piece's Bezier nets over [a, b], by blossoming, and those of its derivative. */
    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        if (segment >= m_pieces.size() || !std::isfinite(a) || !std::isfinite(b) || a > b ||
            a < m_segments[segment].t0 || b > m_segments[segment].t1) {
            return false;
        }
        const std::array<RS_Vector, 4>& p = m_pieces[segment];
        if (!std::all_of(p.begin(), p.end(), [](const RS_Vector& point) { return isFinite(point); })) return false;
        const auto pt = [](const double v) { return LC_Interval::point(v); };
        const LC_Interval one = pt(1.0);
        const LC_Interval ua = pt(a) - pt(m_segments[segment].t0);
        const LC_Interval ub = pt(b) - pt(m_segments[segment].t0);
        // blossom of the cubic, of its quadratic derivative (without the factor 3)
        const auto cubic = [&](const LC_Interval& u1, const LC_Interval& u2, const LC_Interval& u3, const double c0,
                               const double c1, const double c2, const double c3) {
            LC_Interval q[4] = {pt(c0), pt(c1), pt(c2), pt(c3)};
            const LC_Interval* u[3] = {&u1, &u2, &u3};
            for (int r = 0; r < 3; ++r) {
                for (int j = 0; j < 3 - r; ++j) {
                    q[j] = (one - *u[r]) * q[j] + *u[r] * q[j + 1];
                }
            }
            return q[0];
        };
        const auto quadratic = [&](const LC_Interval& u1, const LC_Interval& u2, const LC_Interval& c0,
                                   const LC_Interval& c1, const LC_Interval& c2) {
            LC_Interval q[3] = {c0, c1, c2};
            const LC_Interval* u[2] = {&u1, &u2};
            for (int r = 0; r < 2; ++r) {
                for (int j = 0; j < 2 - r; ++j) {
                    q[j] = (one - *u[r]) * q[j] + *u[r] * q[j + 1];
                }
            }
            return q[0];
        };
        const LC_Interval* args[4][3] = {{&ua, &ua, &ua}, {&ua, &ua, &ub}, {&ua, &ub, &ub}, {&ub, &ub, &ub}};
        x = LC_Interval{};
        y = LC_Interval{};
        for (const auto& u : args) {
            const LC_Interval vx = cubic(*u[0], *u[1], *u[2], p[0].x, p[1].x, p[2].x, p[3].x);
            const LC_Interval vy = cubic(*u[0], *u[1], *u[2], p[0].y, p[1].y, p[2].y, p[3].y);
            if (!vx.isValid() || !vy.isValid()) return false;
            x = x.isValid() ? LC_Interval::hull(x, vx) : vx;
            y = y.isValid() ? LC_Interval::hull(y, vy) : vy;
        }
        const LC_Interval* args2[3][2] = {{&ua, &ua}, {&ua, &ub}, {&ub, &ub}};
        dx = LC_Interval{};
        dy = LC_Interval{};
        for (const auto& u : args2) {
            const LC_Interval vx = pt(3.0) * quadratic(*u[0], *u[1], pt(p[1].x) - pt(p[0].x),
                                                       pt(p[2].x) - pt(p[1].x), pt(p[3].x) - pt(p[2].x));
            const LC_Interval vy = pt(3.0) * quadratic(*u[0], *u[1], pt(p[1].y) - pt(p[0].y),
                                                       pt(p[2].y) - pt(p[1].y), pt(p[3].y) - pt(p[2].y));
            if (!vx.isValid() || !vy.isValid()) return false;
            dx = dx.isValid() ? LC_Interval::hull(dx, vx) : vx;
            dy = dy.isValid() ? LC_Interval::hull(dy, vy) : vy;
        }
        return x.isValid() && y.isValid() && dx.isValid() && dy.isValid();
    }

private:
    std::vector<std::ptrdiff_t> m_next;
    std::vector<LC_ParametricSegment> m_segments;
    std::vector<std::array<RS_Vector, 4>> m_pieces;
};

// ---------------------------------------------------------------------------
// Materialization and independent validation (plan 5.7)
// ---------------------------------------------------------------------------

/**
 * Validates the pieces of a branch against the exact offset, refitting those
 * that stray: each piece is compared through its own Bezier, at parameters the
 * fitter never used, from both sides.
 */
class Materializer {
public:
    Materializer(const OffsetSource& source, const LC_CurveOffsetOptions& options,
                 const std::size_t maxPieces, const double speedFloor, const std::size_t samplesUsed)
        : m_source{source},
          m_options{options},
          m_maxPieces{maxPieces},
          m_speedFloor{speedFloor},
          m_samples{samplesUsed} {
    }

    /** Exact evaluations so far, those it started from included. */
    std::size_t samples() const {
        return m_samples;
    }

    /** The branch's pieces, validated and refitted, into @p pieces. */
    LC_CurveOffsetStatus run(const LC_OffsetBranch& branch, std::vector<LC_OffsetCubicPiece>& pieces,
                             double& maxError) {
        if (branch.cubicPieces.empty()) {
            return LC_CurveOffsetStatus::FitFailed;
        }
        std::vector<Work> work;
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            work.push_back(Work{piece, false, false, 0.0, 0.5});
        }
        constexpr int maxRounds = 4;
        for (int round = 0;; ++round) {
            if (work.size() > m_maxPieces) {
                return LC_CurveOffsetStatus::LimitExceeded;
            }
            bool anyFailed = false;
            for (Work& w : work) {
                if (w.checked) {
                    continue;
                }
                const LC_CurveOffsetStatus status = validate(w);
                if (status != LC_CurveOffsetStatus::Ok) {
                    return status;
                }
                anyFailed = anyFailed || !w.passed;
            }
            if (!anyFailed) {
                break;
            }
            if (round + 1 >= maxRounds || branch.straight) {
                return LC_CurveOffsetStatus::ToleranceNotMet;
            }
            for (size_t i = work.size(); i-- > 0;) {
                if (!work[i].passed) {
                    const LC_CurveOffsetStatus status = split(work, i);
                    if (status != LC_CurveOffsetStatus::Ok) {
                        return status;
                    }
                }
            }
        }
        pieces.clear();
        maxError = 0.0;
        for (const Work& w : work) {
            maxError = std::max(maxError, w.error);
            pieces.push_back(w.piece);
        }
        return LC_CurveOffsetStatus::Ok;
    }

private:
    struct Work {
        LC_OffsetCubicPiece piece;
        bool checked;
        bool passed;
        double error;
        /** Local parameter of the worst sample: where a failed piece is split. */
        double worstU;
    };

    /** The exact offset at t, at the piece's own signed distance. */
    LC_CurveOffsetStatus jet(const double t, const LC_CurveEvaluationSide side, const double d, OffsetJet& out) {
        if (++m_samples > m_options.maxSamples) {
            return LC_CurveOffsetStatus::LimitExceeded;
        }
        return computeOffsetJet(m_source, d, m_speedFloor, t, side, out);
    }

    static RS_Vector bezierAt(const std::array<RS_Vector, 4>& b, const double s) {
        const double r = 1.0 - s;
        return b[0] * (r * r * r) + b[1] * (3.0 * r * r * s) + b[2] * (3.0 * r * s * s) + b[3] * (s * s * s);
    }

    /**
     * The piece against the exact offset at fresh parameters: paired at the
     * same source parameter, which catches a wrong parameter map, and from the
     * piece to the nearest offset point on its interval, which catches an
     * overshoot.
     */
    LC_CurveOffsetStatus validate(Work& w) {
        const LC_OffsetBranchProvenance& p = w.piece.provenance;
        if (p.arcCentre.valid) {
            return validateArc(w);
        }
        const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&m_source);
        const auto& sourceBreaks = m_source.breaks();
        if (polyline != nullptr && sourceBreaks.size() >= 2 &&
            p.sourceSpan < sourceBreaks.size() - 1 &&
            p.sourceT0 == sourceBreaks[p.sourceSpan] && p.sourceT1 == sourceBreaks[p.sourceSpan + 1] &&
            polyline->straightSpan(p.sourceSpan)) {
            return validateStraightOffset(w);
        }
        const double h = p.sourceT1 - p.sourceT0;
        double nodes[11] = {0.0, 1.0};
        for (int k = 1; k <= 9; ++k) {
            const double frac = std::fmod(0.3183098861837907 + k * 0.4142135623730951, 1.0);
            nodes[k + 1] = 0.02 + 0.96 * frac;
        }
        w.error = 0.0;
        w.worstU = 0.5;
        // a piece may run against the source parameter, from sourceT0 down to sourceT1
        const double lo = std::min(p.sourceT0, p.sourceT1);
        const double hi = std::max(p.sourceT0, p.sourceT1);
        for (const double u : nodes) {
            const RS_Vector candidate = bezierAt(w.piece.bezier, u);
            const double t = (u == 0.0) ? p.sourceT0 : (u == 1.0) ? p.sourceT1 : p.sourceT0 + u * h;
            const LC_CurveEvaluationSide sourceSide = (t == lo)   ? LC_CurveEvaluationSide::Right
                                                      : (t == hi) ? LC_CurveEvaluationSide::Left
                                                                  : LC_CurveEvaluationSide::Interior;
            OffsetJet exact;
            LC_CurveOffsetStatus status = jet(t, sourceSide, p.signedDistance, exact);
            if (status != LC_CurveOffsetStatus::Ok) {
                return status;
            }
            const double paired = candidate.distanceTo(exact.point);

            // Gauss-Newton towards the offset point nearest to the candidate
            double tr = t;
            OffsetJet q = exact;
            for (int iteration = 0; iteration < 8; ++iteration) {
                const double speed2 = dot(q.first, q.first);
                if (!(speed2 > 0.0)) {
                    break;
                }
                const double step = dot(q.point - candidate, q.first) / speed2;
                const double next = std::clamp(tr - step, lo, hi);
                if (std::abs(next - tr) <= m_options.tolerance.parameter) {
                    break;
                }
                tr = next;
                // clamped to an end of the piece, from its side: past it may lie a
                // corner, or a stretch cut out where the source stands still
                const LC_CurveEvaluationSide side = (tr == lo)   ? LC_CurveEvaluationSide::Right
                                                    : (tr == hi) ? LC_CurveEvaluationSide::Left
                                                                 : LC_CurveEvaluationSide::Interior;
                status = jet(tr, side, p.signedDistance, q);
                if (status != LC_CurveOffsetStatus::Ok) {
                    return status;
                }
            }
            const double reverse = candidate.distanceTo(q.point);
            const double error = std::max(paired, reverse);
            if (error > w.error) {
                w.error = error;
                w.worstU = u;
            }
        }
        w.checked = true;
        w.passed = w.error <= m_options.tolerance.requestedGeometry;
        return LC_CurveOffsetStatus::Ok;
    }

    /**
     * An arc piece against its circle: radially, and within the arc's angles.
     * Its parameter maps to no source parameter, and a cubic arc's parameter is
     * not proportional to its angle, so nothing is paired.
     */
    LC_CurveOffsetStatus validateArc(Work& w) {
        const LC_OffsetBranchProvenance& p = w.piece.provenance;
        const double radius = std::abs(p.signedDistance);
        const double half = 0.5 * std::abs(p.sourceT1 - p.sourceT0);
        const double middle = 0.5 * (p.sourceT0 + p.sourceT1);
        const auto onCircle = [&](const double angle) {
            return p.arcCentre + RS_Vector{std::cos(angle), std::sin(angle)} * radius;
        };
        w.error = 0.0;
        w.worstU = 0.5;
        for (int k = 0; k <= 16; ++k) {
            const double u = k / 16.0;
            const RS_Vector candidate = bezierAt(w.piece.bezier, u);
            const RS_Vector r = candidate - p.arcCentre;
            double error = std::abs(r.magnitude() - radius);
            // past either end of the arc: as far as from that end
            const double off = std::remainder(std::atan2(r.y, r.x) - middle, 2.0 * M_PI);
            if (std::abs(off) > half) {
                error = std::max(error, std::min(candidate.distanceTo(onCircle(p.sourceT0)),
                                                 candidate.distanceTo(onCircle(p.sourceT1))));
            }
            if (error > w.error) {
                w.error = error;
                w.worstU = u;
            }
        }
        w.checked = true;
        w.passed = w.error <= m_options.tolerance.requestedGeometry;
        return LC_CurveOffsetStatus::Ok;
    }

    // For a line segment the exact signed offset is itself linear in source
    // parameter. Two endpoint evaluations establish that line; the Bezier
    // control-point hull bounds the whole candidate against it without the
    // generic nearest-point iteration at nine additional interior samples.
    LC_CurveOffsetStatus validateStraightOffset(Work& w) {
        const LC_OffsetBranchProvenance& p = w.piece.provenance;
        OffsetJet start;
        OffsetJet end;
        LC_CurveOffsetStatus status = jet(p.sourceT0, LC_CurveEvaluationSide::Right,
                                          p.signedDistance, start);
        if (status != LC_CurveOffsetStatus::Ok) return status;
        status = jet(p.sourceT1, LC_CurveEvaluationSide::Left, p.signedDistance, end);
        if (status != LC_CurveOffsetStatus::Ok) return status;

        const RS_Vector delta = end.point - start.point;
        const std::array<RS_Vector, 4> exact{{start.point, start.point + delta / 3.0,
                                              start.point + delta * (2.0 / 3.0), end.point}};
        w.error = 0.0;
        for (std::size_t i = 0; i < exact.size(); ++i) {
            w.error = std::max(w.error, w.piece.bezier[i].distanceTo(exact[i]));
        }
        w.worstU = 0.5;
        w.checked = true;
        w.passed = std::isfinite(w.error) && w.error <= m_options.tolerance.requestedGeometry;
        return LC_CurveOffsetStatus::Ok;
    }

    /** Replaces a failed piece by two refitted halves split at its worst sample;
     *  its ends stay where the neighbours share them. */
    LC_CurveOffsetStatus split(std::vector<Work>& work, const size_t index) {
        const Work& w = work[index];
        const LC_OffsetBranchProvenance& p = w.piece.provenance;
        const double s = std::clamp(w.worstU, 0.125, 0.875);
        const double tm = p.sourceT0 + s * (p.sourceT1 - p.sourceT0);
        Work left{w.piece, false, false, 0.0, 0.5};
        Work right{w.piece, false, false, 0.0, 0.5};
        left.piece.provenance.sourceT1 = tm;
        right.piece.provenance.sourceT0 = tm;
        if (p.arcCentre.valid) {
            left.piece.bezier = arcPiece(p.arcCentre, std::abs(p.signedDistance), p.sourceT0, tm);
            right.piece.bezier = arcPiece(p.arcCentre, std::abs(p.signedDistance), tm, p.sourceT1);
            left.piece.bezier[0] = w.piece.bezier[0];
            right.piece.bezier[0] = left.piece.bezier[3];
            right.piece.bezier[3] = w.piece.bezier[3];
        }
        else {
            OffsetJet q0;
            OffsetJet qm;
            OffsetJet q1;
            const bool forwards = p.sourceT0 < p.sourceT1;
            const LC_CurveEvaluationSide inward0 =
                forwards ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
            const LC_CurveEvaluationSide inward1 =
                forwards ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right;
            LC_CurveOffsetStatus status = jet(p.sourceT0, inward0, p.signedDistance, q0);
            if (status == LC_CurveOffsetStatus::Ok) {
                status = jet(tm, LC_CurveEvaluationSide::Interior, p.signedDistance, qm);
            }
            if (status == LC_CurveOffsetStatus::Ok) {
                status = jet(p.sourceT1, inward1, p.signedDistance, q1);
            }
            if (status != LC_CurveOffsetStatus::Ok) {
                return status;
            }
            left.piece.bezier = hermitePiece(w.piece.bezier[0], q0.first, qm.point, qm.first, tm - p.sourceT0);
            right.piece.bezier = hermitePiece(qm.point, qm.first, w.piece.bezier[3], q1.first, p.sourceT1 - tm);
        }
        work.erase(work.begin() + static_cast<std::ptrdiff_t>(index));
        work.insert(work.begin() + static_cast<std::ptrdiff_t>(index), std::move(right));
        work.insert(work.begin() + static_cast<std::ptrdiff_t>(index), std::move(left));
        return LC_CurveOffsetStatus::Ok;
    }

    const OffsetSource& m_source;
    const LC_CurveOffsetOptions& m_options;
    const std::size_t m_maxPieces;
    const double m_speedFloor;
    std::size_t m_samples;
};

/** The piece split at s by de Casteljau, exactly: its two halves. */
std::pair<std::array<RS_Vector, 4>, std::array<RS_Vector, 4>> splitBezier(const std::array<RS_Vector, 4>& b,
                                                                           const double s) {
    const RS_Vector p01 = b[0] + (b[1] - b[0]) * s;
    const RS_Vector p12 = b[1] + (b[2] - b[1]) * s;
    const RS_Vector p23 = b[2] + (b[3] - b[2]) * s;
    const RS_Vector p012 = p01 + (p12 - p01) * s;
    const RS_Vector p123 = p12 + (p23 - p12) * s;
    const RS_Vector mid = p012 + (p123 - p012) * s;
    return {{b[0], p01, p012, mid}, {mid, p123, p23, b[3]}};
}

/**
 * One entity for a validated chain of pieces: an RS_Line for one straight
 * piece; a degree-1 RS_Spline through the corners when every piece is
 * straight; otherwise a clamped cubic RS_Spline whose knots are the integers,
 * each of multiplicity 3 at a joint, so each span's control points are its
 * piece's Bezier net. Pieces within the merge tolerance of a point are folded
 * into a neighbour; at a joint that is no corner the handles are made exactly
 * collinear; a closed chain starts in the middle of its longest piece, never
 * at a corner. Null if the result does not validate or draw.
 */
std::unique_ptr<RS_Entity> chainEntity(std::vector<LC_OffsetCubicPiece> chain, const bool closed,
                                       const LC_CurveOffsetOptions& options, const double numericFloor) {
    const double merge = options.tolerance.nodeMerge;
    const auto extent = [](const std::array<RS_Vector, 4>& b) {
        double e = 0.0;
        for (const RS_Vector& v : b) {
            e = std::max(e, v.distanceTo(b[0]));
        }
        return e;
    };
    for (size_t k = 0; k < chain.size() && chain.size() > 1;) {
        if (extent(chain[k].bezier) > merge) {
            ++k;
            continue;
        }
        if (k > 0) {
            chain[k - 1].bezier[3] = chain[k].bezier[3];
        }
        else {
            chain[1].bezier[0] = chain[0].bezier[0];
        }
        chain.erase(chain.begin() + static_cast<std::ptrdiff_t>(k));
    }
    const auto straight = [numericFloor](const std::array<RS_Vector, 4>& b) {
        const RS_Vector axis = b[3] - b[0];
        const double length = axis.magnitude();
        if (!(length > numericFloor)) {
            return false;
        }
        const auto off = [&](const RS_Vector& v) { return std::abs(cross(axis, v - b[0])) / length; };
        return off(b[1]) <= 16.0 * numericFloor && off(b[2]) <= 16.0 * numericFloor;
    };
    if (closed && !chain.empty()) {
        size_t longest = 0;
        for (size_t k = 1; k < chain.size(); ++k) {
            if (chain[k].bezier[0].distanceTo(chain[k].bezier[3]) >
                chain[longest].bezier[0].distanceTo(chain[longest].bezier[3])) {
                longest = k;
            }
        }
        const auto [first, second] = splitBezier(chain[longest].bezier, 0.5);
        LC_OffsetCubicPiece head = chain[longest];
        LC_OffsetCubicPiece tail = chain[longest];
        head.bezier = second;
        tail.bezier = first;
        std::vector<LC_OffsetCubicPiece> rotated{head};
        for (size_t k = 1; k < chain.size(); ++k) {
            rotated.push_back(chain[(longest + k) % chain.size()]);
        }
        rotated.push_back(tail);
        chain = std::move(rotated);
    }
    // exact collinear handles where the joint is no corner
    for (size_t k = 0; k + 1 < chain.size(); ++k) {
        RS_Vector& before = chain[k].bezier[2];
        RS_Vector& after = chain[k + 1].bezier[1];
        const RS_Vector& joint = chain[k].bezier[3];
        const RS_Vector in = joint - before;
        const RS_Vector out = after - joint;
        const double lengthIn = in.magnitude();
        const double lengthOut = out.magnitude();
        if (!(lengthIn > 0.0) || !(lengthOut > 0.0) || angleBetweenVectors(in, out) > options.angleTolerance) {
            continue;
        }
        const RS_Vector direction = (in / lengthIn + out / lengthOut).normalized();
        const RS_Vector movedBefore = joint - direction * lengthIn;
        const RS_Vector movedAfter = joint + direction * lengthOut;
        // a handle moved by h moves its piece by at most 4/9 h: within the pinning share
        if (4.0 / 9.0 * std::max(movedBefore.distanceTo(before), movedAfter.distanceTo(after)) > merge) {
            continue;
        }
        before = movedBefore;
        after = movedAfter;
    }
    if (chain.empty()) {
        return nullptr;
    }
    const bool allStraight = std::all_of(chain.begin(), chain.end(),
                                         [&](const LC_OffsetCubicPiece& piece) { return straight(piece.bezier); });
    std::unique_ptr<RS_Entity> entity;
    if (allStraight && chain.size() == 1 && !closed) {
        entity = std::make_unique<RS_Line>(nullptr, RS_LineData{chain.front().bezier[0], chain.front().bezier[3]});
    }
    else {
        RS_SplineData data(allStraight ? 1 : 3, false);
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.controlPoints.push_back(chain.front().bezier[0]);
        if (allStraight) {
            for (size_t k = 0; k < chain.size(); ++k) {
                // a corner only where the direction changes: a vertex within the
                // pinning share of the line past it, going on the same way, is dropped
                bool collinear = false;
                if (k + 1 < chain.size()) {
                    const RS_Vector& from = data.controlPoints.back();
                    const RS_Vector& vertex = chain[k].bezier[3];
                    const RS_Vector& to = chain[k + 1].bezier[3];
                    const RS_Vector axis = to - from;
                    const double length = axis.magnitude();
                    collinear = length > numericFloor &&
                                angleBetweenVectors(vertex - from, to - vertex) <= options.angleTolerance &&
                                std::abs(cross(axis, vertex - from)) / length <= merge;
                }
                if (!collinear) {
                    data.controlPoints.push_back(chain[k].bezier[3]);
                }
            }
            const size_t spans = data.controlPoints.size() - 1;
            data.knotslist = {0.0};
            for (size_t k = 0; k <= spans; ++k) {
                data.knotslist.push_back(static_cast<double>(k));
            }
            data.knotslist.push_back(static_cast<double>(spans));
        }
        else {
            data.knotslist.assign(4, 0.0);
            for (size_t k = 0; k < chain.size(); ++k) {
                data.controlPoints.push_back(chain[k].bezier[1]);
                data.controlPoints.push_back(chain[k].bezier[2]);
                data.controlPoints.push_back(chain[k].bezier[3]);
                const double knot = static_cast<double>(k + 1);
                data.knotslist.insert(data.knotslist.end(), (k + 1 == chain.size()) ? 4 : 3, knot);
            }
        }
        for (RS_Vector& v : data.controlPoints) {
            v.z = 0.0;
        }
        data.weights.assign(data.controlPoints.size(), 1.0);
        auto spline = std::make_unique<RS_Spline>(nullptr, data);
        // a spline without the segments it is drawn by would be an invisible success
        if (!spline->validate() || spline->count() == 0) {
            return nullptr;
        }
        // each span is its piece: checked through the spline's own evaluator
        if (!allStraight) {
            for (size_t k = 0; k < chain.size(); ++k) {
                LC_CurveJet jet;
                const auto [first, second] = splitBezier(chain[k].bezier, 0.5);
                if (!spline->tryEvaluateJet(static_cast<double>(k) + 0.5, LC_CurveEvaluationSide::Interior, jet) ||
                    jet.point.distanceTo(first[3]) > options.tolerance.evaluation) {
                    return nullptr;
                }
                (void)second;
            }
        }
        entity = std::move(spline);
    }
    entity->calculateBorders();
    if (!isFinite(entity->getMin()) || !isFinite(entity->getMax())) {
        return nullptr;
    }
    return entity;
}

// ---------------------------------------------------------------------------
// Direct branches and their nodes
// ---------------------------------------------------------------------------


void recordIntersectionDiagnostics(LC_CurveOffsetGeometryResult::IntersectionDiagnostics& diagnostics, const LC_IntersectionResult& result,
                                   const LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage stage) {
    diagnostics.stage = stage;
    diagnostics.status = result.status;
    diagnostics.work = result.work;
    diagnostics.hasFailureDomain = result.hasFailureDomain;
    diagnostics.failureDomain = result.failureDomain;
    diagnostics.failureDepth = result.failureDepth;
}

bool exactPolylineSelfNoding(const OffsetSource& source, const PolylineOffsetSource& polyline,
                             const LC_IntersectionOptions& options,
                             const double evaluationTolerance,
                             const LC_IntersectionWorkStats& priorWork,
                             LC_IntersectionResult& result) {
    struct Primitive {
        LC_OffsetSegment segment;
        double parameter0;
        double parameter1;
    };
    const std::vector<double>& breaks = source.breaks();
    if (!source.closed() || breaks.size() < 3 || !polyline.hasCircularSegment()) return false;

    std::vector<Primitive> primitives;
    primitives.reserve(breaks.size() - 1);
    for (std::size_t i = 0; i + 1 < breaks.size(); ++i) {
        LC_OffsetSegment segment;
        if (!polyline.circularOffsetSpan(breaks[i], breaks[i + 1], 0.0, segment)) {
            if (!polyline.straightSpan(i)) return false;
            LC_CurveJet start;
            LC_CurveJet end;
            if (!source.jet(breaks[i], LC_CurveEvaluationSide::Right, start) ||
                !source.jet(breaks[i + 1], LC_CurveEvaluationSide::Left, end) ||
                !isFinite(start.point) || !isFinite(end.point) || start.point == end.point) {
                return false;
            }
            segment.a = start.point;
            segment.b = end.point;
        }
        primitives.push_back({segment, breaks[i], breaks[i + 1]});
    }

    result = LC_IntersectionResult{};
    result.work = priorWork;
    result.status = LC_IntersectionStatus::Ok;
    const auto parameterAt = [evaluationTolerance](const Primitive& primitive, const RS_Vector& point,
                                        double& parameter, double& fraction) {
        const LC_OffsetSegment& segment = primitive.segment;
        if (segment.arc) {
            double along = std::remainder(
                std::atan2(point.y - segment.centre.y, point.x - segment.centre.x) - segment.startAngle,
                2.0 * M_PI);
            if (segment.sweep > 0.0 && along < 0.0) along += 2.0 * M_PI;
            if (segment.sweep < 0.0 && along > 0.0) along -= 2.0 * M_PI;
            fraction = along / segment.sweep;
        } else {
            const RS_Vector axis = segment.b - segment.a;
            const double lengthSquared = dot(axis, axis);
            if (!(lengthSquared > 0.0)) return false;
            fraction = dot(point - segment.a, axis) / lengthSquared;
        }
        if (!std::isfinite(fraction)) return false;
        const double slack = 128.0 * std::numeric_limits<double>::epsilon();
        if (fraction < -slack || fraction > 1.0 + slack) {
            if (point.distanceTo(segment.a) <= evaluationTolerance) {
                fraction = 0.0;
            } else if (point.distanceTo(segment.b) <= evaluationTolerance) {
                fraction = 1.0;
            } else {
                return false;
            }
        }
        fraction = std::clamp(fraction, 0.0, 1.0);
        parameter = primitive.parameter0 + (primitive.parameter1 - primitive.parameter0) * fraction;
        return std::isfinite(parameter);
    };

    for (std::size_t i = 0; i < primitives.size(); ++i) {
        for (std::size_t j = i + 1; j < primitives.size(); ++j) {
            const bool adjacent = j == i + 1 || (i == 0 && j + 1 == primitives.size());
            if (result.work.totalBoxPairs >= options.maxBoxPairs) {
                result.status = LC_IntersectionStatus::LimitExceeded;
                return true;
            }
            ++result.work.totalBoxPairs;
            ++result.work.candidateBoxPairs;
            const LC_OffsetSegment& first = primitives[i].segment;
            const LC_OffsetSegment& second = primitives[j].segment;
            std::vector<RS_Vector> roots = segmentIntersections(first, second, 0.0);
            if (roots.empty()) {
                const double separation = segmentDistance(first, second);
                if (separation <= options.tolerance) {
                    if (adjacent) continue;
                    result.status = LC_IntersectionStatus::AmbiguousTopology;
                    result.hasFailureDomain = true;
                    result.failureDomain = {i, j,
                        LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                        LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                    return true;
                }
            }
            if (roots.size() > 1 && !first.arc && !second.arc) {
                result.status = LC_IntersectionStatus::AmbiguousTopology;
                result.hasFailureDomain = true;
                result.failureDomain = {i, j, LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                                        LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                return true;
            }
            if (roots.size() > 1 && first.arc && second.arc && first.centre == second.centre &&
                first.radius == second.radius) {
                result.status = LC_IntersectionStatus::AmbiguousTopology;
                result.hasFailureDomain = true;
                result.failureDomain = {i, j, LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                                        LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                return true;
            }
            if (adjacent && !roots.empty()) {
                const RS_Vector firstEnd = j == i + 1 ? first.b : first.a;
                const RS_Vector secondEnd = j == i + 1 ? second.a : second.b;
                const RS_Vector shared = (firstEnd + secondEnd) * 0.5;
                const auto sharedRoot = std::find_if(roots.begin(), roots.end(), [&](const RS_Vector& point) {
                    return point.distanceTo(shared) <= evaluationTolerance;
                });
                if (sharedRoot != roots.end()) roots.erase(sharedRoot);
            }
            if (result.work.generatedItems > options.maxGeneratedItems) {
                result.status = LC_IntersectionStatus::LimitExceeded;
                return true;
            }
            if (roots.size() > options.maxGeneratedItems - result.work.generatedItems) {
                result.status = LC_IntersectionStatus::LimitExceeded;
                return true;
            }
            for (const RS_Vector& point : roots) {
                double parameterA = 0.0;
                double parameterB = 0.0;
                double fractionA = 0.0;
                double fractionB = 0.0;
                if (!parameterAt(primitives[i], point, parameterA, fractionA) ||
                    !parameterAt(primitives[j], point, parameterB, fractionB)) {
                    result.status = LC_IntersectionStatus::AmbiguousTopology;
                    result.hasFailureDomain = true;
                    result.failureDomain = {i, j,
                        LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                        LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                    return true;
                }
                const RS_Vector tangentA = first.arc
                    ? RS_Vector{-(point.y - first.centre.y), point.x - first.centre.x} *
                          std::copysign(1.0, first.sweep)
                    : first.b - first.a;
                const RS_Vector tangentB = second.arc
                    ? RS_Vector{-(point.y - second.centre.y), point.x - second.centre.x} *
                          std::copysign(1.0, second.sweep)
                    : second.b - second.a;
                const double tangentScale = tangentA.magnitude() * tangentB.magnitude();
                LC_ParametricIntersection::Kind kind = LC_ParametricIntersection::Kind::Transverse;
                if (fractionA == 0.0 || fractionA == 1.0 || fractionB == 0.0 || fractionB == 1.0) {
                    kind = LC_ParametricIntersection::Kind::Endpoint;
                } else if (tangentScale > 0.0 &&
                           std::abs(cross(tangentA, tangentB)) <=
                               256.0 * std::numeric_limits<double>::epsilon() * tangentScale) {
                    kind = LC_ParametricIntersection::Kind::Tangent;
                }
                LC_ParametricIntersection event;
                event.parameterA = parameterA;
                event.parameterB = parameterB;
                event.point = point;
                event.point.z = 0.0;
                event.kind = kind;
                result.intersections.push_back(event);
                ++result.work.generatedItems;
            }
        }
    }
    return true;
}

/**
 * Nodes the branches where the offset meets itself, and counts the source's
 * own crossings with the same engine at distance zero.
 */
LC_CurveOffsetStatus nodeBranches(const OffsetSource& source, const double d, const double speedFloor,
                                  const LC_CurveOffsetOptions& options, std::vector<LC_OffsetBranch>& branches,
                                  LC_CurveOffsetGeometryResult& result) {
    LC_IntersectionOptions query;
    query.tolerance = options.tolerance.nodeMerge;
    query.maxBoxPairs = options.maxIntersectionPairs;
    const OffsetCurves curves{source, d, speedFloor, branches};
    const LC_IntersectionResult found = findIntersections(curves, query);
    recordIntersectionDiagnostics(result.intersectionDiagnostics, found,
                                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::OffsetSelfNoding);
    LC_CurveOffsetStatus status = fromIntersectionStatus(found.status);
    std::vector<Occurrence> occurrences;
    for (const LC_ParametricIntersection& x : found.intersections) {
        occurrences.push_back({x.branchA, x.parameterA, x.point});
        occurrences.push_back({x.branchB, x.parameterB, x.point});
    }
    if (status == LC_CurveOffsetStatus::Ok) {
        status = insertOccurrences(source, curves, d, speedFloor, options, occurrences, branches);
    }
    if (status != LC_CurveOffsetStatus::Ok) {
        return status;
    }
    // reported by source parameter, a round corner's at its arc
    result.intersections = found.intersections;
    for (LC_ParametricIntersection& x : result.intersections) {
        OffsetCurves::Place a;
        OffsetCurves::Place b;
        if (curves.locate(x.branchA, x.parameterA, a) && curves.locate(x.branchB, x.parameterB, b)) {
            x.parameterA = a.sourceParameter;
            x.parameterB = b.sourceParameter;
        }
    }
    result.offsetIntersections = found.intersections.size();

    if (options.mode == LC_CurveOffsetMode::Trimmed) {
        return LC_CurveOffsetStatus::Ok; // the count below is for noding alone
    }
    const std::vector<double>& breaks = source.breaks();
    LC_OffsetBranch whole;
    whole.closed = source.closed();
    for (size_t span = 0; span + 1 < breaks.size(); ++span) {
        LC_OffsetCubicPiece piece;
        piece.provenance = {span, breaks[span], breaks[span + 1], 0.0, true};
        whole.cubicPieces.push_back(piece);
    }
    // a count only: a source that retraces itself leaves it at zero
    LC_IntersectionResult crossings = findIntersections(OffsetCurves{source, 0.0, speedFloor, {whole}}, query);
    if (crossings.status == LC_IntersectionStatus::LimitExceeded) {
        if (const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&source)) {
            LC_IntersectionResult exact;
            if (exactPolylineSelfNoding(source, *polyline, query, options.tolerance.evaluation,
                                        crossings.work, exact)) {
                crossings = std::move(exact);
            }
        }
    }
    recordIntersectionDiagnostics(result.intersectionDiagnostics, crossings,
                                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::SourceSelfNoding);
    if (crossings.status == LC_IntersectionStatus::Ok) {
        result.sourceIntersections = crossings.intersections.size();
    }
    return LC_CurveOffsetStatus::Ok;
}

// ---------------------------------------------------------------------------
// Distance-map trimming (plan 5.12)
// ---------------------------------------------------------------------------



std::unique_ptr<LC_ParametricCurves> makePieceCurves(const BezierBranches& branches,
                                                     std::vector<std::ptrdiff_t> next) {
    return std::make_unique<PieceCurves>(branches, std::move(next));
}

static void appendSegment(LC_OffsetPolylineData& data, const LC_OffsetSegment& s) {
    if (s.arc)
        data.segments.emplace_back(RS_ArcData{s.centre, s.radius, s.startAngle, s.startAngle + s.sweep, s.sweep < 0.0});
    else
        data.segments.emplace_back(RS_LineData{s.a, s.b});
}

static std::optional<LC_OffsetSourceGeometry> orderedPolyline(const RS_Polyline& source) {
    if (source.size() > LC_OffsetSourceDetail::MaximumSourceItems ||
        LC_OffsetSourceDetail::hasUnsupportedPolylineProjectionProvenance(source)) return std::nullopt;
    // The header determines the first direction even on a two-child ring.
    // Keep both header points for makeEntity's strict continuity checks.
    LC_OffsetPolylineData data{source.getStartpoint(), source.getEndpoint(), source.isClosed(), {}};
    data.segments.reserve(source.size());
    RS_Vector end = data.startpoint;
    for (const auto* child : source) {
        LC_OffsetSegment s;
        if (!child || !makeOffsetSegment(*child, s)) return std::nullopt;
        const double length = s.length();
        if (!std::isfinite(length) || length <= 0.0) return std::nullopt;
        if (end.distanceTo(s.b) < end.distanceTo(s.a)) s = s.reversed();
        appendSegment(data, s);
        end = s.b;
    }
    return LC_OffsetSourceGeometry{std::move(data)};
}

std::unique_ptr<RS_Entity> normalizedPolyline(const RS_Polyline& source) {
    const auto ordered = orderedPolyline(source);
    return ordered ? ordered->makeEntity() : nullptr;
}

namespace {

using SegmentChain = std::vector<LC_OffsetSegment>;

// Additional travel on the shifted supports, never source intervals or fitted pieces.
struct Miter {
    size_t corner;
    std::array<LC_OffsetSegment, 2> legs{}; // both from the retained end towards the tip
    bool conflict{};
};

struct TrimmedPath {
    std::vector<const LC_OffsetCubicPiece*> pieces;
    SegmentChain stored;
    std::vector<Miter> miters;
    bool clippedCorner{};
    bool closed{};
};

// Trimming joins consecutive fragments in source order. Other retained fragments can be
// separated by an entire lobe. Only join identical pins, never merely nearby endpoints.
bool trimmedPaths(const std::vector<std::vector<LC_OffsetCubicPiece>>& branches,
                  const LC_CurveOffsetGeometryResult& geometry, const bool closedSource,
                  std::vector<TrimmedPath>& paths) {
    using Key = std::pair<double, double>;
    std::map<Key, size_t> starts;
    const size_t n = branches.size();
    std::vector<size_t> next(n, n);
    std::vector<bool> hasPrevious(n);
    for (size_t i = 0; i < n; ++i) {
        const auto& p = branches[i].front().bezier.front();
        if (!isFinite(p) || !starts.emplace(Key{p.x, p.y}, i).second) return false;
    }
    // Equal coordinates alone are not a node, particularly after restoring a large origin.
    std::set<std::tuple<Key, size_t, size_t>> pins;
    for (const auto& node : geometry.intersections) {
        const Key key{node.point.x, node.point.y};
        if (starts.count(key))
            pins.emplace(key, std::min(node.branchA, node.branchB), std::max(node.branchA, node.branchB));
    }
    for (size_t i = 0; i < n; ++i) {
        const auto& p = branches[i].back().bezier.back();
        if (!isFinite(p)) return false;
        const auto successor = starts.find({p.x, p.y});
        if (successor == starts.end()) {
            if (closedSource) return false;
            continue;
        }
        const size_t j = successor->second;
        if (hasPrevious[j]) return false;
        if (i != j || !geometry.branches[i].closed) {
            const size_t a = branches[i].back().provenance.nodingBranch;
            const size_t b = branches[j].front().provenance.nodingBranch;
            if (!pins.count({successor->first, std::min(a, b), std::max(a, b)})) return false;
        }
        next[i] = j;
        hasPrevious[j] = true;
    }
    std::vector<bool> visited(n);
    // Open paths first, then the remaining cycles, each fragment exactly once.
    for (const bool cycle : {false, true}) {
        for (size_t first = 0; first < n; ++first) {
            if (visited[first] || hasPrevious[first] != cycle) continue;
            TrimmedPath& path = paths.emplace_back();
            size_t i = first;
            for (; i != n && !visited[i]; i = next[i]) {
                visited[i] = true;
                for (const auto& piece : branches[i]) path.pieces.push_back(&piece);
            }
            if (i != n && i != first) return false;
            path.closed = i == first;
        }
    }
    return true;
}

bool continuesPrimitive(const PolylineOffsetSource& polyline, const LC_OffsetBranchProvenance& a,
                        const LC_OffsetBranchProvenance& b) {
    if (a.sourceT1 != b.sourceT0 || a.signedDistance != b.signedDistance ||
        (a.sourceT1 > a.sourceT0) != (b.sourceT1 > b.sourceT0)) return false;
    if (a.arcCentre.valid || b.arcCentre.valid)
        return a.arcCentre == b.arcCentre && a.sourceCornerParameter == b.sourceCornerParameter;
    if (a.sourceSpan == b.sourceSpan) return true;
    // A circular child may span several adapter breaks. A combined query succeeds
    // only when both intervals lie on that same child, even for concentric arcs.
    LC_OffsetSegment combined;
    return polyline.circularOffsetSpan(std::min(a.sourceT0, b.sourceT1), std::max(a.sourceT0, b.sourceT1),
                                       a.signedDistance, combined);
}

bool offsetPrimitive(const OffsetSource& source, const PolylineOffsetSource& polyline,
                     const LC_OffsetBranchProvenance& p, LC_OffsetSegment& s) {
    const auto [lo, hi] = std::minmax(p.sourceT0, p.sourceT1);
    if (!(hi > lo)) return false;
    if (p.arcCentre.valid) {
        s.arc = true;
        s.centre = p.arcCentre;
        s.radius = std::abs(p.signedDistance);
        s.startAngle = lo;
        s.sweep = hi - lo;
        s.a = s.centre + RS_Vector{std::cos(lo), std::sin(lo)} * s.radius;
        s.b = s.centre + RS_Vector{std::cos(hi), std::sin(hi)} * s.radius;
    } else if (polyline.straightSpan(p.sourceSpan)) {
        const auto& breaks = source.breaks();
        if (lo < breaks[p.sourceSpan] || hi > breaks[p.sourceSpan + 1]) return false;
        OffsetJet start, end;
        if (computeOffsetJet(source, p.signedDistance, 0.0, lo, LC_CurveEvaluationSide::Right, start) != LC_CurveOffsetStatus::Ok ||
            computeOffsetJet(source, p.signedDistance, 0.0, hi, LC_CurveEvaluationSide::Left, end) != LC_CurveOffsetStatus::Ok)
            return false;
        s.a = start.point;
        s.b = end.point;
    } else if (!polyline.circularOffsetSpan(lo, hi, p.signedDistance, s)) {
        return false; // includes a nonpositive offset radius
    }
    if (p.sourceT1 < p.sourceT0) s = s.reversed();
    return isFinite(s.a) && isFinite(s.b) && s.length() > 0.0;
}

// Move an end along its circle, preserving the chosen major/minor sweep.
void moveEndpoint(LC_OffsetSegment& s, const bool start, const RS_Vector& point) {
    RS_Vector& end = start ? s.a : s.b;
    end = point;
    if (!s.arc) return;
    const double angle = std::atan2(point.y - s.centre.y, point.x - s.centre.x);
    const double previous = start ? s.startAngle : s.startAngle + s.sweep;
    const double delta = std::remainder(angle - previous, 2.0 * M_PI);
    if (start) s.startAngle += delta;
    s.sweep += start ? -delta : delta;
}

bool recoverJoint(LC_OffsetSegment& a, LC_OffsetSegment& b, const double tolerance) {
    // Prefer the exact arc endpoint at a tangent. Solving again for a double
    // root can turn roundoff into a sizeable displacement along the supports.
    if (a.b.distanceTo(b.a) <= tolerance &&
        LC_OffsetSourceDetail::sameEndpoint(a.b, b.a, std::max(a.length(), b.length()))) {
        if (!a.arc) a.b = b.a;
        else if (!b.arc) b.a = a.b;
        return true;
    }
    RS_Vector shared{false};
    for (const auto& point : segmentIntersections(a, b, tolerance)) {
        if (point.distanceTo(a.b) > tolerance || point.distanceTo(b.a) > tolerance) continue;
        if (shared.valid && !LC_OffsetSourceDetail::sameEndpoint(shared, point)) return false;
        shared = point;
    }
    if (!shared.valid) return false;
    moveEndpoint(a, false, shared);
    moveEndpoint(b, true, shared);
    return true;
}

bool reconstructPath(const OffsetSource& source, const PolylineOffsetSource& polyline, TrimmedPath& path,
                     const LC_CurveOffsetOptions& options, size_t& samples, const bool miter) {
    const double tolerance = options.tolerance.evaluation + options.tolerance.nodeMerge;
    auto& chain = path.stored;
    auto& pieces = path.pieces;
    // A closed walk may have begun in the middle of a child.
    if (path.closed && continuesPrimitive(polyline, pieces.back()->provenance, pieces.front()->provenance)) {
        const auto split = std::adjacent_find(pieces.begin(), pieces.end(), [&](const auto* a, const auto* b) {
            return !continuesPrimitive(polyline, a->provenance, b->provenance);
        });
        if (split != pieces.end()) std::rotate(pieces.begin(), split + 1, pieces.end());
    }
    for (size_t i = 0; i < pieces.size();) {
        const size_t start = i;
        const auto& first = *pieces[i];
        auto p = first.provenance;
        while (++i < pieces.size() && continuesPrimitive(polyline, p, pieces[i]->provenance))
            p.sourceT1 = pieces[i]->provenance.sourceT1;
        // Two exact offset evaluations per retained source interval. Corner
        // circles have no source parameter and are recovered directly.
        if (!p.arcCentre.valid) {
            if (options.maxSamples - samples < 2) {
                samples = options.maxSamples + 1;
                return false;
            }
            samples += 2;
        }
        LC_OffsetSegment s;
        if (!offsetPrimitive(source, polyline, p, s) ||
            s.a.distanceTo(first.bezier.front()) > tolerance ||
            s.b.distanceTo(pieces[i - 1]->bezier.back()) > tolerance) return false;
        if (miter && p.arcCentre.valid && (path.closed || (start > 0 && i < pieces.size())) &&
            std::abs(s.sweep) < M_PI - options.angleTolerance) {
            // Both original intervals must still reach this vertex. A clipped join
            // can run into a different arc or child at a trim node (including the seam).
            const auto& before = pieces[start ? start - 1 : pieces.size() - 1]->provenance;
            const auto& after = pieces[i % pieces.size()]->provenance;
            const auto& breaks = source.breaks();
            const double left = source.closed() && p.sourceCornerParameter == breaks.front()
                                    ? breaks.back() : p.sourceCornerParameter;
            if (!before.arcCentre.valid && !after.arcCentre.valid &&
                before.sourceT1 == left && after.sourceT0 == p.sourceCornerParameter) {
                path.miters.push_back({chain.size()});
            } else {
                path.clippedCorner = true;
            }
        }
        if (s.arc && std::abs(s.sweep) >= 2.0 * M_PI) {
            if (std::abs(s.sweep) > 2.0 * M_PI + 32.0 * std::numeric_limits<double>::epsilon()) return false;
            const RS_Vector middle = s.pointAt(0.5);
            s.sweep *= 0.5;
            chain.push_back(s);
            chain.back().b = middle;
            s.startAngle += s.sweep;
            s.a = middle;
        }
        chain.push_back(s);
    }
    return true;
}

// Compare the stored children, in order, to the unsnapped intervals. In addition
// to endpoint agreement, check the direction and sweep so a wrapped arc fails.
bool matchesPath(const SegmentChain& expected, const SegmentChain& actual, const bool closed,
                 const double tolerance, double& maxError) {
    if (expected.size() != actual.size()) return false;
    for (size_t i = 0; i < actual.size(); ++i) {
        const auto& s = expected[i];
        const auto& t = actual[i];
        const double error = std::max(s.a.distanceTo(t.a), s.b.distanceTo(t.b));
        if (s.arc != t.arc || !(t.length() > tolerance) || !(error <= tolerance)) return false;
        maxError = std::max(maxError, error);
        if (s.arc) {
            if (s.sweep * t.sweep <= 0.0 || s.centre != t.centre || s.radius != t.radius ||
                std::abs(s.sweep - t.sweep) * s.radius > 2.0 * tolerance) return false;
        } else if (!(dot(s.b - s.a, t.b - t.a) > 0.0)) return false;
        if (i + 1 < actual.size() || closed) {
            const auto& next = actual[(i + 1) % actual.size()];
            if (t.b.distanceTo(next.a) > tolerance ||
                !LC_OffsetSourceDetail::sameEndpoint(t.b, next.a, std::max(t.length(), next.length())))
                return false;
        }
    }
    if (!closed) return true;
    const double area = signedArea(actual);
    return std::abs(area) > tolerance * tolerance && (area > 0.0) == (signedArea(expected) > 0.0);
}

LC_OffsetSegment relativeTo(LC_OffsetSegment s, const RS_Vector& origin) {
    s.a -= origin;
    s.b -= origin;
    if (s.arc) s.centre -= origin;
    return s;
}

// Allow only world-coordinate roundoff at the inclusive four-radius limit.
double miterBound(double radius, const RS_Vector& vertex, double tolerance) {
    const double limit = 4.0 * radius;
    return limit + std::min(tolerance, 8.0 * g_eps * std::max(limit, vertex.magnitude()));
}

bool chargeMiter(const LC_CurveOffsetOptions& options, LC_IntersectionWorkStats& work) {
    if (work.totalBoxPairs >= options.maxIntersectionPairs) return false;
    ++work.totalBoxPairs;
    ++work.refinementBoxPairs;
    return true;
}

// Intersect finite, directed extensions. A tip within 4r of the vertex is
// at most 5r from either shoulder. An arc taking the long way around to an
// intersection behind the shoulder is never a continuation.
bool miterTip(const SegmentChain& chain, Miter& proposal, const double tolerance) {
    const size_t i = proposal.corner;
    const auto& join = chain[i];
    const auto& before = chain[i == 0 ? chain.size() - 1 : i - 1];
    const auto& after = chain[(i + 1) % chain.size()];
    if (chain.size() < 3 || before.b.distanceTo(join.a) > tolerance ||
        after.a.distanceTo(join.b) > tolerance) return false;
    const auto extend = [&](LC_OffsetSegment s) {
        s = relativeTo(s, join.centre);
        const auto end = s.b;
        if (s.arc) {
            s.startAngle += s.sweep;
            s.sweep = std::copysign(M_PI, s.sweep);
            s.b = s.centre * 2.0 - end;
        } else {
            s.b += (end - s.a) * (5.0 * join.radius / s.length());
        }
        s.a = end;
        return s;
    };
    const auto incoming = extend(before);
    const auto outgoing = extend(after.reversed());
    double shortest = std::numeric_limits<double>::infinity();
    bool unique = false;
    const double limit = miterBound(join.radius, join.centre, tolerance);
    for (const auto& tip : segmentIntersections(incoming, outgoing, 0.0)) {
        if (!(tip.magnitude() <= limit)) continue;
        auto legs = std::array{incoming, outgoing};
        const auto reaches = [&](LC_OffsetSegment& leg, const double sweep) {
            moveEndpoint(leg, false, tip);
            if (!(leg.length() > tolerance)) return false;
            if (!leg.arc) return true;
            return leg.sweep * sweep > 0.0 &&
                   (2.0 * M_PI - std::abs(leg.sweep + sweep)) * leg.radius > tolerance &&
                   std::abs(tip.distanceTo(leg.centre) - leg.radius) <= tolerance;
        };
        if (!reaches(legs[0], before.sweep) || !reaches(legs[1], -after.sweep)) continue;
        const double length = legs[0].length() + legs[1].length();
        if (std::abs(length - shortest) <= tolerance) unique = false;
        else if (length < shortest) {
            shortest = length;
            unique = true;
            proposal.legs = legs;
        }
    }
    if (!unique) return false;
    for (auto& leg : proposal.legs) leg = relativeTo(leg, -join.centre);
    return true;
}

// Sweep the boxes of the re-read children and source together. Charge even
// discarded candidates, bounding work on dense or nearly vertical inputs.
LC_IntersectionStatus checkTrimmedPaths(const SegmentChain& source, std::vector<TrimmedPath>& paths, const double distance,
                                        const LC_CurveOffsetOptions& options, LC_IntersectionWorkStats& work,
                                        const bool staging = false) {
    struct Item {
        const LC_OffsetSegment* segment;
        const LC_OffsetSegment* next;
        bool input;
        RS_Vector lo, hi;
        Miter* proposal;
        const LC_OffsetSegment* support;
    };
    const double tolerance = options.tolerance.requestedGeometry;
    std::vector<Item> boxes;
    if (source.empty()) return LC_IntersectionStatus::AmbiguousTopology;
    // Check the stored world geometry in a common local frame. Otherwise the
    // intersection predicates' coordinate slack can exceed a small offset.
    const RS_Vector origin = source.front().a;
    RS_Vector minimum{0, 0};
    RS_Vector maximum = minimum;
    const auto add = [&](const LC_OffsetSegment& segment, const LC_OffsetSegment* next, bool input,
                         Miter* proposal = nullptr, const LC_OffsetSegment* support = nullptr) {
        RS_Vector lo, hi;
        relativeTo(segment, origin).box(lo, hi);
        minimum = RS_Vector::minimum(minimum, lo);
        maximum = RS_Vector::maximum(maximum, hi);
        const double margin = input ? distance : tolerance;
        const RS_Vector pad{margin, margin};
        boxes.push_back({&segment, next, input, lo - pad, hi + pad, proposal, support});
    };
    const auto addChain = [&](const SegmentChain& chain, const bool closed) {
        const bool input = &chain == &source;
        for (size_t i = 0; i < chain.size(); ++i) {
            const auto* next = i + 1 < chain.size() ? &chain[i + 1] : (closed ? &chain.front() : nullptr);
            add(chain[i], next, input);
        }
    };
    addChain(source, false);
    for (auto& path : paths) {
        const auto& chain = path.stored;
        addChain(chain, path.closed);
        for (auto& proposal : path.miters) {
            if (!chargeMiter(options, work)) return LC_IntersectionStatus::LimitExceeded;
            if (!miterTip(chain, proposal, options.tolerance.evaluation + options.tolerance.nodeMerge)) {
                proposal.conflict = true;
                continue;
            }
            const size_t i = proposal.corner;
            add(proposal.legs[0], &chain[i], false, &proposal, &chain[i == 0 ? chain.size() - 1 : i - 1]);
            add(proposal.legs[1], &chain[i], false, &proposal, &chain[(i + 1) % chain.size()]);
        }
    }
    if (maximum.y - minimum.y > maximum.x - minimum.x) {
        for (auto& box : boxes) {
            std::swap(box.lo.x, box.lo.y);
            std::swap(box.hi.x, box.hi.y);
        }
    }
    std::sort(boxes.begin(), boxes.end(), [](const Item& a, const Item& b) { return a.lo.x < b.lo.x; });
    for (size_t i = 0; i < boxes.size(); ++i) {
        const auto& a = boxes[i];
        for (size_t j = i + 1; j < boxes.size() && boxes[j].lo.x <= a.hi.x; ++j) {
            if (work.totalBoxPairs >= options.maxIntersectionPairs) return LC_IntersectionStatus::LimitExceeded;
            ++work.totalBoxPairs;
            ++work.candidateBoxPairs;
            const auto& b = boxes[j];
            if (staging && !a.proposal && !b.proposal) continue;
            if (b.lo.y > a.hi.y || b.hi.y < a.lo.y || (a.input && b.input)) continue;
            const auto s = relativeTo(*a.segment, origin);
            const auto t = relativeTo(*b.segment, origin);
            if (a.proposal || b.proposal) {
                // A leg continues its support and replaces its own corner. Check
                // it against every other retained child, even one slated for
                // removal. Discard both conflicting edits regardless of order.
                const auto& leg = a.proposal ? a : b;
                const auto& other = a.proposal ? b : a;
                if (other.segment == leg.support || other.segment == leg.next) continue;
                if (other.input) {
                    if (segmentDistance(s, t) >= distance - tolerance) continue;
                } else {
                    const auto hits = segmentIntersections(s, t, 0.0);
                    // Rounding the tip back to world coordinates can separate
                    // the two supports slightly. Only additional hits conflict.
                    if (hits.empty() || (leg.proposal == other.proposal && hits.size() == 1 &&
                                         hits.front().distanceTo(s.b) <= tolerance)) continue;
                }
                leg.proposal->conflict = true;
                if (other.proposal) other.proposal->conflict = true;
                continue;
            }
            if (a.input || b.input) {
                if (!(segmentDistance(s, t) >= distance - tolerance)) return LC_IntersectionStatus::AmbiguousTopology;
                continue;
            }
            // A shared interval contributes both its ends. Permit one hit per
            // joint, including both joints of a two-child ring. In that ring
            // opposite sweeps on the same circle would retrace the whole arc.
            bool atS = a.next == b.segment;
            bool atT = b.next == a.segment;
            if (atS && atT && s.arc && t.arc && s.sweep * t.sweep < 0.0 &&
                s.centre.distanceTo(t.centre) <= tolerance && std::abs(s.radius - t.radius) <= tolerance)
                return LC_IntersectionStatus::AmbiguousTopology;
            for (const auto& point : segmentIntersections(s, t, 0.0)) {
                if (atS && point.distanceTo(s.b) <= tolerance) atS = false;
                else if (atT && point.distanceTo(t.b) <= tolerance) atT = false;
                else return LC_IntersectionStatus::AmbiguousTopology;
            }
        }
    }
    return LC_IntersectionStatus::Ok;
}

// A trimmed round join can consume a line whose miter tips would still
// leave a forward span. Try the shifted lines together, but only for one
// open chain with intact endpoints. Keep the ordinary proposals on conflict.
LC_IntersectionStatus recoverLineMiters(const SegmentChain& source, TrimmedPath& path, double d,
                                        const LC_CurveOffsetOptions& options, LC_IntersectionWorkStats& work) {
    constexpr auto unchanged = LC_IntersectionStatus::Ok;
    if (path.closed || source.size() < 3 ||
        std::any_of(source.begin(), source.end(), [](const auto& s) { return s.arc; })) return unchanged;

    const double tolerance = options.tolerance.evaluation + options.tolerance.nodeMerge;
    std::vector<TrimmedPath> candidate(1);
    auto& chain = candidate.front().stored;
    chain.resize(source.size());
    std::vector<RS_Vector> directions;
    directions.reserve(source.size());
    for (const auto& line : source) directions.push_back((line.b - line.a) / line.length());
    const auto shift = [d](const RS_Vector& u) { return RS_Vector{-u.y * d, u.x * d}; };
    chain.front().a = source.front().a + shift(directions.front());
    chain.back().b = source.back().b + shift(directions.back());
    if (chain.front().a.distanceTo(path.stored.front().a) > tolerance ||
        chain.back().b.distanceTo(path.stored.back().b) > tolerance) return unchanged;

    const auto join = [&](size_t i, size_t j) {
        const auto& v = directions[i];
        const auto& u = directions[j];
        const auto& corner = source[i].b;
        const auto delta = source[j].a - corner;
        RS_Vector tip;
        if (j == i + 1) {
            // The bisector also handles a straight continuation.
            const double scale = 1.0 + dot(v, u);
            if (scale <= 0.0) return false;
            tip = (shift(v) + shift(u)) / scale;
        } else {
            const double den = cross(v, u);
            if (std::abs(den) <= options.angleTolerance) return false;
            tip = shift(v) + v * (cross(delta + shift(u) - shift(v), u) / den);
        }
        const auto point = corner + tip;
        if (!isFinite(point) || tip.magnitude() > miterBound(std::abs(d), corner, tolerance) ||
            (tip - delta).magnitude() > miterBound(std::abs(d), source[j].a, tolerance) ||
            std::abs(cross(v, point - corner) - d) > tolerance ||
            std::abs(cross(u, point - source[j].a) - d) > tolerance) return false;
        chain[i].b = chain[j].a = point;
        return true;
    };
    const auto forward = [&](size_t i) { return dot(chain[i].b - chain[i].a, directions[i]) > tolerance; };
    for (size_t i = 1; i < chain.size(); ++i) {
        if (!chargeMiter(options, work)) return LC_IntersectionStatus::LimitExceeded;
        if (!join(i - 1, i)) return unchanged;
    }

    // Decide which spans collapsed before changing any joints. Never trim
    // a terminal span or resolve adjacent collapses in traversal order.
    std::vector<bool> collapsed(chain.size());
    for (size_t i = 0; i < chain.size(); ++i) collapsed[i] = !forward(i);
    if (collapsed.front() || collapsed.back()) return unchanged;
    for (size_t i = 1; i + 1 < chain.size(); ++i) {
        if (!collapsed[i]) continue;
        if (collapsed[i + 1]) return unchanged;
        if (!chargeMiter(options, work)) return LC_IntersectionStatus::LimitExceeded;
        if (!join(i - 1, i + 1)) return unchanged;
    }
    for (const auto* piece : path.pieces) {
        if (piece->provenance.arcCentre.valid) continue;
        // A sharp join may trim a shoulder but must still overlap each
        // retained straight interval. Each line has one adapter span.
        const auto i = piece->provenance.sourceSpan;
        if (i >= chain.size() || collapsed[i] ||
            dot(piece->bezier.back() - chain[i].a, directions[i]) <= tolerance ||
            dot(chain[i].b - piece->bezier.front(), directions[i]) <= tolerance) return unchanged;
    }
    size_t kept = 0;
    for (size_t i = 0; i < chain.size(); ++i) {
        if (collapsed[i]) continue;
        if (!forward(i)) return unchanged;
        chain[kept++] = chain[i];
    }
    chain.resize(kept);
    const auto status = checkTrimmedPaths(source, candidate, std::abs(d), options, work);
    if (status == LC_IntersectionStatus::Ok) {
        path.stored = std::move(chain);
        path.miters.clear();
    }
    return status == LC_IntersectionStatus::LimitExceeded ? status : unchanged;
}

void applyMiters(TrimmedPath& path) {
    auto& chain = path.stored;
    std::vector<bool> removed(chain.size());
    for (const auto& proposal : path.miters) {
        if (proposal.conflict) continue;
        const size_t i = proposal.corner;
        const auto& tip = proposal.legs[0].b;
        moveEndpoint(chain[i == 0 ? chain.size() - 1 : i - 1], false, tip);
        moveEndpoint(chain[(i + 1) % chain.size()], true, tip);
        removed[i] = true;
    }
    size_t retained = 0;
    for (size_t i = 0; i < chain.size(); ++i) {
        if (!removed[i]) chain[retained++] = chain[i];
    }
    chain.resize(retained);
    path.miters.clear();
}

LC_CurveOffsetStatus exactPolylineEntity(TrimmedPath& path, const LC_CurveOffsetOptions& options, double& maxError,
                                         std::unique_ptr<RS_Entity>& entity) {
    const double tolerance = options.tolerance.evaluation + options.tolerance.nodeMerge;
    auto expected = std::move(path.stored);
    auto chain = expected;
    for (size_t i = path.closed ? 0 : 1; i < chain.size(); ++i) {
        if (!recoverJoint(chain[i == 0 ? chain.size() - 1 : i - 1], chain[i], tolerance))
            return LC_CurveOffsetStatus::AmbiguousTopology;
    }
    // Like RS_Polyline::endPolyline(), keep the last distinct vertex as the
    // endpoint. The closing segment itself returns to the start.
    LC_OffsetPolylineData data{chain.front().a, path.closed ? chain.back().a : chain.back().b, path.closed, {}};
    data.segments.reserve(chain.size());
    for (const auto& s : chain) appendSegment(data, s);
    entity = LC_OffsetSourceGeometry{std::move(data)}.makeOutputEntity();
    if (!entity) return LC_CurveOffsetStatus::FitFailed;
    path.stored = storedSegments(static_cast<const RS_Polyline&>(*entity));
    if (!matchesPath(expected, path.stored, path.closed, tolerance, maxError)) return LC_CurveOffsetStatus::FitFailed;
    return LC_CurveOffsetStatus::Ok;
}

} // namespace

} // namespace LC_CurveOffsetInternal

using namespace LC_CurveOffsetInternal;

std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::captureOrdered(const RS_Polyline& source) {
    if (source.size() > LC_OffsetSourceDetail::MaximumSourceItems) return std::nullopt;
    for (const auto* child : source) {
        if (!child || child->isDeleted()) return std::nullopt;
        // Reorienting an arc rebuilds its rendering fields. Refuse malformed
        // input before it can be repaired here or rejected later by the wire.
        if (const auto* arc = dynamic_cast<const RS_Arc*>(child)) {
            const auto& d = arc->getData();
            if (!std::isfinite(d.startAngleDegrees) || !std::isfinite(d.otherAngleDegrees) ||
                !std::isfinite(d.angularLength)) return std::nullopt;
        }
    }
    // Preserve the exact stored arc parameters when the children are already in order.
    if (auto captured = captureForGeneration(source)) return captured;
    auto ordered = orderedPolyline(source);
    if (!ordered || !ordered->isWellFormedForGeneration()) return std::nullopt;
    return ordered;
}

namespace LC_CurveOffset {

static LC_CurveOffsetMaterializationResult materialize(const RS_Entity& source,
                                                       const LC_CurveOffsetGeometryResult& geometry,
                                                       const LC_CurveOffsetOptions& options,
                                                       const LC_OffsetSourceBudget& budget,
                                                       const bool exactPolyline, const bool miter = false) {
    LC_CurveOffsetMaterializationResult result;
    result.sampleUnits = geometry.exactSamples;
    result.intersectionDiagnostics = geometry.intersectionDiagnostics;
    if (!validDirectOptions(options) || !isValidOffsetBudget(budget)) {
        result.status = LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    if (geometry.status == LC_CurveOffsetStatus::Ok && geometry.branches.empty() &&
        options.mode != LC_CurveOffsetMode::Direct && std::isfinite(geometry.signedDistance)) {
        result.status = LC_CurveOffsetStatus::Ok; // trimmed or shrunk away entirely
        result.validationLevel = LC_OffsetValidationLevel::SampledBidirectional;
        result.maxObservedError = 0.0;
        return result;
    }
    if (geometry.status != LC_CurveOffsetStatus::Ok || geometry.branches.empty() ||
        !std::isfinite(geometry.signedDistance)) {
        result.status = (geometry.status != LC_CurveOffsetStatus::Ok) ? geometry.status
                                                                      : LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    if (geometry.branches.size() > options.maxOutputBranches) {
        result.status = LC_CurveOffsetStatus::LimitExceeded;
        return result;
    }
    const std::unique_ptr<OffsetSource> adapter = makeSource(source);
    SourceScale scale;
    if (adapter == nullptr || adapter->breaks().size() < 2 ||
        !computeScale(*adapter, std::abs(geometry.signedDistance), scale)) {
        result.status = LC_CurveOffsetStatus::InvalidSource;
        return result;
    }
    const double domain = adapter->breaks().back() - adapter->breaks().front();

    // Everything is built in local ownership and handed over only complete.
    std::vector<std::vector<LC_OffsetCubicPiece>> validated;
    double maxError = 0.0;
    std::size_t pieceCount = 0;
    std::size_t samples = geometry.exactSamples; // the limit is per source, over all branches
    for (const LC_OffsetBranch& branch : geometry.branches) {
        const std::size_t left = budget.maxCubicPieces - std::min(budget.maxCubicPieces, pieceCount);
        Materializer materializer{*adapter, options, left, scale.numericFloor / domain,
                                  samples};
        std::vector<LC_OffsetCubicPiece> pieces;
        double branchError = 0.0;
        const LC_CurveOffsetStatus status = materializer.run(branch, pieces, branchError);
        result.sampleUnits = materializer.samples();
        if (status != LC_CurveOffsetStatus::Ok) {
            result.status = status;
            return result;
        }
        samples = materializer.samples();
        pieceCount += pieces.size();
        result.attemptedOutputUsage.cubicPieces = pieceCount;
        maxError = std::max(maxError, branchError);
        validated.push_back(std::move(pieces));
    }

    std::vector<TrimmedPath> paths;
    SegmentChain input;
    const auto* polyline = exactPolyline ? asPolylineSource(*adapter) : nullptr;
    if (exactPolyline) {
        if (!polyline || !trimmedPaths(validated, geometry, adapter->closed(), paths)) {
            result.status = LC_CurveOffsetStatus::AmbiguousTopology;
            return result;
        }
        if (paths.size() > budget.maxOutputEntities) {
            result.status = LC_CurveOffsetStatus::LimitExceeded;
            return result;
        }
        for (auto& path : paths) {
            if (!reconstructPath(*adapter, *polyline, path, options, result.sampleUnits, miter)) {
                result.status = result.sampleUnits > options.maxSamples ? LC_CurveOffsetStatus::LimitExceeded
                                                                       : LC_CurveOffsetStatus::FitFailed;
                return result;
            }
        }
        auto& diagnostics = result.intersectionDiagnostics;
        diagnostics = {};
        diagnostics.stage = LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::MaterializedOutput;
        input = storedSegments(static_cast<const RS_Polyline&>(source));
        if (!adapter->closed() && paths.size() == 1 && paths.front().clippedCorner) {
            diagnostics.status = recoverLineMiters(input, paths.front(), geometry.signedDistance,
                                                   options, diagnostics.work);
            result.status = fromIntersectionStatus(diagnostics.status);
            if (result.status != LC_CurveOffsetStatus::Ok) return result;
        }
        if (std::any_of(paths.begin(), paths.end(), [](const auto& p) { return !p.miters.empty(); })) {
            diagnostics.status = checkTrimmedPaths(input, paths, std::abs(geometry.signedDistance), options,
                                                   diagnostics.work, true);
            result.status = fromIntersectionStatus(diagnostics.status);
            if (result.status != LC_CurveOffsetStatus::Ok) return result;
            for (auto& path : paths) applyMiters(path);
        }
    } else if (options.nodeIntersections || options.mode != LC_CurveOffsetMode::Direct) {
        // The fitted pieces, not only the exact offset, may cross only at its
        // nodes: a fit within tolerance can still add a crossing.
        std::vector<std::vector<std::array<RS_Vector, 4>>> nets(validated.size());
        for (size_t b = 0; b < validated.size(); ++b) {
            for (const LC_OffsetCubicPiece& piece : validated[b]) {
                nets[b].push_back(piece.bezier);
            }
        }
        const auto curves = LC_CurveOffsetInternal::makePieceCurves(nets, branchSuccessors(geometry.branches));
        LC_IntersectionOptions query;
        query.tolerance = options.tolerance.nodeMerge;
        query.maxBoxPairs = options.maxIntersectionPairs;
        query.allowSubToleranceSelfLoops = false;
        const LC_IntersectionResult found = findIntersections(*curves, query);
        result.intersectionDiagnostics.stage = LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::MaterializedOutput;
        result.intersectionDiagnostics.status = found.status;
        result.intersectionDiagnostics.work = found.work;
        result.intersectionDiagnostics.nodeMatchComparisons = 0;
        result.intersectionDiagnostics.hasFailureDomain = found.hasFailureDomain;
        result.intersectionDiagnostics.failureDomain = found.failureDomain;
        result.intersectionDiagnostics.failureDepth = found.failureDepth;
        if (found.status != LC_IntersectionStatus::Ok) {
            result.status = fromIntersectionStatus(found.status);
            return result;
        }
        // A radius check is necessary for both normal offsets and corner arcs,
        // but it does not prove that two nearby intersections are the same node.
        bool sampleLimitReached = false;
        const bool regularUniformProvenance = std::all_of(validated.begin(), validated.end(),
            [&](const auto& pieces) {
                return std::all_of(pieces.begin(), pieces.end(), [&](const LC_OffsetCubicPiece& piece) {
                    return !piece.provenance.arcCentre.valid &&
                           piece.provenance.signedDistance == geometry.signedDistance;
                });
            });
        // A monotone regular offset interval cannot contain both occurrences of a crossing.
        const auto incompatibleRegularOccurrences = [&](const LC_ParametricIntersection& node) {
            if (!regularUniformProvenance || node.kind != LC_ParametricIntersection::Kind::Transverse ||
                !std::isfinite(node.parameterA) || !std::isfinite(node.parameterB)) {
                return false;
            }
            const auto& sourceBreaks = adapter->breaks();
            const double lo = std::min(node.parameterA, node.parameterB);
            const double hi = std::max(node.parameterA, node.parameterB);
            if (lo <= sourceBreaks.front() || hi >= sourceBreaks.back() ||
                std::binary_search(sourceBreaks.begin(), sourceBreaks.end(), lo) ||
                std::binary_search(sourceBreaks.begin(), sourceBreaks.end(), hi)) {
                return false;
            }
            const auto nextBreak = std::upper_bound(sourceBreaks.begin(), sourceBreaks.end(), lo);
            if (nextBreak != sourceBreaks.end() && *nextBreak < hi) return false;
            if (samples >= options.maxSamples) {
                sampleLimitReached = true;
                return false;
            }
            ++samples;
            result.sampleUnits = samples;
            if (lo < hi) {
                LC_CurveJetBounds bounds;
                // Q' = (1 - d*kappa) C': a fixed sign for either component
                // of C' and for the offset factor makes Q strictly monotone.
                return adapter->boundJetWithProducts(lo, hi, bounds) &&
                       (bounds.dx.excludesZero() || bounds.dy.excludesZero()) &&
                       bounds.speedSquared().isPositive() &&
                       bounds.offsetFactorNumerator(geometry.signedDistance).excludesZero();
            }
            LC_CurveJet jet;
            return adapter->jet(node.parameterA, LC_CurveEvaluationSide::Interior, jet) &&
                   isFinite(jet.first) && std::hypot(jet.first.x, jet.first.y) > scale.numericFloor / domain;
        };
        // PieceCurves parameterizes each branch's validated Beziers by [i, i+1].
        const auto occurrenceConsistent = [&](const std::size_t branch, const double pieceParameter,
                                              const double parameter, const RS_Vector& point) {
            if (branch >= validated.size() || !std::isfinite(pieceParameter) ||
                pieceParameter < 0.0 || pieceParameter > static_cast<double>(validated[branch].size())) {
                return false;
            }
            const double slack = options.tolerance.requestedGeometry + options.tolerance.nodeMerge +
                                 scale.numericFloor;
            if (!std::isfinite(slack) || !isFinite(point)) return false;
            const auto provenanceMatches = [&](const LC_OffsetBranchProvenance& provenance) {
                if (provenance.arcCentre.valid) {
                    if (!isFinite(provenance.arcCentre) || !std::isfinite(provenance.sourceT0) ||
                        !std::isfinite(provenance.sourceT1) || !std::isfinite(provenance.signedDistance)) {
                        return false;
                    }
                    const double radius = std::abs(provenance.signedDistance);
                    const double dx = point.x - provenance.arcCentre.x;
                    const double dy = point.y - provenance.arcCentre.y;
                    if (!(radius > 0.0) || std::abs(std::hypot(dx, dy) - radius) > slack) return false;
                    const double middle = 0.5 * (provenance.sourceT0 + provenance.sourceT1);
                    const double angle = std::atan2(dy, dx);
                    const double unwrapped = angle + 2.0 * M_PI * std::round((middle - angle) / (2.0 * M_PI));
                    const double angleSlack = slack / radius + 32.0 * g_eps;
                    if (unwrapped < std::min(provenance.sourceT0, provenance.sourceT1) - angleSlack ||
                        unwrapped > std::max(provenance.sourceT0, provenance.sourceT1) + angleSlack) {
                        return false;
                    }
                    if (std::isfinite(parameter)) {
                        bool cornerMatch = false;
                        const auto& sourcePieces = geometry.branches[branch].cubicPieces;
                        for (std::size_t k = 0; k < sourcePieces.size(); ++k) {
                            const auto& candidate = sourcePieces[k].provenance;
                            if (candidate.arcCentre.valid) continue;
                            if ((k > 0 && sourcePieces[k - 1].provenance.arcCentre.valid &&
                                 parameter == candidate.sourceT0) ||
                                (k + 1 < sourcePieces.size() && sourcePieces[k + 1].provenance.arcCentre.valid &&
                                 parameter == candidate.sourceT1)) {
                                cornerMatch = true;
                                break;
                            }
                        }
                        if (!cornerMatch) return false;
                    } else if (!std::isnan(parameter)) {
                        return false;
                    }
                    return true;
                }

                if (!std::isfinite(parameter) || !std::isfinite(provenance.sourceT0) ||
                    !std::isfinite(provenance.sourceT1) ||
                    parameter < std::min(provenance.sourceT0, provenance.sourceT1) ||
                    parameter > std::max(provenance.sourceT0, provenance.sourceT1) ||
                    parameter < adapter->breaks().front() || parameter > adapter->breaks().back()) {
                    return false;
                }
                if (samples >= options.maxSamples) {
                    sampleLimitReached = true;
                    return false;
                }
                ++samples;
                result.sampleUnits = samples;
                OffsetJet exact;
                LC_CurveEvaluationSide side = LC_CurveEvaluationSide::Interior;
                if (parameter == provenance.sourceT0) {
                    side = provenance.forward ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
                } else if (parameter == provenance.sourceT1) {
                    side = provenance.forward ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right;
                }
                const LC_CurveOffsetStatus status = computeOffsetJet(
                    *adapter, provenance.signedDistance, scale.numericFloor / domain, parameter,
                    side, exact);
                return status == LC_CurveOffsetStatus::Ok && isFinite(exact.point) &&
                       exact.point.distanceTo(point) <= slack;
            };

            const std::size_t pieceCount = validated[branch].size();
            if (pieceCount == 0) return false;
            const double nearest = std::round(pieceParameter);
            if (std::abs(pieceParameter - nearest) <=
                16.0 * g_eps * std::max(1.0, std::abs(pieceParameter))) {
                const std::size_t boundary = static_cast<std::size_t>(nearest);
                if (boundary < pieceCount && provenanceMatches(validated[branch][boundary].provenance)) return true;
                if (boundary > 0 && provenanceMatches(validated[branch][boundary - 1].provenance)) return true;
                return false;
            }
            return provenanceMatches(validated[branch][static_cast<std::size_t>(pieceParameter)].provenance);
        };
        const auto trimmedOccurrenceConsistent = [&](const std::size_t outputBranch, const double pieceParameter,
                                                     const std::size_t nodingBranch, const double parameter,
                                                     const RS_Vector& point) {
            if (outputBranch >= validated.size() || !std::isfinite(pieceParameter) ||
                pieceParameter < 0.0 || pieceParameter > static_cast<double>(validated[outputBranch].size()) ||
                !std::isfinite(parameter) || parameter < adapter->breaks().front() ||
                parameter > adapter->breaks().back()) return false;
            const std::size_t pieceCount = validated[outputBranch].size();
            if (pieceCount == 0) return false;
            const double slack = options.tolerance.requestedGeometry + options.tolerance.nodeMerge +
                                 scale.numericFloor;
            if (!std::isfinite(slack) || !isFinite(point)) return false;
            const auto matchesPiece = [&](const LC_OffsetBranchProvenance& provenance) {
                if (provenance.nodingBranch != nodingBranch || !std::isfinite(provenance.sourceT0) ||
                    !std::isfinite(provenance.sourceT1) || !std::isfinite(provenance.signedDistance)) {
                    return false;
                }
                if (provenance.arcCentre.valid) {
                    if (!std::isfinite(provenance.sourceCornerParameter) ||
                        parameter != provenance.sourceCornerParameter || !isFinite(provenance.arcCentre)) {
                        return false;
                    }
                    const double radius = std::abs(provenance.signedDistance);
                    const double dx = point.x - provenance.arcCentre.x;
                    const double dy = point.y - provenance.arcCentre.y;
                    if (!(radius > 0.0) || std::abs(std::hypot(dx, dy) - radius) > slack) return false;
                    const double middle = 0.5 * (provenance.sourceT0 + provenance.sourceT1);
                    const double angle = std::atan2(dy, dx);
                    const double unwrapped = angle + 2.0 * M_PI * std::round((middle - angle) / (2.0 * M_PI));
                    const double angleSlack = slack / radius + 32.0 * g_eps;
                    return unwrapped >= std::min(provenance.sourceT0, provenance.sourceT1) - angleSlack &&
                           unwrapped <= std::max(provenance.sourceT0, provenance.sourceT1) + angleSlack;
                }
                const double lo = std::min(provenance.sourceT0, provenance.sourceT1);
                const double hi = std::max(provenance.sourceT0, provenance.sourceT1);
                const double evaluationParameter = std::clamp(parameter, lo, hi);
                // A near trimmed endpoint is not evidence for an unrelated source occurrence.
                if (parameter != evaluationParameter) {
                    if (samples >= options.maxSamples) {
                        sampleLimitReached = true;
                        return false;
                    }
                    ++samples;
                    result.sampleUnits = samples;
                    OffsetJet occurrence;
                    const auto side = parameter < lo ? LC_CurveEvaluationSide::Right
                                                     : LC_CurveEvaluationSide::Left;
                    const LC_CurveOffsetStatus occurrenceStatus = computeOffsetJet(
                        *adapter, provenance.signedDistance, scale.numericFloor / domain,
                        parameter, side, occurrence);
                    if (occurrenceStatus != LC_CurveOffsetStatus::Ok || !isFinite(occurrence.point) ||
                        occurrence.point.distanceTo(point) > slack) return false;
                }
                if (samples >= options.maxSamples) {
                    sampleLimitReached = true;
                    return false;
                }
                ++samples;
                result.sampleUnits = samples;
                LC_CurveEvaluationSide side = LC_CurveEvaluationSide::Interior;
                if (evaluationParameter == provenance.sourceT0) {
                    side = provenance.forward ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
                } else if (evaluationParameter == provenance.sourceT1) {
                    side = provenance.forward ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right;
                }
                OffsetJet exact;
                const LC_CurveOffsetStatus status = computeOffsetJet(
                    *adapter, provenance.signedDistance, scale.numericFloor / domain, evaluationParameter, side, exact);
                return status == LC_CurveOffsetStatus::Ok && isFinite(exact.point) &&
                       exact.point.distanceTo(point) <= slack;
            };
            const double nearest = std::round(pieceParameter);
            if (std::abs(pieceParameter - nearest) <=
                16.0 * g_eps * std::max(1.0, std::abs(pieceParameter))) {
                const std::size_t boundary = static_cast<std::size_t>(nearest);
                if (boundary < pieceCount && matchesPiece(validated[outputBranch][boundary].provenance)) return true;
                if (boundary > 0 && matchesPiece(validated[outputBranch][boundary - 1].provenance)) return true;
                return false;
            }
            return matchesPiece(validated[outputBranch][static_cast<std::size_t>(pieceParameter)].provenance);
        };
        for (const LC_ParametricIntersection& x : found.intersections) {
            bool atNode = false;
            for (const LC_ParametricIntersection& node : geometry.intersections) {
                if (found.work.totalBoxPairs >= options.maxIntersectionPairs ||
                    result.intersectionDiagnostics.nodeMatchComparisons >=
                        options.maxIntersectionPairs - found.work.totalBoxPairs) {
                    result.intersectionDiagnostics.status = LC_IntersectionStatus::LimitExceeded;
                    result.status = LC_CurveOffsetStatus::LimitExceeded;
                    return result;
                }
                ++result.intersectionDiagnostics.nodeMatchComparisons;
                if (!(node.point.distanceTo(x.point) <= options.tolerance.requestedGeometry)) continue;
                if (incompatibleRegularOccurrences(node)) continue;
                if (sampleLimitReached) {
                    result.status = LC_CurveOffsetStatus::LimitExceeded;
                    return result;
                }
                if (options.mode == LC_CurveOffsetMode::Trimmed) {
                    const bool trimmedPairConsistent =
                        (trimmedOccurrenceConsistent(x.branchA, x.parameterA, node.branchA, node.parameterA,
                                                     node.point) &&
                         trimmedOccurrenceConsistent(x.branchB, x.parameterB, node.branchB, node.parameterB,
                                                     node.point)) ||
                        (trimmedOccurrenceConsistent(x.branchB, x.parameterB, node.branchA, node.parameterA,
                                                     node.point) &&
                         trimmedOccurrenceConsistent(x.branchA, x.parameterA, node.branchB, node.parameterB,
                                                     node.point));
                    if (trimmedPairConsistent) {
                        atNode = true;
                        break;
                    }
                }
                if (sampleLimitReached) {
                    result.status = LC_CurveOffsetStatus::LimitExceeded;
                    return result;
                }
                const auto occurrencePairConsistent = [&](const std::size_t nodeBranchA,
                                                          const double nodeParameterA,
                                                          const std::size_t nodeBranchB,
                                                          const double nodeParameterB,
                                                          const double pieceParameterA,
                                                          const double pieceParameterB) {
                    return (nodeBranchA == x.branchA && nodeBranchB == x.branchB &&
                               occurrenceConsistent(nodeBranchA, pieceParameterA, nodeParameterA, node.point) &&
                               occurrenceConsistent(nodeBranchB, pieceParameterB, nodeParameterB, node.point)) ||
                           (nodeBranchA == x.branchB && nodeBranchB == x.branchA &&
                               occurrenceConsistent(nodeBranchA, pieceParameterB, nodeParameterA, node.point) &&
                               occurrenceConsistent(nodeBranchB, pieceParameterA, nodeParameterB, node.point));
                };
                if (options.mode != LC_CurveOffsetMode::Trimmed &&
                    occurrencePairConsistent(node.branchA, node.parameterA, node.branchB, node.parameterB,
                                             x.parameterA, x.parameterB)) {
                    atNode = true;
                    break;
                }
                if (sampleLimitReached) {
                    result.status = LC_CurveOffsetStatus::LimitExceeded;
                    return result;
                }
            }
            if (!atNode) {
                result.status = LC_CurveOffsetStatus::AmbiguousTopology;
                return result;
            }
        }
    }

    // Publish only after charging every output tree, including any joined chains.
    std::vector<std::unique_ptr<RS_Entity>> entities;
    LC_OffsetOutputUsage usage;
    usage.cubicPieces = pieceCount;
    const size_t count = polyline ? paths.size() : validated.size();
    for (size_t b = 0; b < count; ++b) {
        if (usage.outputEntities >= budget.maxOutputEntities) {
            result.status = LC_CurveOffsetStatus::LimitExceeded;
            return result;
        }
        std::unique_ptr<RS_Entity> entity;
        if (polyline) {
            result.status = exactPolylineEntity(paths[b], options, maxError, entity);
            if (result.status != LC_CurveOffsetStatus::Ok) return result;
        } else {
            entity = chainEntity(std::move(validated[b]), geometry.branches[b].closed, options, scale.numericFloor);
        }
        if (entity == nullptr) {
            result.status = LC_CurveOffsetStatus::FitFailed;
            return result;
        }
        ++result.attemptedOutputUsage.outputEntities;
        const LC_OffsetTreeCost cost =
            measureOffsetOutput({entity.get()}, budget.maxDeepEntities - std::min(budget.maxDeepEntities,
                                                                                usage.deepEntities));
        result.attemptedOutputUsage.deepEntities += cost.deepEntities;
        if (cost.status != LC_OffsetTreeStatus::Ok) {
            result.attemptedDeepCountComplete = false;
            result.status = cost.status == LC_OffsetTreeStatus::LimitExceeded ? LC_CurveOffsetStatus::LimitExceeded
                                                                              : LC_CurveOffsetStatus::FitFailed;
            return result;
        }
        usage.deepEntities += cost.deepEntities;
        ++usage.outputEntities;
        entities.push_back(std::move(entity));
    }

    if (polyline) {
        auto& diagnostics = result.intersectionDiagnostics;
        diagnostics.status = checkTrimmedPaths(input, paths, std::abs(geometry.signedDistance), options, diagnostics.work);
        result.status = fromIntersectionStatus(diagnostics.status);
        if (result.status != LC_CurveOffsetStatus::Ok) return result;
    }

    // a new entity, not a clone: only the drawing attributes come from the source
    for (const std::unique_ptr<RS_Entity>& entity : entities) {
        entity->setPen(source.getPen(false));
        entity->setLayer(source.getLayer());
    }
    result.entities = std::move(entities);
    result.usage = usage;
    result.validationLevel = LC_OffsetValidationLevel::SampledBidirectional;
    result.maxObservedError = maxError;
    result.status = LC_CurveOffsetStatus::Ok;
    return result;
}

LC_CurveOffsetMaterializationResult materializeBranches(const RS_Entity& source,
                                                        const LC_CurveOffsetGeometryResult& geometry,
                                                        const LC_CurveOffsetOptions& options,
                                                        const LC_OffsetSourceBudget& budget) {
    return materialize(source, geometry, options, budget, false);
}

} // namespace LC_CurveOffset

LC_CurveOffsetMaterializationResult LC_CurveOffsetInternal::createTrimmedPolylines(
    const RS_Polyline& source, const LC_CurveOffsetRequest& request, const LC_CurveOffsetOptions& options,
    const LC_OffsetSourceBudget& budget, const bool miter) {
    if (options.mode != LC_CurveOffsetMode::Trimmed || !isValidOffsetBudget(budget)) {
        LC_CurveOffsetMaterializationResult result;
        result.status = LC_CurveOffsetStatus::InvalidRequest;
        return result;
    }
    auto owned = normalizedPolyline(source);
    if (!owned) return {};
    owned->setPen(source.getPen(false));
    owned->setLayer(source.getLayer());
    // A collapsed interior arc can leave the two arms retracing one another.
    // Below node resolution even inverted arms could be snapped together.
    auto resolved = request;
    const auto& path = static_cast<const RS_Polyline&>(*owned);
    if (!path.isClosed() && request.distanceMagnitude > 0.0 && validDirectOptions(options)) {
        for (std::size_t i = 1; i + 1 < path.count(); ++i) {
            const auto* arc = dynamic_cast<const RS_Arc*>(path.entityAt(static_cast<int>(i)));
            if (!arc || 2.0 * std::abs(arc->getRadius() - request.distanceMagnitude) > options.tolerance.nodeMerge)
                continue;
            if (resolved.side == LC_CurveOffsetSide::FromDirectionPoint) {
                const auto pick = LC_CurveOffset::resolveSide(path, request.directionPoint, options);
                if (pick.status != LC_CurveOffsetStatus::Ok) break;
                resolved.side = pick.side;
            }
            if (resolved.side == (arc->isReversed() ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left)) {
                LC_CurveOffsetMaterializationResult refused;
                refused.status = LC_CurveOffsetStatus::AmbiguousTopology;
                return refused;
            }
        }
    }
    const auto geometry = LC_CurveOffset::buildDirectBranches(*owned, resolved, options, budget);
    return LC_CurveOffset::materialize(*owned, geometry, options, budget, true, miter);
}
