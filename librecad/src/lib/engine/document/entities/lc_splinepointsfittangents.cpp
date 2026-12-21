/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Whether a spline-points entity's stored fit tangents still match the curve it draws.

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <boost/multiprecision/cpp_int.hpp>

#include "lc_splinepoints.h"
#include "lc_interval.h"

bool LC_SplinePoints::fitTangentsMatchCurve() const {
    return fitTangentsMatchCurveImpl(nullptr, nullptr);
}

bool LC_SplinePoints::fitTangentsMatchCurve(std::size_t maxPointSegmentChecks,
                                           bool& limitExceeded) const {
    limitExceeded = false;
    return fitTangentsMatchCurveImpl(&maxPointSegmentChecks, &limitExceeded);
}

bool LC_SplinePoints::fitTangentChecksWithinBudget(std::size_t fitPoints,
                                                   std::size_t segments,
                                                   std::size_t budget) noexcept {
    const std::size_t interior = fitPoints > 2 ? fitPoints - 2 : 0;
    return segments == 0 || interior <= budget / segments;
}

bool LC_SplinePoints::fitTangentsMatchCurveImpl(const std::size_t* budget,
                                                bool* limitExceeded) const {
    const auto finitePlanar = [](const RS_Vector& point) {
        return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
               std::isfinite(point.z) && std::abs(point.z) <= RS_TOLERANCE;
    };
    if (!m_data.fitTangentsConstrained || m_data.closed || m_data.cut ||
        m_data.useControlPoints || m_data.splinePoints.size() < 2 ||
        m_data.controlPoints.size() < 2 || !std::isfinite(m_data.fitTolerance) ||
        m_data.fitTolerance <= 0.0 || !finitePlanar(m_data.fitStartTangent) ||
        !finitePlanar(m_data.fitEndTangent)) return false;
    // Bound validation scans as well as later point-by-span and subdivision
    // work. This also covers endpoint-only inputs, whose point/span product is
    // zero and would otherwise permit an unbounded control-net scan.
    constexpr std::size_t maxWork = std::size_t{1} << 20;
    const auto count = getSegmentCount();
    if (m_data.controlPoints.size() > maxWork || m_data.splinePoints.size() > maxWork ||
        !fitTangentChecksWithinBudget(m_data.splinePoints.size(), count, maxWork)) {
        if (limitExceeded) *limitExceeded = true;
        return false;
    }
    const double startMagnitude = m_data.fitStartTangent.magnitude();
    const double endMagnitude = m_data.fitEndTangent.magnitude();
    if (!std::isfinite(startMagnitude) || !std::isfinite(endMagnitude) ||
        (startMagnitude == 0.0 && endMagnitude == 0.0)) return false;

    double coordinateScale = 1.0;
    for (const auto& point : m_data.controlPoints) {
        if (!finitePlanar(point)) return false;
        coordinateScale = std::max({coordinateScale, std::abs(point.x),
                                    std::abs(point.y)});
    }
    for (const auto& point : m_data.splinePoints) {
        if (!finitePlanar(point)) return false;
        coordinateScale = std::max({coordinateScale, std::abs(point.x),
                                    std::abs(point.y)});
    }

    // Verify every generated segment before the nearest-point heuristic.
    // Its legacy traversal also forms join midpoints, so a nonfinite interior
    // join must be refused before either it or exact rational conversion runs.
    for (std::size_t i = 0; i < count; ++i) {
        LC_SplinePointsSegment segment;
        if (!tryGetSegment(i, segment)) return false;
    }
    const double endParameter = static_cast<double>(count);
    if (!(endParameter > 0.0) || !std::isfinite(endParameter)) return false;
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    if (!tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet) ||
        !tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, endJet))
        return false;

    const double pointTolerance = std::max(
        m_data.fitTolerance, 128.0 * std::numeric_limits<double>::epsilon() *
                                 coordinateScale);
    const auto matchesDirection = [coordinateScale](const RS_Vector& actual,
                                                     const RS_Vector& expected) {
        if (expected.magnitude() == 0.0) return true;
        const double actualLength = actual.magnitude();
        if (!std::isfinite(actualLength) || !(actualLength > 0.0)) return false;
        const double representationalError =
            16.0 * std::numeric_limits<double>::epsilon() * coordinateScale /
            actualLength;
        if (!std::isfinite(representationalError) ||
            representationalError > 1e-3) return false;
        // RS_Vector scalar division intentionally skips small divisors, so
        // dividing a tiny tangent that way would not produce a direction.
        // Divide components directly after checking finite nonzero magnitudes.
        const double expectedLength = expected.magnitude();
        const RS_Vector actualDirection{actual.x / actualLength, actual.y / actualLength,
                                        actual.z / actualLength};
        const RS_Vector expectedDirection{expected.x / expectedLength, expected.y / expectedLength,
                                          expected.z / expectedLength};
        return (actualDirection - expectedDirection).magnitude() <=
               std::max(1e-8, representationalError);
    };
    if (!matchesDirection(startJet.first, m_data.fitStartTangent) ||
        !matchesDirection(endJet.first, m_data.fitEndTangent)) return false;
    // The nearest-point solver proposes a parameter only. Prove each match
    // against the represented segment rather than accepting a rounded point
    // or extrapolation. The global limit also bounds no-budget callers.
    try {
        using Exact = boost::multiprecision::cpp_rational;
        const Exact exactTolerance{pointTolerance};
        const Exact exactToleranceSquared = exactTolerance * exactTolerance;
        const LC_Interval toleranceSquared = sqr(LC_Interval::point(pointTolerance));
        if (!toleranceSquared.isValid()) return false;
        const auto exactPointMatches = [&](const RS_Vector& curve, const RS_Vector& target) {
            const auto dx = LC_Interval::point(curve.x) - LC_Interval::point(target.x);
            const auto dy = LC_Interval::point(curve.y) - LC_Interval::point(target.y);
            const auto dz = LC_Interval::point(curve.z) - LC_Interval::point(target.z);
            const auto distance = sqr(dx) + sqr(dy) + sqr(dz);
            if (distance.isValid() && distance.hi() <= toleranceSquared.lo()) return true;
            if (distance.isValid() && distance.lo() > toleranceSquared.hi()) return false;
            const Exact x = Exact(curve.x) - Exact(target.x);
            const Exact y = Exact(curve.y) - Exact(target.y);
            const Exact z = Exact(curve.z) - Exact(target.z);
            return x*x + y*y + z*z <= exactToleranceSquared;
        };
        LC_SplinePointsSegment first, last;
        if (!tryGetSegment(0, first) || !tryGetSegment(count - 1, last)) return false;
        const RS_Vector& lastPoint = last.kind == LC_SplinePointsSegment::Kind::Point
                                       ? last.start : last.end;
        if (!exactPointMatches(first.start, m_data.splinePoints.front()) ||
            !exactPointMatches(lastPoint, m_data.splinePoints.back())) return false;
        // Endpoint and tangent validation is linear and bounded above. Report
        // invalid source data before enforcing the point-by-segment budget.
        if (budget && !fitTangentChecksWithinBudget(m_data.splinePoints.size(), count, *budget)) {
            if (limitExceeded) *limitExceeded = true;
            return false;
        }
        if (m_data.splinePoints.size() == 2) return true;

        // Candidate parameters are represented binary doubles; rational
        // arithmetic proves the corresponding polynomial point lies within
        // the effective tolerance, including its z coordinate.
        const auto exactAt = [&](const LC_SplinePointsSegment& segment, double t,
                                 const RS_Vector& target) {
            if (!std::isfinite(t) || t < 0.0 || t > 1.0) return false;
            const Exact u{t}, v = Exact(1) - u;
            const auto coordinate = [&](double a, double c, double b, double p) -> Exact {
                if (segment.kind == LC_SplinePointsSegment::Kind::Point) return Exact(a) - Exact(p);
                if (segment.kind == LC_SplinePointsSegment::Kind::Line)
                    return v * Exact(a) + u * Exact(b) - Exact(p);
                return v*v*Exact(a) + Exact(2)*v*u*Exact(c) + u*u*Exact(b) - Exact(p);
            };
            const Exact x = coordinate(segment.start.x, segment.control.x, segment.end.x, target.x);
            const Exact y = coordinate(segment.start.y, segment.control.y, segment.end.y, target.y);
            const Exact z = coordinate(segment.start.z, segment.control.z, segment.end.z, target.z);
            return x*x + y*y + z*z <= exactToleranceSquared;
        };
        const auto intervalDistance = [](const LC_SplinePointsSegment& segment,
                                         const RS_Vector& target, double a, double b) {
            const LC_Interval ua = LC_Interval::point(a), ub = LC_Interval::point(b);
            const LC_Interval one = LC_Interval::point(1.0);
            const auto axis = [&](double p0, double p1, double p2, double p) {
                const auto x0 = LC_Interval::point(p0) - LC_Interval::point(p);
                const auto x1 = LC_Interval::point(p1) - LC_Interval::point(p);
                const auto x2 = LC_Interval::point(p2) - LC_Interval::point(p);
                if (segment.kind == LC_SplinePointsSegment::Kind::Point) return x0;
                if (segment.kind == LC_SplinePointsSegment::Kind::Line)
                    return LC_Interval::hull(x0 + ua*(x2-x0), x0 + ub*(x2-x0));
                const auto blossom = [&](const LC_Interval& u, const LC_Interval& v) {
                    return x0 + ((one-u)*v + u*(one-v))*(x1-x0) + u*v*(x2-x0);
                };
                return LC_Interval::hull(LC_Interval::hull(blossom(ua,ua), blossom(ua,ub)),
                                         blossom(ub,ub));
            };
            const auto x = axis(segment.start.x, segment.control.x, segment.end.x, target.x);
            const auto y = axis(segment.start.y, segment.control.y, segment.end.y, target.y);
            const auto z = axis(segment.start.z, segment.control.z, segment.end.z, target.z);
            return sqr(x) + sqr(y) + sqr(z);
        };
        // A Bezier segment lies in its control hull. Its axis-aligned box
        // gives a conservative lower distance bound, including degenerate
        // spans and tiny z offsets that ordinary squared doubles can lose.
        // Use exact arithmetic only if rounded interval comparisons cannot
        // decide whether this lower bound exceeds tolerance.
        const auto hullExcludes = [&](const LC_SplinePointsSegment& segment,
                                      const RS_Vector& target) {
            const auto range = [&](double a, double c, double b) {
                if (segment.kind == LC_SplinePointsSegment::Kind::Point)
                    return std::pair<double,double>{a, a};
                if (segment.kind == LC_SplinePointsSegment::Kind::Line)
                    return std::pair<double,double>{std::min(a,b), std::max(a,b)};
                return std::pair<double,double>{std::min({a,c,b}), std::max({a,c,b})};
            };
            const auto rx = range(segment.start.x, segment.control.x, segment.end.x);
            const auto ry = range(segment.start.y, segment.control.y, segment.end.y);
            const auto rz = range(segment.start.z, segment.control.z, segment.end.z);
            const auto gap = [](double value, const std::pair<double,double>& r) {
                if (value < r.first) return LC_Interval::point(r.first) - LC_Interval::point(value);
                if (value > r.second) return LC_Interval::point(value) - LC_Interval::point(r.second);
                return LC_Interval::point(0.0);
            };
            const auto squared = sqr(gap(target.x, rx)) + sqr(gap(target.y, ry)) + sqr(gap(target.z, rz));
            if (squared.isValid() && squared.lo() > toleranceSquared.hi()) return true;
            if (squared.isValid() && squared.hi() <= toleranceSquared.lo()) return false;
            const auto exactGap = [](double value, const std::pair<double,double>& r) -> Exact {
                if (value < r.first) return Exact(r.first) - Exact(value);
                if (value > r.second) return Exact(value) - Exact(r.second);
                return Exact(0);
            };
            const Exact x = exactGap(target.x, rx), y = exactGap(target.y, ry), z = exactGap(target.z, rz);
            return x*x + y*y + z*z > exactToleranceSquared;
        };
        std::size_t work = 0;
        const auto consume = [&](std::size_t amount) {
            if (amount > maxWork - work) {
                if (limitExceeded) *limitExceeded = true;
                return false;
            }
            work += amount;
            return true;
        };
        struct Box { double a; double b; };
        std::vector<Box> pending;
        pending.reserve(64);
        for (std::size_t index = 1; index + 1 < m_data.splinePoints.size(); ++index) {
            const auto& point = m_data.splinePoints[index];
            // Count the heuristic's full segment scan in the same budget.
            if (!consume(count)) return false;
            double approximateDistance = 0.0, parameter = 0.0;
            const int nearest = getNearestQuad(point, &approximateDistance, &parameter);
            if (nearest > 0 && static_cast<std::size_t>(nearest) <= count &&
                std::isfinite(parameter) && parameter >= 0.0 && parameter <= 1.0) {
                LC_SplinePointsSegment segment;
                if (!tryGetSegment(static_cast<std::size_t>(nearest - 1), segment) || !consume(1)) return false;
                if (exactAt(segment, parameter, point)) continue;
            }

            bool matched = false;
            for (std::size_t segmentIndex = 0; segmentIndex < count && !matched; ++segmentIndex) {
                LC_SplinePointsSegment segment;
                if (!tryGetSegment(segmentIndex, segment)) return false;
                if (!consume(1)) return false;
                if (hullExcludes(segment, point)) continue;
                const auto same = [](const RS_Vector& a, const RS_Vector& b) {
                    return a.x == b.x && a.y == b.y && a.z == b.z;
                };
                const bool constant = segment.kind == LC_SplinePointsSegment::Kind::Point ||
                    (same(segment.start, segment.end) &&
                     (segment.kind == LC_SplinePointsSegment::Kind::Line ||
                      same(segment.start, segment.control)));
                if (constant) {
                    if (!consume(1)) return false;
                    matched = exactPointMatches(segment.start, point);
                    continue;
                }
                // A point exactly at tolerance from a segment endpoint may
                // not admit any positive-width interior interval. Check the
                // endpoints explicitly rather than losing that valid witness.
                if (!consume(1)) return false;
                if (exactPointMatches(segment.start, point)) {
                    matched = true;
                    break;
                }
                if (!consume(1)) return false;
                if (exactPointMatches(segment.end, point)) {
                    matched = true;
                    break;
                }
                pending.clear();
                pending.push_back({0.0, 1.0});
                while (!pending.empty() && !matched) {
                    const auto [a, b] = pending.back();
                    pending.pop_back();
                    if (!consume(1)) return false;
                    const auto distance = intervalDistance(segment, point, a, b);
                    if (distance.isValid() && distance.lo() > toleranceSquared.hi()) continue;
                    if (distance.isValid() && distance.hi() <= toleranceSquared.lo()) {
                        matched = true;
                        break;
                    }
                    const double middle = a + (b - a) * 0.5;
                    if (!(middle > a && middle < b)) continue;
                    if (!consume(1)) return false;
                    if (exactAt(segment, middle, point)) {
                        matched = true;
                        break;
                    }
                    pending.push_back({middle, b});
                    pending.push_back({a, middle});
                }
            }
            if (!matched) return false;
        }
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}
