/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2014 Dongxu Li (dongxuli2011@gmail.com)
** Copyright (C) 2014 Pevel Krejcir (pavel@pamsoft.cz)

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
**********************************************************************/

#include "lc_splinepoints.h"
#include "lc_splinepointsdetail.h"

#include <algorithm>
#include <array>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <typeinfo>

#include <boost/multiprecision/cpp_int.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>

#include <QPainterPath>

#include "lc_curveoffset.h"
#include "lc_interval.h"
#include "lc_momentquadrature.h"
#include "lc_quadratic.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_information.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "lc_splinemidpoint.h"

using namespace LC_SplinePointsDetail;

namespace {
    using LC_SplineMidpoint::midpoint;

    bool finiteValidGeometry(const LC_SplinePointsData& data) {
        return std::all_of(data.splinePoints.begin(), data.splinePoints.end(), finiteValidPoint) &&
               std::all_of(data.controlPoints.begin(), data.controlPoints.end(), finiteValidPoint) &&
               finiteValidPoint(data.fitStartTangent) && finiteValidPoint(data.fitEndTangent);
    }

    bool sameDoubleBits(double a, double b) {
        return std::memcmp(&a, &b, sizeof(double)) == 0;
    }

    bool samePointBits(const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameDoubleBits(a.x, b.x) &&
               sameDoubleBits(a.y, b.y) && sameDoubleBits(a.z, b.z);
    }

    bool sameFiniteBinary64Value(double a, double b) {
        if constexpr (sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559) {
            std::uint64_t aBits = 0;
            std::uint64_t bBits = 0;
            std::memcpy(&aBits, &a, sizeof(aBits));
            std::memcpy(&bBits, &b, sizeof(bBits));
            const std::uint64_t magnitudeMask = UINT64_C(0x7fffffffffffffff);
            if ((aBits & magnitudeMask) == 0 && (bBits & magnitudeMask) == 0) return true;
            return aBits == bBits;
        }
        return false;
    }

    bool finiteValidPointForMirrorGuard(const RS_Vector& point) {
        return point.valid && finiteBinary64(point.x) && finiteBinary64(point.y) &&
               finiteBinary64(point.z);
    }

    bool finiteValidGeometryForMirrorGuard(const LC_SplinePointsData& data) {
        return std::all_of(data.splinePoints.begin(), data.splinePoints.end(), finiteValidPointForMirrorGuard) &&
               std::all_of(data.controlPoints.begin(), data.controlPoints.end(), finiteValidPointForMirrorGuard) &&
               finiteValidPointForMirrorGuard(data.fitStartTangent) &&
               finiteValidPointForMirrorGuard(data.fitEndTangent);
    }

    // Match the update path's duplicate-position rule without floating-point
    // comparisons. Mirror's no-op guard must not reorder signaling-NaN or
    // subnormal exceptions before the existing transform operations.
    bool hasEnoughFitPointsForMirrorGuard(const LC_SplinePointsData& data) {
        const auto sameXYZ = [](const RS_Vector& a, const RS_Vector& b) {
            return sameFiniteBinary64Value(a.x, b.x) && sameFiniteBinary64Value(a.y, b.y) &&
                   sameFiniteBinary64Value(a.z, b.z);
        };
        const RS_Vector* first = nullptr;
        const RS_Vector* secondDistinct = nullptr;
        for (const auto& point : data.splinePoints) {
            if (!first) first = &point;
            else if (!sameXYZ(*first, point)) {
                if (!data.closed) return true;
                if (!secondDistinct) secondDistinct = &point;
                else if (!sameXYZ(*secondDistinct, point)) return true;
            }
        }
        return false;
    }

    // Consecutive deduplication and the closed repeated-endpoint removal in
    // fitControlPoints cannot remove a distinct position. Keep incomplete
    // fits on the existing update path, including alternating closed fits.
    bool hasEnoughFitPoints(const LC_SplinePointsData& data) {
        const auto sameXYZ = [](const RS_Vector& a, const RS_Vector& b) {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        };
        const RS_Vector* first = nullptr;
        const RS_Vector* secondDistinct = nullptr;
        for (const auto& point : data.splinePoints) {
            if (!first) first = &point;
            else if (!sameXYZ(*first, point)) {
                if (!data.closed) return true;
                if (!secondDistinct) secondDistinct = &point;
                else if (!sameXYZ(*secondDistinct, point)) return true;
            }
        }
        return false;
    }

    // A nonzero transform can round away at every stored point. Do not refit
    // in that case. Keep the existing empty-net fallback and invalid paths.
    template <typename PointTransform, typename TangentTransform>
    bool transformRoundsAway(const LC_SplinePointsData& data,
                             PointTransform pointTransform,
                             TangentTransform tangentTransform) {
        if (data.controlPoints.empty() || !finiteValidGeometry(data)) return false;
        if (!data.cut && !data.useControlPoints && !hasEnoughFitPoints(data)) return false;
        const auto pointUnchanged = [&](const RS_Vector& point) {
            RS_Vector transformed = point;
            pointTransform(transformed);
            return samePointBits(point, transformed);
        };
        if (!std::all_of(data.splinePoints.begin(), data.splinePoints.end(), pointUnchanged) ||
            !std::all_of(data.controlPoints.begin(), data.controlPoints.end(), pointUnchanged)) return false;
        const auto tangentUnchanged = [&](const RS_Vector& tangent) {
            RS_Vector transformed = tangent;
            tangentTransform(transformed);
            return samePointBits(tangent, transformed);
        };
        return tangentUnchanged(data.fitStartTangent) && tangentUnchanged(data.fitEndTangent);
    }

    bool transformTangentByMirror(RS_Vector& tangent, const RS_Vector& axisStart,
                                  const RS_Vector& axisEnd) {
        RS_Vector origin{0.0, 0.0, 0.0};
        RS_Vector mirroredOrigin = origin;
        RS_Vector& originResult = mirroredOrigin.mirror(axisStart, axisEnd);
        RS_Vector& tangentResult = tangent.mirror(axisStart, axisEnd);
        tangent -= mirroredOrigin;
        return &originResult == &mirroredOrigin && &tangentResult == &tangent;
    }

    void transformTangentByScale(RS_Vector& tangent, const RS_Vector& factor) {
        tangent.x *= factor.x;
        tangent.y *= factor.y;
        tangent.z *= factor.z;
    }

    void refreshFitTangentDirections(LC_SplinePoints& spline) {
        auto& data = spline.getData();
        if (!data.fitTangentsConstrained) return;
        const bool hasStartTangent = data.fitStartTangent.magnitude() > 0.0;
        const bool hasEndTangent = data.fitEndTangent.magnitude() > 0.0;
        if (!hasStartTangent && !hasEndTangent) return;

        LC_CurveJet startJet;
        LC_CurveJet endJet;
        const double endParameter = static_cast<double>(spline.getSegmentCount());
        if (!(endParameter > 0.0) ||
            !spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet) ||
            !spline.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, endJet)) {
            data.fitTangentsConstrained = false;
            data.fitStartTangent = {0.0, 0.0};
            data.fitEndTangent = {0.0, 0.0};
            return;
        }

        // Refitting after a non-similarity transform can change endpoint directions.
        if (hasStartTangent) data.fitStartTangent = startJet.first;
        if (hasEndTangent) data.fitEndTangent = endJet.first;
    }

    void strokeQuad(std::vector<RS_Vector>* plist, const RS_Vector& vx1, const RS_Vector& vc1, const RS_Vector& vx2, const int iSeg) {
        if (iSeg < 1) {
            plist->push_back(vx1);
            return;
        }

        for (int i = 0; i < iSeg; i++) {
            const double doubleI = i;
            const double dt = doubleI / iSeg;
            RS_Vector x = getQuadPoint(vx1, vc1, vx2, dt);
            plist->push_back(x);
        }
    }

    RS_Vector getSubQuadControlPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt1, const double dt2) {
        return x1 * (1.0 - dt1) * (1.0 - dt2) + c1 * dt1 * (1.0 - dt2) + c1 * dt2 * (1.0 - dt1) + x2 * dt1 * dt2;
    }

    // Represent the endpoint derivatives in units of an exact power of two.
    // Subtract before scaling to retain small differences at a large origin;
    // halve the operands only if a finite-coordinate difference overflows.
    struct ScaledQuadSpeed {
        double a[3]{};
        double d[3]{};
        int exponent = 0;
        bool valid = false;

        ScaledQuadSpeed(const RS_Vector& start, const RS_Vector& control, const RS_Vector& end) {
            if (!finiteValidPoint(start) || !finiteValidPoint(control) || !finiteValidPoint(end)) return;
            const double p[3]{start.x, start.y, start.z};
            const double c[3]{control.x, control.y, control.z};
            const double q[3]{end.x, end.y, end.z};
            double first[3], second[3], maxDiff = 0.;
            bool halve = false;
            for (int i = 0; i < 3; ++i) {
                first[i] = c[i] - p[i];
                second[i] = q[i] - c[i];
                halve = halve || !std::isfinite(first[i]) || !std::isfinite(second[i]);
            }
            if (halve) {
                for (int i = 0; i < 3; ++i) {
                    first[i] = c[i]*.5 - p[i]*.5;
                    second[i] = q[i]*.5 - c[i]*.5;
                }
            }
            for (int i = 0; i < 3; ++i)
                maxDiff = std::max({maxDiff, std::abs(first[i]), std::abs(second[i])});
            if (maxDiff == 0.) { valid = true; return; }
            std::frexp(maxDiff, &exponent);
            for (int i = 0; i < 3; ++i) {
                a[i] = 2.*std::scalbn(first[i], -exponent);
                d[i] = 2.*std::scalbn(second[i], -exponent) - a[i];
            }
            if (halve) ++exponent;
            valid = true;
        }

        double speed(double t) const {
            return std::hypot(std::hypot(std::fma(t, d[0], a[0]), std::fma(t, d[1], a[1])),
                              std::fma(t, d[2], a[2]));
        }

        // Compare two independent Gauss-Legendre rules. Splitting at the
        // minimum-speed point resolves a near-collinear turnaround efficiently.
        double quadrature(double left, double right, int depth) const {
            static constexpr double x8[]{.183434642495649805, .525532409916328986,
                                         .796666477413626740, .960289856497536232};
            static constexpr double w8[]{.362683783378361983, .313706645877887287,
                                         .222381034453374471, .101228536290376259};
            static constexpr double x16[]{.095012509837637440, .281603550779258913,
                                          .458016777657227386, .617876244402643748,
                                          .755404408355003034, .865631202387831744,
                                          .944575023073232576, .989400934991649933};
            static constexpr double w16[]{.189450610455068496, .182603415044923589,
                                          .169156519395002538, .149595988816576733,
                                          .124628971255533872, .095158511682492785,
                                          .062253523938647893, .027152459411754095};
            const double mid = (left + right)*.5, half = (right - left)*.5;
            double coarse = 0., fine = 0.;
            for (int i = 0; i < 4; ++i)
                coarse += w8[i]*(speed(mid-half*x8[i]) + speed(mid+half*x8[i]));
            for (int i = 0; i < 8; ++i)
                fine += w16[i]*(speed(mid-half*x16[i]) + speed(mid+half*x16[i]));
            coarse *= half; fine *= half;
            if (depth == 0 || std::abs(fine-coarse) <= 32.*std::numeric_limits<double>::epsilon()*std::abs(fine))
                return fine;
            return quadrature(left, mid, depth-1) + quadrature(mid, right, depth-1);
        }

        double length(double left, double right) const {
            if (left == right) return 0.;
            if (left > right) return -length(right, left);
            const double d2 = d[0]*d[0] + d[1]*d[1] + d[2]*d[2];
            if (d2 == 0.) return (right-left)*speed(left);
            const double cx = a[1]*d[2] - a[2]*d[1];
            const double cy = a[2]*d[0] - a[0]*d[2];
            const double cz = a[0]*d[1] - a[1]*d[0];
            const double turn = -(a[0]*d[0] + a[1]*d[1] + a[2]*d[2])/d2;
            if (cx == 0. && cy == 0. && cz == 0.) {
                // Exact collinearity: speed is piecewise linear, including a cusp.
                if (turn > left && turn < right)
                    return .5*((turn-left)*speed(left) + (right-turn)*speed(right));
                return (right-left)*(.5*speed(left) + .5*speed(right));
            }
            if (turn > left && turn < right) {
                const double slope = std::sqrt(d2);
                const double minimum = std::hypot(std::hypot(cx, cy), cz)/slope;
                const double span = right-left;
                const double straight = .5*slope*((turn-left)*(turn-left) + (right-turn)*(right-turn));
                if (minimum == 0.) return straight;
                // The area between hypot(u,minimum) and |u| is bounded by
                // 2*h^2/slope*(1 + log(1+slope*span/h)). This avoids
                // unresolvable sub-ULP cusps only when their total effect is
                // below rounding at the interval's scale.
                const double logRatio = std::log(slope*span) - std::log(minimum);
                const double logBound = logRatio > 0. ? logRatio + std::log(2.) : std::log(2.);
                const double deviation = 2.*(minimum*minimum)/slope*(1. + logBound);
                if (deviation <= std::numeric_limits<double>::epsilon()*straight) return straight;
                // A pair of rules can falsely agree when a narrow bend lies
                // at an endpoint. Bound each interval's distance/width ratio
                // by growing outward geometrically from the speed minimum.
                const auto side = [&](double limit, double direction) {
                    double result = 0., inner = turn, step = 8.*minimum/slope;
                    const double distance = std::abs(limit-turn);
                    while (step < distance) {
                        const double outer = turn + direction*step;
                        if (outer == inner || outer == turn) break;
                        result += direction > 0. ? quadrature(inner, outer, 12)
                                                 : quadrature(outer, inner, 12);
                        inner = outer;
                        step *= 8.;
                    }
                    return result + (direction > 0. ? quadrature(inner, limit, 12)
                                                    : quadrature(limit, inner, 12));
                };
                return side(left, -1.) + side(right, 1.);
            }
            // Away from a speed minimum, bound the trapezoid error using
            // max |speed''| = |a cross d|^2 / min(speed)^3. This avoids
            // quadrature for nearly linear intervals without a fixed drawing-
            // unit cutoff; only use it when the error is below roundoff.
            const double v0 = speed(left), v1 = speed(right);
            const double minimum = std::min(v0, v1);
            const double span = right-left;
            const double trapezoid = span*(.5*v0 + .5*v1);
            const double cross2 = cx*cx + cy*cy + cz*cz;
            if (minimum > 0. && cross2*span*span*span <=
                    12.*std::numeric_limits<double>::epsilon()*trapezoid*minimum*minimum*minimum)
                return trapezoid;
            return quadrature(left, right, 12);
        }
    };

    double getQuadLength(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double t1, const double t2) {
        const ScaledQuadSpeed quad(x1, c1, x2);
        if (!quad.valid || !std::isfinite(t1) || !std::isfinite(t2))
            return std::numeric_limits<double>::quiet_NaN();
        return std::scalbn(quad.length(t1, t2), quad.exponent);
    }

    double getQuadPointAtDist(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double t1, const double dDist) {
        const ScaledQuadSpeed quad(x1, c1, x2);
        if (!quad.valid || !std::isfinite(t1) || !std::isfinite(dDist) || t1 < 0. || t1 > 1. || dDist < 0.)
            return RS_MAXDOUBLE;
        if (dDist == 0.) return t1;
        const double target = std::scalbn(dDist, -quad.exponent);
        if (!std::isfinite(target) || t1 == 1.) return RS_MAXDOUBLE;
        if (target == 0.) return t1;
        double lo = t1, hi = 1.;
        const double initialSpeed = quad.speed(t1);
        const double estimate = initialSpeed > 0. ? target/initialSpeed : 1. - t1;
        double t = t1 + std::min(1. - t1, estimate);
        if (t == t1) return t1;
        for (int i = 0; i < 64; ++i) {
            const double current = quad.length(t1, t);
            const double delta = current - target;
            if (std::abs(delta) <= 8.*std::numeric_limits<double>::epsilon()*target) return t;
            if (t == 1. && delta < 0.) {
                return -delta <= 16.*std::numeric_limits<double>::epsilon()*target ? 1. : RS_MAXDOUBLE;
            }
            if (delta < 0.) lo = t; else hi = t;
            const double v = quad.speed(t);
            double next = v > 0. ? t - delta/v : (lo+hi)*.5;
            if (!(next > lo && next < hi)) next = (lo+hi)*.5;
            if (next == t || next == lo || next == hi) return next;
            t = next;
        }
        return t;
    }

    RS_Vector getThreePointsControl(const RS_Vector& x1, const RS_Vector& x2, const RS_Vector& x3) {
        const double dl1 = (x2 - x1).magnitude();
        const double dl2 = (x3 - x2).magnitude();
        const double dt = dl1 / (dl1 + dl2);

        if (dt < RS_TOLERANCE || dt > 1.0 - RS_TOLERANCE) {
            return RS_Vector{false};
        }

        const RS_Vector vRes = (x2 - x1 * (1.0 - dt) * (1.0 - dt) - x3 * dt * dt) / dt / (1 - dt) / 2.0;
        return vRes;
    }

    // Convex interpolation in a local frame when the coordinate difference
    // is representable; opposite signs use weighted endpoints to avoid overflow.
    RS_Vector interpolateLine(const RS_Vector& start, const RS_Vector& end, double t) {
        if (t == 0.0) return start;
        if (t == 1.0) return end;
        const auto component = [t](double a, double b) {
            return (a < 0.0) != (b < 0.0) ? a * (1.0 - t) + b * t : a + (b - a) * t;
        };
        return {component(start.x, end.x), component(start.y, end.y), component(start.z, end.z)};
    }

    double getDistToLine(const RS_Vector& coord, const RS_Vector& x1, const RS_Vector& x2, double* dist) {
        const auto finite = [](const RS_Vector& p) {
            return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
        };
        if (!finite(coord) || !finite(x1) || !finite(x2)) {
            *dist = std::numeric_limits<double>::infinity();
            return 0.0;
        }
        // Integer coordinates in this range have differences no larger than
        // 2^24. Their three products and sum are exact binary64 integers below
        // 2^50, so the projection needs no arbitrary-precision intermediates.
        constexpr double integerLimit = 0x1p23;
        const auto smallInteger = [integerLimit](double value) {
            return std::abs(value) <= integerLimit && std::trunc(value) == value;
        };
        if (std::numeric_limits<double>::radix == 2 && std::numeric_limits<double>::digits >= 53 &&
            smallInteger(coord.x) && smallInteger(coord.y) && smallInteger(coord.z) &&
            smallInteger(x1.x) && smallInteger(x1.y) && smallInteger(x1.z) &&
            smallInteger(x2.x) && smallInteger(x2.y) && smallInteger(x2.z)) {
            const double dx = x2.x - x1.x, dy = x2.y - x1.y, dz = x2.z - x1.z;
            const double denominator = dx*dx + dy*dy + dz*dz;
            double t = 0.0;
            if (denominator != 0.0) {
                const double numerator = (coord.x - x1.x) * dx + (coord.y - x1.y) * dy +
                                         (coord.z - x1.z) * dz;
                if (numerator >= denominator) t = 1.0;
                else if (numerator > 0.0) t = numerator / denominator;
            }
            *dist = (coord - interpolateLine(x1, x2, t)).magnitude();
            return t;
        }
        // Other represented coordinates use exact rationals so subtraction,
        // dot products and clamping cannot overflow or erase a tiny segment.
        using Exact = boost::multiprecision::cpp_rational;
        const Exact dx = Exact{x2.x} - Exact{x1.x};
        const Exact dy = Exact{x2.y} - Exact{x1.y};
        const Exact dz = Exact{x2.z} - Exact{x1.z};
        const Exact denominator = dx*dx + dy*dy + dz*dz;
        double t = 0.0;
        if (denominator != 0) {
            const Exact numerator = (Exact{coord.x} - Exact{x1.x}) * dx +
                                    (Exact{coord.y} - Exact{x1.y}) * dy +
                                    (Exact{coord.z} - Exact{x1.z}) * dz;
            if (numerator >= denominator) t = 1.0;
            else if (numerator > 0) t = (numerator / denominator).convert_to<double>();
        }
        *dist = (coord - interpolateLine(x1, x2, t)).magnitude();
        return t;
    }

    // Compare distances by mantissa and exponent so that candidate distances
    // above DBL_MAX remain ordered. The public distance is still +infinity
    // when the selected value cannot be represented as a double.
    struct CandidateDistance {
        double mantissa = 0.0;
        int exponent = 0;
        RS_Vector first{false}, second{false};

        static CandidateDistance between(const RS_Vector& a, const RS_Vector& b) {
            const double norm = (a - b).magnitude();
            CandidateDistance result;
            result.first = a;
            result.second = b;
            if (std::isfinite(norm)) {
                result.mantissa = std::frexp(norm, &result.exponent);
                return result;
            }
            // For finite endpoints each quarter-scaled component is at most
            // DBL_MAX/2, so even the XYZ norm is finite. Scaling is exact
            // except for insignificant underflow in very small coordinates.
            const double scaled = std::hypot(std::hypot(a.x * 0.25 - b.x * 0.25,
                                                        a.y * 0.25 - b.y * 0.25),
                                             a.z * 0.25 - b.z * 0.25);
            if (!std::isfinite(scaled)) {
                result.mantissa = std::numeric_limits<double>::infinity();
                result.exponent = std::numeric_limits<int>::max();
                return result;
            }
            result.mantissa = std::frexp(scaled, &result.exponent);
            result.exponent += 2;
            return result;
        }

        bool operator<(const CandidateDistance& other) const {
            const auto finite = [](const RS_Vector& p) {
                return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
            };
            const auto same = [](const RS_Vector& a, const RS_Vector& b) {
                return a.x == b.x && a.y == b.y && a.z == b.z;
            };
            const auto fastOrder = [&] {
                if ((mantissa == 0.0) != (other.mantissa == 0.0))
                    return mantissa == 0.0;
                if (exponent != other.exponent) return exponent < other.exponent;
                return mantissa < other.mantissa;
            };
            if (!finite(first) || !finite(second) || !finite(other.first) || !finite(other.second))
                return fastOrder();
            if (same(first, other.first) && same(second, other.second)) return false;
            if (same(first, other.first)) {
                // With the same query q, |q-a|^2 - |q-b|^2 equals
                // (b-a) dot ((q-a)+(q-b)). The factored form can separate
                // very close distances without subtracting huge squared norms.
                // Each operation encloses its exact result; overflow or an
                // overlapping interval falls through to the exact comparison.
                const auto term = [](double q, double a, double b) {
                    if (a == b) return LC_Interval::point(0.0);
                    using I = LC_Interval;
                    return (I::point(b) - I::point(a)) *
                           ((I::point(q) - I::point(a)) + (I::point(q) - I::point(b)));
                };
                const auto enclose = [&](const RS_Vector& q, const RS_Vector& a, const RS_Vector& b) {
                    return term(q.x, a.x, b.x) + term(q.y, a.y, b.y) + term(q.z, a.z, b.z);
                };
                const auto difference = enclose(first, second, other.second);
                if (difference.isNegative()) return true;
                if (difference.isPositive()) return false;

                // Retry extreme scales with one exact common power of two.
                // A reversible scaling preserves every represented coordinate;
                // otherwise retain the exact-rational fallback below.
                const double largest = std::max({std::abs(first.x), std::abs(first.y), std::abs(first.z),
                    std::abs(second.x), std::abs(second.y), std::abs(second.z),
                    std::abs(other.second.x), std::abs(other.second.y), std::abs(other.second.z)});
                if (largest > 0.0 && (largest > std::ldexp(1.0, 500) || largest < std::ldexp(1.0, -500))) {
                    int exponent = 0;
                    std::frexp(largest, &exponent);
                    const auto scaled = [exponent](const RS_Vector& source, RS_Vector& output) {
                        const auto component = [exponent](double value, double& result) {
                            result = std::scalbn(value, -exponent);
                            return std::isfinite(result) && std::scalbn(result, exponent) == value;
                        };
                        return component(source.x, output.x) && component(source.y, output.y) &&
                               component(source.z, output.z);
                    };
                    RS_Vector q, a, b;
                    if (scaled(first, q) && scaled(second, a) && scaled(other.second, b)) {
                        const auto retry = enclose(q, a, b);
                        if (retry.isNegative()) return true;
                        if (retry.isPositive()) return false;
                    }
                }
            }
            // Rounded component subtraction and hypot can reverse the order
            // even when their results differ, so compare the original binary64
            // values whenever the rigorous shared-query filter is inconclusive
            // or the queries differ.
            using Exact = boost::multiprecision::cpp_rational;
            const auto squared = [](const RS_Vector& a, const RS_Vector& b) -> Exact {
                const Exact x = Exact{a.x} - Exact{b.x};
                const Exact y = Exact{a.y} - Exact{b.y};
                const Exact z = Exact{a.z} - Exact{b.z};
                return x*x + y*y + z*z;
            };
            return squared(first, second) < squared(other.first, other.second);
        }

        double value() const {
            if (exponent > std::numeric_limits<double>::max_exponent)
                return std::numeric_limits<double>::infinity();
            return std::ldexp(mantissa, exponent);
        }
    };

    CandidateDistance getDistToQuadAtPoint(const RS_Vector& coord, const RS_Vector& x1, const RS_Vector& c1,
                                           const RS_Vector& x2, const double dt) {
        if (dt < RS_TOLERANCE) return CandidateDistance::between(coord, x1);
        if (dt > 1.0 - RS_TOLERANCE) return CandidateDistance::between(coord, x2);
        return CandidateDistance::between(coord, getQuadAtPoint(x1, c1, x2, dt));
    }

    // Retain the first candidate only when the exact sampled distances tie.
    bool setNewDist(const bool bResSet, const CandidateDistance& dNewDist, const double dNewT,
                    CandidateDistance* pdDist, double* pdt) {
        if (!bResSet || dNewDist < *pdDist) {
            *pdDist = dNewDist;
            *pdt = dNewT;
            return true;
        }
        return false;
    }

    double getDistToQuad(const RS_Vector& coord, const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, CandidateDistance* dist) {
        // Form the stationary-distance polynomial from local differences.
        // Normalize extreme magnitudes before products; a common positive
        // factor leaves its roots unchanged. Halve inputs first only if a
        // subtraction of finite coordinates would itself overflow.
        RS_Vector first = c1 - x1;
        RS_Vector next = x2 - c1;
        RS_Vector offset = x1 - coord;
        const auto finite = [](const RS_Vector& p) {
            return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
        };
        if (!finite(first) || !finite(next) || !finite(offset)) {
            first = c1 * 0.5 - x1 * 0.5;
            next = x2 * 0.5 - c1 * 0.5;
            offset = x1 * 0.5 - coord * 0.5;
        }
        const double scale = std::max({std::abs(first.x), std::abs(first.y), std::abs(first.z),
                                       std::abs(next.x), std::abs(next.y), std::abs(next.z),
                                       std::abs(offset.x), std::abs(offset.y), std::abs(offset.z)});
        if (std::isfinite(scale) && scale > 0.0 && (scale > 1e100 || scale < 1e-100)) {
            // RS_Vector's division has a geometric tolerance threshold; use
            // component division for the small, but nonzero, scaling case.
            const auto divide = [scale](RS_Vector& p) { p.x /= scale; p.y /= scale; p.z /= scale; };
            divide(first); divide(next); divide(offset);
        }
        const RS_Vector curvature = next - first;
        const auto dot = [](const RS_Vector& a, const RS_Vector& b) {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        };
        double a1 = dot(curvature, curvature);
        double a2 = 3.0 * dot(first, curvature);
        double a3 = 2.0 * dot(first, first) + dot(offset, curvature);
        double a4 = dot(offset, first);

        // Small drawing coordinates produce small coefficients even when the
        // quadratic has a distinct interior nearest point. Normalize only the
        // formerly degenerate case; the roots do not depend on common scale.
        if (std::max({std::abs(a1), std::abs(a2), std::abs(a3)}) <= RS_TOLERANCE) {
            const double scale = std::max({std::abs(a1), std::abs(a2), std::abs(a3), std::abs(a4)});
            if (scale > 0.0 && std::isfinite(scale)) {
                a1 /= scale; a2 /= scale; a3 /= scale; a4 /= scale;
            }
        }
        std::vector<double> dCoefs(0, 0.);
        std::vector<double> dSol(0, 0.);

        if (std::abs(a1) > RS_TOLERANCE) // solve as cubic
        {
            dCoefs.push_back(a2 / a1);
            dCoefs.push_back(a3 / a1);
            dCoefs.push_back(a4 / a1);
            dSol = RS_Math::cubicSolver(dCoefs);
        }
        else if (std::abs(a2) > RS_TOLERANCE) // solve as quadratic
        {
            dCoefs.push_back(a3 / a2);
            dCoefs.push_back(a4 / a2);
            dSol = RS_Math::quadraticSolver(dCoefs);
        }
        else if (std::abs(a3) > RS_TOLERANCE) // solve as linear
        {
            dSol.push_back(-a4 / a3);
        }
        // With no resolvable stationary root, compare the endpoints below.
        // Never return an out-of-domain sentinel as a curve parameter.

        bool bResSet = false;
        CandidateDistance dDist, dNewDist;
        double dRes = 0.;
        for (const double dSolValue : dSol) {
            if (!std::isfinite(dSolValue)) continue;
            // The distance helper snaps roots near or beyond the ends to the
            // endpoints. Retain that same parameter, not the unsnapped root,
            // so the reported nearest point agrees with the measured distance.
            const double t = dSolValue < RS_TOLERANCE ? 0.0 :
                             dSolValue > 1.0 - RS_TOLERANCE ? 1.0 : dSolValue;
            dNewDist = getDistToQuadAtPoint(coord, x1, c1, x2, t);
            setNewDist(bResSet, dNewDist, t, &dDist, &dRes);
            bResSet = true;
        }

        dNewDist = CandidateDistance::between(coord, x1);
        setNewDist(bResSet, dNewDist, 0.0, &dDist, &dRes);
        bResSet = true;

        dNewDist = CandidateDistance::between(coord, x2);
        setNewDist(bResSet, dNewDist, 1.0, &dDist, &dRes);

        *dist = dDist;

        return dRes;
    }

    RS_Vector getNearestMiddleLine(const RS_Vector& x1, const RS_Vector& x2, const RS_Vector& coord, double* dist, const int middlePoints) {
        double dt = 1.0 / (1.0 + middlePoints);
        RS_Vector vRes = x1 * (1.0 - dt) + x2 * dt;
        double dMinDist = (vRes - coord).magnitude();
        double dCurDist = 0.;

        for (int i = 1; i < middlePoints; i++) {
            dt = (1.0 + i) / (1.0 + middlePoints);
            RS_Vector vMiddle = x1 * (1.0 - dt) + x2 * dt;
            dCurDist = (vMiddle - coord).magnitude();

            if (dCurDist < dMinDist) {
                dMinDist = dCurDist;
                vRes = vMiddle;
            }
        }

        if (dist != nullptr) {
            *dist = dMinDist;
        }
        return vRes;
    }

    void addQuadTangentPoints(RS_VectorSolutions* pVS, const RS_Vector& point, const RS_Vector& x1, const RS_Vector& c1,
                              const RS_Vector& x2) {
        const RS_Vector vx1 = x2 - c1 * 2.0 + x1;
        const RS_Vector vx2 = c1 - x1;
        const RS_Vector vx3 = x1 - point;

        const double a1 = vx2.x * vx1.y - vx2.y * vx1.x;
        const double a2 = vx3.x * vx1.y - vx3.y * vx1.x;
        const double a3 = vx3.x * vx2.y - vx3.y * vx2.x;

        std::vector<double> dSol(0, 0.);

        if (std::abs(a1) > RS_TOLERANCE) {
            std::vector<double> dCoefs(0, 0.);

            dCoefs.push_back(a2 / a1);
            dCoefs.push_back(a3 / a1);
            dSol = RS_Math::quadraticSolver(dCoefs);
        }
        else if (std::abs(a2) > RS_TOLERANCE) {
            dSol.push_back(-a3 / a2);
        }

        for (double& d : dSol) {
            if (d > -RS_TOLERANCE && d < 1.0 + RS_TOLERANCE) {
                if (d < 0.0) {
                    d = 0.0;
                }
                if (d > 1.0) {
                    d = 1.0;
                }
                pVS->push_back(getQuadPoint(x1, c1, x2, d));
            }
        }
    }

}

LC_SplinePointsData::LC_SplinePointsData(const bool closed, const bool cut) : closed{closed}, cut{cut} {
}

std::ostream& operator <<(std::ostream& os, const LC_SplinePointsData& ld) {
    os << "( closed: " << ld.closed << ")";
    return os;
}

// RS_SplinePoints

/**
 * Constructor.
 */
LC_SplinePoints::LC_SplinePoints(RS_EntityContainer* parent, LC_SplinePointsData d) : LC_CachedLengthEntity(parent), m_data(std::move(d)) {
    if (!m_data.useControlPoints) {
        updateControlPointsUI();
    }

    LC_SplinePoints::calculateBorders();
}

RS_Entity* LC_SplinePoints::clone() const {
    auto* l = new LC_SplinePoints(*this);
    return l;
}

void LC_SplinePoints::update() {
    updateControlPointsUI();
    calculateBorders();
}

void LC_SplinePoints::updateQuadExtentUI(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2) {
    RS_Vector locMinV = RS_Vector::minimum(x1, x2);
    RS_Vector locMaxV = RS_Vector::maximum(x1, x2);

    // The control hull is a conservative fallback when the usual derivative
    // or quadratic evaluation overflows, even though all controls are finite.
    const auto extent = [](double start, double control, double end, double& minimum, double& maximum) {
        const double derivative = end - control * 2.0 + start;
        const double numerator = start - control;
        const auto useControlHull = [&] {
            minimum = std::min(minimum, control);
            maximum = std::max(maximum, control);
        };
        if (!std::isfinite(derivative) || !std::isfinite(numerator)) {
            useControlHull();
            return;
        }
        if (std::abs(derivative) > RS_TOLERANCE) {
            const double t = numerator / derivative;
            if (t > RS_TOLERANCE && t < 1.0 - RS_TOLERANCE) {
                const double value = start * (1.0 - t) * (1.0 - t) +
                                     2.0 * control * t * (1.0 - t) + end * t * t;
                if (!std::isfinite(value)) useControlHull();
                else {
                    minimum = std::min(minimum, value);
                    maximum = std::max(maximum, value);
                }
            }
        }
    };
    extent(x1.x, c1.x, x2.x, locMinV.x, locMaxV.x);
    extent(x1.y, c1.y, x2.y, locMinV.y, locMaxV.y);

    m_minV = RS_Vector::minimum(locMinV, m_minV);
    m_maxV = RS_Vector::maximum(locMaxV, m_maxV);
}

void LC_SplinePoints::calculateBorders() {
    // the length does not depend on the borders; computed last, it was skipped by the early returns below
    updateLength();
    m_minV = RS_Vector(false);
    m_maxV = RS_Vector(false);

    const size_t n = m_data.controlPoints.size();
    if (n < 1) {
        return;
    }

    RS_Vector vStart(false);
    RS_Vector vControl(false);
    RS_Vector vEnd(false);

    if (m_data.closed) {
        if (n < 3) {
            return;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));
        updateQuadExtentUI(vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; ++i) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));
            updateQuadExtentUI(vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        updateQuadExtentUI(vStart, vControl, vEnd);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        m_minV = vStart;
        m_maxV = vStart;

        if (n < 2) {
            return;
        }

        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            m_minV = RS_Vector::minimum(vEnd, m_minV);
            m_maxV = RS_Vector::maximum(vEnd, m_maxV);
            return;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);

        if (n < 4) {
            updateQuadExtentUI(vStart, vControl, vEnd);
            return;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));
        updateQuadExtentUI(vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; ++i) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));
            updateQuadExtentUI(vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);
        updateQuadExtentUI(vStart, vControl, vEnd);
    }
}

RS_VectorSolutions LC_SplinePoints::getRefPoints() const {
    if (m_data.cut) {
        return {{m_data.controlPoints.begin(), m_data.controlPoints.end()}};
    }
    return {{m_data.splinePoints.begin(), m_data.splinePoints.end()}};
}

/** @return Start point of the entity */
RS_Vector LC_SplinePoints::getStartpoint() const {
    if (m_data.closed) {
        return RS_Vector(false);
    }

    // In control mode the displayed curve uses the control net even if an
    // inactive fit-point list is also present.
    if (m_data.useControlPoints && !m_data.controlPoints.empty()) {
        return m_data.controlPoints.front();
    }
    const std::vector<RS_Vector>& pts = getPoints();
    if (!pts.empty()) {
        return pts.front();
    }
    // An open spline built from a control net (useControlPoints, no fit points)
    // passes through its first and last control points, so those are its ends.
    return m_data.controlPoints.empty() ? RS_Vector(false)
                                        : m_data.controlPoints.front();
}

/** @return End point of the entity */
RS_Vector LC_SplinePoints::getEndpoint() const {
    if (m_data.closed) {
        return RS_Vector(false);
    }

    if (m_data.useControlPoints && !m_data.controlPoints.empty()) {
        return m_data.controlPoints.back();
    }
    const std::vector<RS_Vector>& pts = getPoints();
    if (!pts.empty()) {
        return pts.back();
    }
    return m_data.controlPoints.empty() ? RS_Vector(false)
                                        : m_data.controlPoints.back();
}

RS_Vector LC_SplinePoints::doGetNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** entity) const {
    double minDist = RS_MAXDOUBLE;
    RS_Vector ret(false);
    if (!m_data.closed) // no endpoint for closed spline
    {
        const RS_Vector vp1(getStartpoint());
        const RS_Vector vp2(getEndpoint());
        const double d1 = (coord - vp1).squared();
        const double d2 = (coord - vp2).squared();
        if (d1 < d2) {
            ret = vp1;
            minDist = std::sqrt(d1);
        }
        else {
            ret = vp2;
            minDist = std::sqrt(d2);
        }
    }
    if (dist != nullptr) {
        *dist = minDist;
    }
    if (entity != nullptr) {
        *entity = const_cast<LC_SplinePoints*>(this);
    }
    return ret;
}

// returns true if pvControl is set
int LC_SplinePoints::getQuadPoints(const int iSeg, RS_Vector* pvStart, RS_Vector* pvControl, RS_Vector* pvEnd) const {
    const size_t n = m_data.controlPoints.size();

    size_t i1 = iSeg - 1;
    size_t i2 = iSeg;
    size_t i3 = iSeg + 1;

    if (m_data.closed) {
        if (n < 3) {
            return 0;
        }

        i1 = (i1 + n - 1) % n;
        i2--;
        i3 = (i3 + n - 1) % n;

        *pvStart = midpoint(m_data.controlPoints.at(i1), m_data.controlPoints.at(i2));
        *pvControl = m_data.controlPoints.at(i2);
        *pvEnd = midpoint(m_data.controlPoints.at(i2), m_data.controlPoints.at(i3));
    }
    else {
        if (iSeg < 1) {
            return 0;
        }
        if (n < 1) {
            return 0;
        }

        *pvStart = m_data.controlPoints.at(0);

        if (n < 2) {
            return 1;
        }

        *pvEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            return 2;
        }

        *pvControl = *pvEnd;
        *pvEnd = m_data.controlPoints.at(2);

        if (n < 4) {
            return 3;
        }

        if (i1 < 1) {
            *pvStart = m_data.controlPoints.at(0);
        }
        else {
            *pvStart = midpoint(m_data.controlPoints.at(i1), m_data.controlPoints.at(i2));
        }
        *pvControl = m_data.controlPoints.at(i2);
        if (i3 > n - 2) {
            *pvEnd = m_data.controlPoints.at(n - 1);
        }
        else {
            *pvEnd = midpoint(m_data.controlPoints.at(i2), m_data.controlPoints.at(i3));
        }
    }

    return 3;
}

size_t LC_SplinePoints::getSegmentCount() const {
    const size_t n = m_data.controlPoints.size();
    if (m_data.closed) {
        return n >= 3 ? n : 0;
    }
    if (n == 0) {
        return 0;
    }
    return n <= 3 ? 1 : n - 2;
}

bool LC_SplinePoints::tryGetSegment(const size_t index, LC_SplinePointsSegment& segment) const {
    segment = LC_SplinePointsSegment{};
    if (index >= getSegmentCount()) {
        return false;
    }
    const std::vector<RS_Vector>& cp = m_data.controlPoints;
    const size_t n = cp.size();
    auto finite = [](const RS_Vector& v) {
        return v.valid && std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };

    LC_SplinePointsSegment result;
    if (m_data.closed) {
        const RS_Vector& previous = cp[(index + n - 1) % n];
        const RS_Vector& current = cp[index];
        const RS_Vector& next = cp[(index + 1) % n];
        if (!finite(previous) || !finite(current) || !finite(next)) {
            return false;
        }
        result.kind = LC_SplinePointsSegment::Kind::Quadratic;
        result.start = midpoint(previous, current);
        result.control = current;
        result.end = midpoint(current, next);
    }
    else if (n == 1) {
        if (!finite(cp[0])) {
            return false;
        }
        result.kind = LC_SplinePointsSegment::Kind::Point;
        result.start = cp[0];
    }
    else if (n == 2) {
        if (!finite(cp[0]) || !finite(cp[1])) {
            return false;
        }
        result.kind = LC_SplinePointsSegment::Kind::Line;
        result.start = cp[0];
        result.end = cp[1];
    }
    else {
        // The ends of an open spline pass through its first and last control
        // points; interior joins lie halfway between neighbouring control points.
        const RS_Vector& a = cp[index];
        const RS_Vector& b = cp[index + 1];
        const RS_Vector& c = cp[index + 2];
        if (!finite(a) || !finite(b) || !finite(c)) {
            return false;
        }
        result.kind = LC_SplinePointsSegment::Kind::Quadratic;
        result.start = (index == 0) ? a : midpoint(a, b);
        result.control = b;
        result.end = (index + 3 == n) ? c : midpoint(b, c);
    }
    // Do not expose malformed generated segments to evaluators or exact-arithmetic consumers.
    if (!finite(result.start) ||
        (result.kind != LC_SplinePointsSegment::Kind::Point && !finite(result.end)) ||
        (result.kind == LC_SplinePointsSegment::Kind::Quadratic && !finite(result.control))) return false;
    segment = result;
    return true;
}

bool LC_SplinePoints::tryBoundJet(const double a, const double b, LC_CurveJetBounds& bounds,
                                  const bool products) const {
    bounds = LC_CurveJetBounds{};
    const auto count = static_cast<double>(getSegmentCount());
    if (!std::isfinite(a) || !std::isfinite(b) || !(a < b) || a < 0.0 || b > count) {
        return false;
    }
    const double index = std::floor(a);
    if (b > index + 1.0) {
        return false; // the box crosses a join
    }
    LC_SplinePointsSegment segment;
    if (!tryGetSegment(static_cast<size_t>(index), segment)) {
        return false;
    }
    // the segment's own Bezier parameter; exact, since a and b lie in [index, index + 1]
    const LC_Interval ua = LC_Interval::point(a - index);
    const LC_Interval ub = LC_Interval::point(b - index);
    const LC_Interval one = LC_Interval::point(1.0);
    const LC_Interval two = LC_Interval::point(2.0);
    auto px = [](const RS_Vector& v) { return LC_Interval::point(v.x); };
    auto py = [](const RS_Vector& v) { return LC_Interval::point(v.y); };

    LC_CurveJetBounds result;
    switch (segment.kind) {
        case LC_SplinePointsSegment::Kind::Point:
            result = {px(segment.start), py(segment.start), LC_Interval::point(0.0), LC_Interval::point(0.0),
                      LC_Interval::point(0.0), LC_Interval::point(0.0), {}, {}};
            if (products) {
                result.speedSquaredProduct = LC_Interval::point(0.0);
                result.crossProduct = LC_Interval::point(0.0);
            }
            break;
        case LC_SplinePointsSegment::Kind::Line: {
            auto at = [&](const LC_Interval& u, const LC_Interval& p0, const LC_Interval& p1) {
                return p0 + u * (p1 - p0);
            };
            const LC_Interval x0 = px(segment.start);
            const LC_Interval x1 = px(segment.end);
            const LC_Interval y0 = py(segment.start);
            const LC_Interval y1 = py(segment.end);
            result = {LC_Interval::hull(at(ua, x0, x1), at(ub, x0, x1)),
                      LC_Interval::hull(at(ua, y0, y1), at(ub, y0, y1)), x1 - x0, y1 - y0,
                      LC_Interval::point(0.0), LC_Interval::point(0.0), {}, {}};
            if (products) {
                result.speedSquaredProduct = sqr(x1 - x0) + sqr(y1 - y0);
                result.crossProduct = LC_Interval::point(0.0);
            }
            break;
        }
        case LC_SplinePointsSegment::Kind::Quadratic: {
            // blossom f(u1, u2) of the quadratic; f(a,a), f(a,b), f(b,b) are the
            // Bezier control points of the segment restricted to [a, b]
            auto blossom = [&](const LC_Interval& u1, const LC_Interval& u2, const LC_Interval& p0,
                               const LC_Interval& p1, const LC_Interval& p2) {
                const LC_Interval c1 = (one - u1) * u2 + u1 * (one - u2);
                const LC_Interval c2 = u1 * u2;
                return p0 + c1 * (p1 - p0) + c2 * (p2 - p0);
            };
            LC_Interval qx[3];
            LC_Interval qy[3];
            const LC_Interval x0 = px(segment.start), x1 = px(segment.control), x2 = px(segment.end);
            const LC_Interval y0 = py(segment.start), y1 = py(segment.control), y2 = py(segment.end);
            qx[0] = blossom(ua, ua, x0, x1, x2);
            qx[1] = blossom(ua, ub, x0, x1, x2);
            qx[2] = blossom(ub, ub, x0, x1, x2);
            qy[0] = blossom(ua, ua, y0, y1, y2);
            qy[1] = blossom(ua, ub, y0, y1, y2);
            qy[2] = blossom(ub, ub, y0, y1, y2);
            result.x = LC_Interval::hull(LC_Interval::hull(qx[0], qx[1]), qx[2]);
            result.y = LC_Interval::hull(LC_Interval::hull(qy[0], qy[1]), qy[2]);
            // the derivative is linear: its values at the ends, from differences of
            // the control points rather than of nearly equal Bezier points
            auto slope = [&](const LC_Interval& u, const LC_Interval& p0, const LC_Interval& p1,
                             const LC_Interval& p2) { return two * ((one - u) * (p1 - p0) + u * (p2 - p1)); };
            const LC_Interval dx[2] = {slope(ua, x0, x1, x2), slope(ub, x0, x1, x2)};
            const LC_Interval dy[2] = {slope(ua, y0, y1, y2), slope(ub, y0, y1, y2)};
            result.dx = LC_Interval::hull(dx[0], dx[1]);
            result.dy = LC_Interval::hull(dy[0], dy[1]);
            result.ddx = two * ((x2 - x1) - (x1 - x0));
            result.ddy = two * ((y2 - y1) - (y1 - y0));
            if (products) {
                // |C'|^2 and C' x C'' from the Bezier coefficients of the products,
                // which cancel only by rounding where C' and C'' are parallel
                const LC_Interval s0 = sqr(dx[0]) + sqr(dy[0]);
                const LC_Interval s1 = dx[0] * dx[1] + dy[0] * dy[1];
                const LC_Interval s2 = sqr(dx[1]) + sqr(dy[1]);
                result.speedSquaredProduct = LC_Interval::hull(LC_Interval::hull(s0, s1), s2);
                result.crossProduct = LC_Interval::hull(dx[0] * result.ddy - dy[0] * result.ddx,
                                                        dx[1] * result.ddy - dy[1] * result.ddx);
            }
            break;
        }
    }
    if (!result.isValid()) {
        return false;
    }
    bounds = result; // the products are formed above only when asked for
    return true;
}

bool LC_SplinePoints::tryEvaluateJet(double t, const LC_CurveEvaluationSide side, LC_CurveJet& jet) const {
    jet = LC_CurveJet{};
    const size_t count = getSegmentCount();
    if (count == 0 || !std::isfinite(t)) {
        return false;
    }
    const auto end = static_cast<double>(count);
    // A parameter computed from the domain ends can miss them by a few ulps.
    const double slack = 4.0 * std::numeric_limits<double>::epsilon() * end;
    if (t < 0.0) {
        if (t < -slack) {
            return false;
        }
        t = 0.0;
    }
    else if (t > end) {
        if (t > end + slack) {
            return false;
        }
        t = end;
    }

    LC_CurveEvaluationSide limit = side;
    if (limit == LC_CurveEvaluationSide::Interior) {
        limit = (t < end) ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
    }
    double index = 0.0;
    if (limit == LC_CurveEvaluationSide::Right) {
        if (t >= end) {
            return false;
        }
        index = std::floor(t);
    }
    else {
        if (t <= 0.0) {
            return false;
        }
        index = std::ceil(t) - 1.0;
    }
    const double u = t - index;

    LC_SplinePointsSegment segment;
    if (!tryGetSegment(static_cast<size_t>(index), segment)) {
        return false;
    }
    RS_Vector point;
    RS_Vector first;
    RS_Vector second;
    switch (segment.kind) {
        case LC_SplinePointsSegment::Kind::Point:
            point = segment.start;
            first = RS_Vector{0.0, 0.0, 0.0};
            second = RS_Vector{0.0, 0.0, 0.0};
            break;
        case LC_SplinePointsSegment::Kind::Line:
            point = segment.start * (1.0 - u) + segment.end * u;
            first = segment.end - segment.start;
            second = RS_Vector{0.0, 0.0, 0.0};
            break;
        case LC_SplinePointsSegment::Kind::Quadratic: {
            const double v = 1.0 - u;
            point = segment.start + (segment.control - segment.start) * (2.0 * u * v) +
                    (segment.end - segment.start) * (u * u);
            first = ((segment.control - segment.start) * v + (segment.end - segment.control) * u) * 2.0;
            second = ((segment.end - segment.control) - (segment.control - segment.start)) * 2.0;
            break;
        }
    }
    auto finite = [](const RS_Vector& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite(point) || !finite(first) || !finite(second)) {
        return false;
    }
    jet.point = point;
    jet.first = first;
    jet.second = second;
    return true;
}

// returns the index to the nearest segment, dt holds the t parameter
// we will make an extrodrinary exception here and make the index 1-based
// return values:
//   -1: no segment found
//   0: segment is one point only
//   >0: index to then non-degenerated segment, depends on closed flag
int LC_SplinePoints::getNearestQuad(const RS_Vector& coord, double* dist, double* dt) const {
    size_t n = m_data.controlPoints.size();

    RS_Vector vStart(false), vControl(false), vEnd(false), vRes(false);

    CandidateDistance dDist, dNewDist;
    double dRes, dNewRes;
    int iRes = -1;

    if (m_data.closed) {
        if (n < 3) {
            return -1;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        dRes = getDistToQuad(coord, vStart, vControl, vEnd, &dDist);
        iRes = 1;

        for (size_t i = 1; i < n - 1; ++i) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            dNewRes = getDistToQuad(coord, vStart, vControl, vEnd, &dNewDist);
            if (setNewDist(true, dNewDist, dNewRes, &dDist, &dRes)) {
                iRes = i + 1;
            }
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        dNewRes = getDistToQuad(coord, vStart, vControl, vEnd, &dNewDist);
        if (setNewDist(true, dNewDist, dNewRes, &dDist, &dRes)) {
            iRes = n;
        }
    }
    else {
        if (n < 1) {
            return -1;
        }

        vStart = m_data.controlPoints.at(0);

        if (n < 2) {
            if (dist != nullptr) {
                *dist = (coord - vStart).magnitude();
            }
            return 0;
        }

        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            // getDistToLine() reports a distance, not its square
            double lineDistance = 0.0;
            *dt = getDistToLine(coord, vStart, vEnd, &lineDistance);
            if (dist != nullptr) {
                *dist = lineDistance;
            }
            return 1;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);

        if (n < 4) {
            *dt = getDistToQuad(coord, vStart, vControl, vEnd, &dDist);
            if (dist != nullptr) {
                *dist = dDist.value();
            }
            return 1;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        dRes = getDistToQuad(coord, vStart, vControl, vEnd, &dDist);
        iRes = 1;

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            dNewRes = getDistToQuad(coord, vStart, vControl, vEnd, &dNewDist);
            if (setNewDist(true, dNewDist, dNewRes, &dDist, &dRes)) {
                iRes = i;
            }
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        dNewRes = getDistToQuad(coord, vStart, vControl, vEnd, &dNewDist);
        if (setNewDist(true, dNewDist, dNewRes, &dDist, &dRes)) {
            iRes = n - 2;
        }
    }

    *dt = dRes;
    if (dist != nullptr) {
        *dist = dDist.value();
    }
    return iRes;
}

RS_Vector LC_SplinePoints::doGetNearestPointOnEntity(const RS_Vector& coord, [[maybe_unused]] bool onEntity, double* dist,
                                                     RS_Entity** entity) const {
    RS_Vector vStart(false), vControl(false), vEnd(false), vRes(false);

    double dt = 0.0;
    const int iQuad = getNearestQuad(coord, dist, &dt);

    if (iQuad < 0) {
        return vRes;
    }

    const int n = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);

    if (n < 1) {
        return vRes;
    }

    if (n < 2) {
        vRes = vStart;
    }
    else if (n < 3) {
        vRes = interpolateLine(vStart, vEnd, dt);
    }
    else {
        vRes = getQuadAtPoint(vStart, vControl, vEnd, dt);
    }

    if (entity != nullptr) {
        *entity = const_cast<LC_SplinePoints*>(this);
    }
    return vRes;
}

double LC_SplinePoints::doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, [[maybe_unused]] RS2::ResolveLevel level,
                                             [[maybe_unused]] double solidDist) const {
    double dDist = RS_MAXDOUBLE;
    getNearestPointOnEntity(coord, true, &dDist, entity);
    return dDist;
}

//RS_Vector LC_SplinePoints::getNearestCenter(const RS_Vector& /*coord*/,
//	double* dist) const
//{
//	if(dist != nullptr)
//	{
//		*dist = RS_MAXDOUBLE;
//	}

//	return RS_Vector(false);
//}

RS_Vector LC_SplinePoints::getSplinePointAtDist(double dDist, const int iStartSeg, const double dStartT, int* piSeg, double* pdt) const {
    RS_Vector vRes(false);
    if (m_data.closed || !std::isfinite(dDist) || dDist < 0.) {
        return vRes;
    }

    RS_Vector vStart(false), vControl(false), vEnd(false);

    const size_t n = m_data.controlPoints.size();
    if (n < 4 || iStartSeg < 1 || static_cast<size_t>(iStartSeg) >= n-1 ||
        !std::isfinite(dStartT) || dStartT < 0. || dStartT > 1.) return vRes;
    size_t i = iStartSeg;

    getQuadPoints(i, &vStart, &vControl, &vEnd);
    double dQuadDist = getQuadLength(vStart, vControl, vEnd, dStartT, 1.0);
    i++;

    while (dDist > dQuadDist && i < n - 2) {
        dDist -= dQuadDist;
        vStart = vEnd;
        vControl = m_data.controlPoints.at(i);
        vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));
        dQuadDist = getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
        i++;
    }

    if (dDist > dQuadDist && i < n-1) {
        dDist -= dQuadDist;
        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);
        dQuadDist = getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
        i++;
    }

    if (dDist <= dQuadDist) {
        double t0{0.0};
        if (static_cast<size_t>(iStartSeg + 1) == i) {
            t0 = dStartT;
        }
        const double dt = getQuadPointAtDist(vStart, vControl, vEnd, t0, dDist);
        if (!std::isfinite(dt) || dt < t0 || dt > 1.) return RS_Vector(false);
        vRes = getQuadPoint(vStart, vControl, vEnd, dt);
        if (!finiteValidPoint(vRes)) return RS_Vector(false);
        *piSeg = i - 1;
        *pdt = dt;
    }

    return vRes;
}

RS_Vector LC_SplinePoints::doGetNearestMiddle(const RS_Vector& coord, double* dist, const int middlePoints) const {
    if (dist != nullptr) {
        *dist = RS_MAXDOUBLE;
    }
    RS_Vector vStart(false), vControl(false), vEnd(false), vNext(false), vRes(false);

    if (middlePoints < 1) {
        return vRes;
    }
    if (m_data.closed) {
        return vRes;
    }

    const size_t n = m_data.controlPoints.size();

    if (n < 1) {
        return vRes;
    }

    vStart = m_data.controlPoints.at(0);

    if (n < 2) {
        if (dist != nullptr) {
            *dist = (vStart - coord).magnitude();
        }
        return vStart;
    }

    vEnd = m_data.controlPoints.at(1);

    if (n < 3) {
        return getNearestMiddleLine(vStart, vEnd, coord, dist, middlePoints);
    }

    double dCurDist = 0., dt = 0.;
    double dMinDist = RS_MAXDOUBLE;
    const double dDist = getLength() / (1.0 + middlePoints);
    if (!std::isfinite(dDist) || dDist < 0.) return RS_Vector(false);

    vControl = vEnd;
    vEnd = m_data.controlPoints.at(2);

    if (n < 4) {
        dt = getQuadPointAtDist(vStart, vControl, vEnd, 0.0, dDist);
        if (!std::isfinite(dt) || dt < 0. || dt > 1.) return RS_Vector(false);
        vRes = getQuadPoint(vStart, vControl, vEnd, dt);
        if (!finiteValidPoint(vRes)) return RS_Vector(false);
        dMinDist = (vRes - coord).magnitude();
        for (int j = 1; j < middlePoints; j++) {
            const double next = getQuadPointAtDist(vStart, vControl, vEnd, dt, dDist);
            if (!std::isfinite(next) || next < dt || next > 1.) return RS_Vector(false);
            dt = next;
            vNext = getQuadPoint(vStart, vControl, vEnd, dt);
            if (!finiteValidPoint(vNext)) return RS_Vector(false);
            dCurDist = (vNext - coord).magnitude();

            if (dCurDist < dMinDist) {
                dMinDist = dCurDist;
                vRes = vNext;
            }
        }

        if (dist != nullptr) {
            *dist = dMinDist;
        }
        return vRes;
    }

    int iNext{0};
    vRes = getSplinePointAtDist(dDist, 1, 0.0, &iNext, &dt);
    if (vRes.valid) {
        dMinDist = (vRes - coord).magnitude();
    }
    int i = 2;
    while (vRes.valid && i <= middlePoints) {
        vNext = getSplinePointAtDist(dDist, iNext, dt, &iNext, &dt);
        if (!vNext.valid) return RS_Vector(false);
        dCurDist = (vNext - coord).magnitude();

        if (vNext.valid && dCurDist < dMinDist) {
            dMinDist = dCurDist;
            vRes = vNext;
        }
        i++;
    }

    if (dist != nullptr) {
        *dist = dMinDist;
    }
    return vRes;
}

RS_Vector LC_SplinePoints::doGetNearestDist([[maybe_unused]] double distance, [[maybe_unused]] const RS_Vector& coord, double* dist) const {
    printf("getNearestDist\n");
    if (dist != nullptr) {
        *dist = RS_MAXDOUBLE;
    }

    return RS_Vector(false);
}

void LC_SplinePoints::move(const RS_Vector& offset) {
    // The caller may pass a point belonging to this spline.
    const RS_Vector displacement = offset;
    if (finiteValidPoint(displacement) && displacement.x == 0.0 && displacement.y == 0.0 &&
        displacement.z == 0.0 && finiteValidGeometry(m_data)) {
        calculateBorders();
        return;
    }
    if (finiteValidPoint(displacement) && transformRoundsAway(m_data,
        [&](RS_Vector& point) { point.move(displacement); }, [](RS_Vector&) {})) {
        calculateBorders();
        return;
    }
    for (auto& v : m_data.splinePoints) {
        v.move(displacement);
    }
    for (auto& v : m_data.controlPoints) {
        v.move(displacement);
    }
    update();
}

void LC_SplinePoints::rotate(const RS_Vector& center, const double angle) {
    rotate(center, RS_Vector(angle));
}

void LC_SplinePoints::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    const RS_Vector pivot = center;
    const RS_Vector rotation = angleVector;
    if (finiteValidPoint(pivot) && finiteValidPoint(rotation) && rotation.x == 1.0 &&
        rotation.y == 0.0 && finiteValidGeometry(m_data)) {
        calculateBorders();
        return;
    }
    if (finiteValidPoint(pivot) && finiteValidPoint(rotation) && transformRoundsAway(m_data,
        [&](RS_Vector& point) { point.rotate(pivot, rotation); },
        [&](RS_Vector& tangent) { tangent.rotate(RS_Vector{0.0, 0.0, 0.0}, rotation); })) {
        calculateBorders();
        return;
    }
    for (auto& v : m_data.splinePoints) {
        v.rotate(pivot, rotation);
    }
    for (auto& v : m_data.controlPoints) {
        v.rotate(pivot, rotation);
    }
    m_data.fitStartTangent.rotate(RS_Vector{0.0, 0.0, 0.0}, rotation);
    m_data.fitEndTangent.rotate(RS_Vector{0.0, 0.0, 0.0}, rotation);
    update();
}

void LC_SplinePoints::scale(const RS_Vector& center, const RS_Vector& factor) {
    const RS_Vector pivot = center;
    const RS_Vector scaling = factor;
    if (finiteValidPoint(pivot) && finiteValidPoint(scaling) && scaling.x == 1.0 && scaling.y == 1.0 &&
        finiteValidGeometry(m_data) &&
        sameDoubleBits(m_data.fitStartTangent.z, m_data.fitStartTangent.z * scaling.z) &&
        sameDoubleBits(m_data.fitEndTangent.z, m_data.fitEndTangent.z * scaling.z)) {
        calculateBorders();
        return;
    }
    if (finiteValidPoint(pivot) && finiteValidPoint(scaling) && transformRoundsAway(m_data,
        [&](RS_Vector& point) { point.scale(pivot, scaling); },
        [&](RS_Vector& tangent) { transformTangentByScale(tangent, scaling); })) {
        calculateBorders();
        return;
    }
    const bool hadConsistentFitTangents = fitTangentsMatchCurve();
    for (auto& v : m_data.splinePoints) {
        v.scale(pivot, scaling);
    }
    for (auto& v : m_data.controlPoints) {
        v.scale(pivot, scaling);
    }
    transformTangentByScale(m_data.fitStartTangent, scaling);
    transformTangentByScale(m_data.fitEndTangent, scaling);
    update();
    if (hadConsistentFitTangents) refreshFitTangentDirections(*this);
}

void LC_SplinePoints::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    const RS_Vector first = axisPoint1;
    const RS_Vector second = axisPoint2;
    bool unchanged = finiteValidPointForMirrorGuard(first) &&
        finiteValidPointForMirrorGuard(second) && !m_data.controlPoints.empty() &&
        finiteValidGeometryForMirrorGuard(m_data) &&
        (m_data.cut || m_data.useControlPoints || hasEnoughFitPointsForMirrorGuard(m_data));
    const auto mirrorPoint = [&](RS_Vector& point) {
        const RS_Vector before = point;
        RS_Vector& result = point.mirror(first, second);
        if (&result != &point || !samePointBits(before, point)) unchanged = false;
    };
    for (auto& v : m_data.splinePoints) {
        mirrorPoint(v);
    }
    for (auto& v : m_data.controlPoints) {
        mirrorPoint(v);
    }
    const RS_Vector startBefore = m_data.fitStartTangent;
    const RS_Vector endBefore = m_data.fitEndTangent;
    const bool startAxisValid = transformTangentByMirror(m_data.fitStartTangent, first, second);
    const bool endAxisValid = transformTangentByMirror(m_data.fitEndTangent, first, second);
    unchanged = unchanged && startAxisValid && endAxisValid &&
        samePointBits(startBefore, m_data.fitStartTangent) &&
        samePointBits(endBefore, m_data.fitEndTangent);
    if (unchanged) calculateBorders();
    else update();
}

RS_Entity& LC_SplinePoints::shear(const double k) {
    if (k == 0.0 && finiteValidGeometry(m_data)) {
        calculateBorders();
        return *this;
    }
    if (std::isfinite(k) && transformRoundsAway(m_data,
        [&](RS_Vector& point) { point.shear(k); }, [&](RS_Vector& tangent) { tangent.shear(k); })) {
        calculateBorders();
        return *this;
    }
    const bool hadConsistentFitTangents = fitTangentsMatchCurve();
    for (auto& v : m_data.splinePoints) {
        v.shear(k);
    }
    for (auto& v : m_data.controlPoints) {
        v.shear(k);
    }
    m_data.fitStartTangent.shear(k);
    m_data.fitEndTangent.shear(k);
    update();
    if (hadConsistentFitTangents) refreshFitTangentDirections(*this);
    return *this;
}

void LC_SplinePoints::moveRef(const RS_Vector& ref, const RS_Vector& offset) {
    const RS_Vector reference = ref;
    const RS_Vector displacement = offset;
    const auto refreshNoop = [&] {
        if (finiteValidPoint(reference) && finiteValidPoint(displacement) && finiteValidGeometry(m_data))
            calculateBorders();
    };
    // Do not refit the net or discard fit tangents when no stored point would
    // change. In particular, adding signed zero can change zero's bit pattern.
    if (displacement.x == 0.0 && displacement.y == 0.0 && displacement.z == 0.0) {
        refreshNoop();
        return;
    }
    const auto changes = [&](const RS_Vector& point) {
        if (!(reference.distanceTo(point) < 1.0e-4)) return false;
        RS_Vector next = point;
        next.move(displacement);
        const auto same = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
        return !same(point.x, next.x) || !same(point.y, next.y) || !same(point.z, next.z) ||
               point.valid != next.valid;
    };
    if (std::none_of(m_data.splinePoints.begin(), m_data.splinePoints.end(), changes) &&
        std::none_of(m_data.controlPoints.begin(), m_data.controlPoints.end(), changes)) {
        refreshNoop();
        return;
    }
    for (auto& v : m_data.splinePoints) {
        // fixme - magic value - replace by constant
        if (reference.distanceTo(v) < 1.0e-4) {
            v.move(displacement);
        }
    }
    for (auto& v : m_data.controlPoints) {
        // fixme - magic value - replace by constant
        if (reference.distanceTo(v) < 1.0e-4) {
            v.move(displacement);
        }
    }
    m_data.clearFitTangents();
    update();
}

void LC_SplinePoints::revertDirection() {
    size_t j = m_data.splinePoints.size() - 1;
    for (size_t k = 0; k < m_data.splinePoints.size() / 2; ++k) {
        std::swap(m_data.splinePoints[k], m_data.splinePoints[j--]);
    }
    j = m_data.controlPoints.size() - 1;
    for (size_t k = 0; k < m_data.controlPoints.size() / 2; ++k) {
        std::swap(m_data.controlPoints[k], m_data.controlPoints[j--]);
    }
    std::swap(m_data.fitStartTangent, m_data.fitEndTangent);
    m_data.fitStartTangent *= -1.0;
    m_data.fitEndTangent *= -1.0;
    update();
}

/**
 * @return The reference points of the spline.
 */
const std::vector<RS_Vector>& LC_SplinePoints::getPoints() const {
    if (m_data.cut) {
        return m_data.controlPoints;
    }
    return m_data.splinePoints;
}

const std::vector<RS_Vector>& LC_SplinePoints::getControlPoints() const {
    return m_data.controlPoints;
}

// fixme - sand - this method is used only for writing spline points... do we really neede a copy of the vector there?
std::vector<RS_Vector> LC_SplinePoints::getStrokePoints() const {
    const int p1 = getGraphicVariableInt("$SPLINESEGS", 8);
    std::vector<RS_Vector> result;
    fillStrokePoints(p1, result);
    return result;
}

void LC_SplinePoints::fillStrokePoints(const int splineSegments, std::vector<RS_Vector>& points) const {
    size_t iSplines = m_data.controlPoints.size();
    if (!m_data.closed) {
        iSplines -= 2;
    }

    RS_Vector vStart(false), vControl(false), vEnd(false);
    for (size_t i = 1; i <= iSplines; ++i) {
        const int iPts = getQuadPoints(i, &vStart, &vControl, &vEnd);
        if (iPts > 2) {
            strokeQuad(&points, vStart, vControl, vEnd, splineSegments);
        }
        else if (iPts > 1) {
            points.push_back(vStart);
        }
    }

    if (!m_data.closed && vEnd.valid) {
        points.push_back(vEnd);
    }
}

/**
 * push_backs the given point to the control points.
 */
bool LC_SplinePoints::addPoint(const RS_Vector& v) {
    if (m_data.cut) {
        return false;
    }

    if (m_data.splinePoints.empty() || (v - m_data.splinePoints.back()).squared() > RS_TOLERANCE2) {
        m_data.clearFitTangents();
        m_data.splinePoints.push_back(v);
        return true;
    }
    return false;
}

/**
 * Removes the control point that was last added.
 */
void LC_SplinePoints::removeLastPoint() {
    if (!m_data.splinePoints.empty()) {
        m_data.clearFitTangents();
        m_data.splinePoints.pop_back();
    }
}

void LC_SplinePoints::addControlPoint(const RS_Vector& v) {
    m_data.clearFitTangents();
    m_data.controlPoints.push_back(v);
}

std::vector<double> getMatrix(const size_t iCount, const bool bClosed, const std::vector<double>& dt) {
    if (bClosed && (iCount < 3 || dt.size() != iCount)) {
        return {};
    }
    if (!bClosed && (iCount < 4 || dt.size() != iCount - 2)) {
        return {};
    }

    // closed: iDim = 5*iCount - 6; // n + 2*(n - 1) + 2*(n - 2)
    // not closed: iDim = 3*iCount - 8; // (n - 2) + 2*(n - 3)
    const int iDim = bClosed ? 5 * iCount - 6 : 3 * iCount - 8;

    std::vector<double> dRes(iDim);

    if (bClosed) {
        double* pdDiag = dRes.data();
        double* pdDiag1 = &dRes[iCount];
        double* pdDiag2 = &dRes[2 * iCount - 1];
        double* pdLastCol1 = &dRes[3 * iCount - 2];
        double* pdLastCol2 = &dRes[4 * iCount - 4];

        double x1 = (1.0 - dt[0]) * (1.0 - dt[0]) / 2.0;
        double x3 = dt[0] * dt[0] / 2.0;
        double x2 = x1 + 2.0 * dt[0] * (1.0 - dt[0]) + x3;

        pdDiag[0] = std::sqrt(x2);
        pdDiag1[0] = x3 / pdDiag[0];
        pdLastCol1[0] = x1 / pdDiag[0];

        x1 = (1.0 - dt[1]) * (1.0 - dt[1]) / 2.0;
        x3 = dt[1] * dt[1] / 2.0;
        x2 = x1 + 2.0 * dt[1] * (1.0 - dt[1]) + x3;

        pdDiag2[0] = x1 / pdDiag[0];

        pdDiag[1] = std::sqrt(x2 - pdDiag1[0] * pdDiag2[0]);
        pdDiag1[1] = x3 / pdDiag[1];
        pdLastCol1[1] = -pdDiag2[0] * pdLastCol1[0] / pdDiag[1];

        for (size_t i = 2; i < iCount - 2; i++) {
            x1 = (1.0 - dt[i]) * (1.0 - dt[i]) / 2.0;
            x3 = dt[i] * dt[i] / 2.0;
            x2 = x1 + 2.0 * dt[i] * (1.0 - dt[i]) + x3;

            pdDiag2[i - 1] = x1 / pdDiag[i - 1];

            pdDiag[i] = std::sqrt(x2 - pdDiag1[i - 1] * pdDiag2[i - 1]);
            pdDiag1[i] = x3 / pdDiag[i];
            pdLastCol1[i] = -pdDiag2[i - 1] * pdLastCol1[i - 1] / pdDiag[i];
        }
        x1 = (1.0 - dt[iCount - 2]) * (1.0 - dt[iCount - 2]) / 2.0;
        x3 = dt[iCount - 2] * dt[iCount - 2] / 2.0;
        x2 = x1 + 2.0 * dt[iCount - 2] * (1.0 - dt[iCount - 2]) + x3;

        pdDiag2[iCount - 3] = x1 / pdDiag[iCount - 3];

        pdDiag[iCount - 2] = std::sqrt(x2 - pdDiag1[iCount - 3] * pdDiag2[iCount - 3]);
        pdDiag1[iCount - 2] = (x3 - pdDiag2[iCount - 3] * pdLastCol1[iCount - 3]) / pdDiag[iCount - 2];

        x1 = (1.0 - dt[iCount - 1]) * (1.0 - dt[iCount - 1]) / 2.0;
        x3 = dt[iCount - 1] * dt[iCount - 1] / 2.0;
        x2 = x1 + 2.0 * dt[iCount - 1] * (1.0 - dt[iCount - 1]) + x3;

        pdLastCol2[0] = x3 / pdDiag[0];
        double dLastColSum = pdLastCol1[0] * pdLastCol2[0];
        for (size_t i = 1; i < iCount - 2; i++) {
            pdLastCol2[i] = -pdLastCol2[i - 1] * pdDiag1[i - 1] / pdDiag[i];
            dLastColSum += pdLastCol1[i] * pdLastCol2[i];
        }

        pdDiag2[iCount - 2] = (x1 - pdDiag1[iCount - 3] * pdLastCol2[iCount - 3]) / pdDiag[iCount - 2];

        dLastColSum += pdDiag1[iCount - 2] * pdDiag2[iCount - 2];
        pdDiag[iCount - 1] = std::sqrt(x2 - dLastColSum);
    }
    else {
        double* pdDiag = dRes.data();
        double* pdDiag1 = &dRes[iCount - 2];
        double* pdDiag2 = &dRes[2 * iCount - 5];

        double x3 = dt[0] * dt[0] / 2.0;
        double x2 = 2.0 * dt[0] * (1.0 - dt[0]) + x3;
        pdDiag[0] = std::sqrt(x2);
        pdDiag1[0] = x3 / pdDiag[0];

        for (size_t i = 1; i < iCount - 3; i++) {
            const double x1 = (1.0 - dt[i]) * (1.0 - dt[i]) / 2.0;
            x3 = dt[i] * dt[i] / 2.0;
            x2 = x1 + 2.0 * dt[i] * (1.0 - dt[i]) + x3;

            pdDiag2[i - 1] = x1 / pdDiag[i - 1];
            pdDiag[i] = std::sqrt(x2 - pdDiag1[i - 1] * pdDiag2[i - 1]);
            pdDiag1[i] = x3 / pdDiag[i];
        }

        const double x1 = (1.0 - dt[iCount - 3]) * (1.0 - dt[iCount - 3]) / 2.0;
        x2 = x1 + 2.0 * dt[iCount - 3] * (1.0 - dt[iCount - 3]);
        pdDiag2[iCount - 4] = x1 / pdDiag[iCount - 4];
        pdDiag[iCount - 3] = std::sqrt(x2 - pdDiag1[iCount - 4] * pdDiag2[iCount - 4]);
    }

    return dRes;
}

namespace {
/** a / (a + b) for chord lengths, or NaN when both vanish */
double chordRatio(const double a, const double b) {
    const double sum = a + b;
    return (sum > 0.0) ? a / sum : std::numeric_limits<double>::quiet_NaN();
}

bool isFiniteValue(const double v) {
    return std::isfinite(v);
}

/**
 * Appends to @p controls the control points of the quadratic spline through the
 * fit points of @p data. On false @p controls may hold a partial result and must
 * be discarded.
 */
bool fitControlPoints(const LC_SplinePointsData& data, std::vector<RS_Vector>& controls) {

    const size_t n = data.splinePoints.size();

    std::vector<RS_Vector> uniqueFitPoints;
    uniqueFitPoints.reserve(n);
    for (const RS_Vector& point : data.splinePoints) {
        if (uniqueFitPoints.empty() || point.x != uniqueFitPoints.back().x || point.y != uniqueFitPoints.back().y ||
            point.z != uniqueFitPoints.back().z) {
            uniqueFitPoints.push_back(point);
        }
    }
    if (data.closed && uniqueFitPoints.size() > 1 &&
        uniqueFitPoints.front().x == uniqueFitPoints.back().x &&
        uniqueFitPoints.front().y == uniqueFitPoints.back().y &&
        uniqueFitPoints.front().z == uniqueFitPoints.back().z) {
        uniqueFitPoints.pop_back();
    }
    if (uniqueFitPoints.size() != n) {
        LC_SplinePointsData normalized = data;
        normalized.splinePoints = std::move(uniqueFitPoints);
        return fitControlPoints(normalized, controls);
    }

    if (data.closed && n < 3) {
        if (n > 0) {
            controls.push_back(data.splinePoints.at(0));
        }
        if (n > 1) {
            controls.push_back(data.splinePoints.at(1));
        }
        return true;
    }

    if (!data.closed && n < 4) {
        // use control points directly, reserved for parabola
        if (data.useControlPoints && controls.size() == 3) {
            return true;
        }
        if (n > 0) {
            controls.push_back(data.splinePoints.at(0));
        }
        if (n > 2) {
            const RS_Vector vControl = getThreePointsControl(data.splinePoints.at(0), data.splinePoints.at(1),
                                                             data.splinePoints.at(2));
            if (vControl.valid) {
                controls.push_back(vControl);
            }
        }
        if (n > 1) {
            controls.push_back(data.splinePoints.at(n - 1));
        }
        return true;
    }

    const int iDim = data.closed ? n : n - 2;

    std::vector<double> dt(iDim);

    if (data.closed) {
        double dl1 = (data.splinePoints.at(n - 1) - data.splinePoints.at(0)).magnitude();
        double dl2 = (data.splinePoints.at(1) - data.splinePoints.at(0)).magnitude();
        dt[0] = chordRatio(dl1, dl2);
        for (int i = 1; i < iDim - 1; i++) {
            dl1 = dl2;
            dl2 = (data.splinePoints.at(i + 1) - data.splinePoints.at(i)).magnitude();
            dt[i] = chordRatio(dl1, dl2);
        }
        dl1 = (data.splinePoints.at(n - 1) - data.splinePoints.at(n - 2)).magnitude();
        dl2 = (data.splinePoints.at(0) - data.splinePoints.at(n - 1)).magnitude();
        dt[iDim - 1] = chordRatio(dl1, dl2);
    }
    else {
        double dl1 = (data.splinePoints.at(1) - data.splinePoints.at(0)).magnitude();
        double dl2 = (data.splinePoints.at(2) - data.splinePoints.at(1)).magnitude();
        dt[0] = chordRatio(dl1, dl2 / 2.0);
        for (int i = 1; i < iDim - 1; i++) {
            dl1 = dl2;
            dl2 = (data.splinePoints.at(i + 2) - data.splinePoints.at(i + 1)).magnitude();
            dt[i] = chordRatio(dl1, dl2);
        }
        dl1 = dl2;
        dl2 = (data.splinePoints.at(iDim) - data.splinePoints.at(iDim + 1)).magnitude();
        dt[iDim - 1] = chordRatio(dl1, 2.0 * dl2);
    }

    // coincident consecutive fit points leave a chord ratio undefined
    if (!std::all_of(dt.begin(), dt.end(), isFiniteValue)) {
        return false;
    }

    const std::vector<double> pdMatrix = getMatrix(n, data.closed, dt);

    if (pdMatrix.empty() || !std::all_of(pdMatrix.begin(), pdMatrix.end(), isFiniteValue)) {
        return false; // a pivot vanished or went negative: the system is singular
    }

    std::vector<double> dx(iDim);
    std::vector<double> dy(iDim);
    std::vector<double> dx2(iDim);
    std::vector<double> dy2(iDim);

    if (data.closed) {
        const double* pdDiag = pdMatrix.data();
        const double* pdDiag1 = &pdMatrix[n];
        const double* pdDiag2 = &pdMatrix[2 * n - 1];
        const double* pdLastCol1 = &pdMatrix[3 * n - 2];
        const double* pdLastCol2 = &pdMatrix[4 * n - 4];

        dx[0] = data.splinePoints.at(0).x / pdDiag[0];
        dy[0] = data.splinePoints.at(0).y / pdDiag[0];
        for (int i = 1; i < iDim - 1; i++) {
            dx[i] = (data.splinePoints.at(i).x - pdDiag2[i - 1] * dx[i - 1]) / pdDiag[i];
            dy[i] = (data.splinePoints.at(i).y - pdDiag2[i - 1] * dy[i - 1]) / pdDiag[i];
        }

        dx[iDim - 1] = data.splinePoints.at(iDim - 1).x - pdDiag2[iDim - 2] * dx[iDim - 2];
        dy[iDim - 1] = data.splinePoints.at(iDim - 1).y - pdDiag2[iDim - 2] * dy[iDim - 2];
        for (int i = 0; i < iDim - 2; i++) {
            dx[iDim - 1] -= dx[i] * pdLastCol2[i];
            dy[iDim - 1] -= dy[i] * pdLastCol2[i];
        }
        dx[iDim - 1] /= pdDiag[iDim - 1];
        dy[iDim - 1] /= pdDiag[iDim - 1];

        dx2[iDim - 1] = dx[iDim - 1] / pdDiag[iDim - 1];
        dy2[iDim - 1] = dy[iDim - 1] / pdDiag[iDim - 1];
        dx2[iDim - 2] = (dx[iDim - 2] - pdDiag1[iDim - 2] * dx2[iDim - 1]) / pdDiag[iDim - 2];
        dy2[iDim - 2] = (dy[iDim - 2] - pdDiag1[iDim - 2] * dy2[iDim - 1]) / pdDiag[iDim - 2];

        for (int i = iDim - 3; i >= 0; i--) {
            dx2[i] = (dx[i] - pdDiag1[i] * dx2[i + 1] - pdLastCol1[i] * dx2[iDim - 1]) / pdDiag[i];
            dy2[i] = (dy[i] - pdDiag1[i] * dy2[i + 1] - pdLastCol1[i] * dy2[iDim - 1]) / pdDiag[i];
        }

        for (int i = 0; i < iDim; i++) {
            controls.emplace_back(dx2[i], dy2[i]);
        }
    }
    else {
        const double* pdDiag = pdMatrix.data();
        const double* pdDiag1 = &pdMatrix[n - 2];
        const double* pdDiag2 = &pdMatrix[2 * n - 5];

        dx[0] = (data.splinePoints.at(1).x - data.splinePoints.at(0).x * (1.0 - dt[0]) * (1.0 - dt[0])) / pdDiag[0];
        dy[0] = (data.splinePoints.at(1).y - data.splinePoints.at(0).y * (1.0 - dt[0]) * (1.0 - dt[0])) / pdDiag[0];
        for (int i = 1; i < iDim - 1; i++) {
            dx[i] = (data.splinePoints.at(i + 1).x - pdDiag2[i - 1] * dx[i - 1]) / pdDiag[i];
            dy[i] = (data.splinePoints.at(i + 1).y - pdDiag2[i - 1] * dy[i - 1]) / pdDiag[i];
        }
        dx[iDim - 1] = ((data.splinePoints.at(iDim).x - data.splinePoints.at(iDim + 1).x * dt[n - 3] * dt[n - 3]) - pdDiag2[iDim - 2] *
            dx[iDim - 2]) / pdDiag[iDim - 1];
        dy[iDim - 1] = ((data.splinePoints.at(iDim).y - data.splinePoints.at(iDim + 1).y * dt[n - 3] * dt[n - 3]) - pdDiag2[iDim - 2] *
            dy[iDim - 2]) / pdDiag[iDim - 1];

        dx2[iDim - 1] = dx[iDim - 1] / pdDiag[iDim - 1];
        dy2[iDim - 1] = dy[iDim - 1] / pdDiag[iDim - 1];

        for (int i = iDim - 2; i >= 0; i--) {
            dx2[i] = (dx[i] - pdDiag1[i] * dx2[i + 1]) / pdDiag[i];
            dy2[i] = (dy[i] - pdDiag1[i] * dy2[i + 1]) / pdDiag[i];
        }

        controls.push_back(data.splinePoints.at(0));
        for (int i = 0; i < iDim; i++) {
            controls.emplace_back(dx2[i], dy2[i]);
        }
        controls.push_back(data.splinePoints.at(n - 1));
    }

    return std::all_of(controls.begin(), controls.end(), [](const RS_Vector& v) {
        return v.valid && std::isfinite(v.x) && std::isfinite(v.y);
    });
}
} // namespace

void LC_SplinePoints::updateControlPointsUI() {
    if (m_data.cut) {
        return; // no update after trim operation
    }

    // Rebuild into a local vector and publish only a complete, finite result, so
    // fit points the solver cannot handle (coincident neighbours, a singular
    // system) keep the previous control points instead of NaN or a partial set.
    std::vector<RS_Vector> controls;
    if (m_data.useControlPoints) {
        controls = m_data.controlPoints;
    }
    if (fitControlPoints(m_data, controls)) {
        m_data.controlPoints = std::move(controls);
    }
}

double getLinePointAtDist(const double dLen, const double t1, const double dDist) {
    return t1 + dDist / dLen;
}

// returns new pattern offset;
double drawPatternLine(const std::vector<double>& pdPattern, const int iPattern, double patternOffset, QPainterPath& qPath,
                       const RS_Vector& x1, const RS_Vector& x2) {
    const double dLen = (x2 - x1).magnitude();
    if (dLen < RS_TOLERANCE) {
        return patternOffset;
    }

    int i = 0;
    double dCurSegLen = 0.0;
    double dSegOffs = 0.0;
    while (patternOffset > RS_TOLERANCE) {
        if (i >= iPattern) {
            i = 0;
        }
        dCurSegLen = std::abs(pdPattern[i++]);
        if (patternOffset > dCurSegLen) {
            patternOffset -= dCurSegLen;
        }
        else {
            dSegOffs = patternOffset;
            patternOffset = 0.0;
        }
    }
    if (i > 0) {
        i--;
    }

    dCurSegLen = std::abs(pdPattern[i]) - dSegOffs;
    dSegOffs = 0.0;

    double dt1 = 0.0;
    double dt2 = 1.0;
    double dCurLen = dLen;
    if (dCurSegLen < dCurLen) {
        //        double dt2bak=dt1;
        dt2 = getLinePointAtDist(dLen, dt1, dCurSegLen);
        dCurLen -= dCurSegLen;
    }
    else {
        dSegOffs = dCurLen;
        dCurLen = 0.0;
    }

    RS_Vector p2 = x1 * (1.0 - dt2) + x2 * dt2;
    if (pdPattern[i] < 0) {
        qPath.moveTo(QPointF(p2.x, p2.y));
    }
    else {
        qPath.lineTo(QPointF(p2.x, p2.y));
    }

    i++;
    dt1 = dt2;

    while (dCurLen > RS_TOLERANCE) {
        if (i >= iPattern) {
            i = 0;
        }

        dCurSegLen = std::abs(pdPattern[i]);
        if (dCurLen > dCurSegLen) {
            dt2 = getLinePointAtDist(dLen, dt1, dCurSegLen);
            dCurLen -= dCurSegLen;
        }
        else {
            dt2 = 1.0;
            dSegOffs = dCurLen;
            dCurLen = 0.0;
        }

        p2 = x1 * (1.0 - dt2) + x2 * dt2;
        if (pdPattern[i] < 0) {
            qPath.moveTo(QPointF(p2.x, p2.y));
        }
        else {
            qPath.lineTo(QPointF(p2.x, p2.y));
        }

        i++;
        dt1 = dt2;
    }

    i--;

    while (i > 0) {
        dSegOffs += std::abs(pdPattern[--i]);
    }
    return dSegOffs;
}

// returns new pattern offset;
double drawPatternQuad(const std::vector<double>& pdPattern, const int iPattern, double patternOffset, QPainterPath& qPath,
                       const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2) {
    const double originalOffset = patternOffset;
    const double dLen = getQuadLength(x1, c1, x2, 0.0, 1.0);
    if (!std::isfinite(dLen) || dLen < RS_TOLERANCE) {
        return originalOffset;
    }
    struct PatternStep { bool draw; QPointF control; QPointF end; };
    std::vector<PatternStep> stagedSteps;

    int i = 0;
    double dCurSegLen = 0.0;
    double dSegOffs = 0.0;
    while (patternOffset > RS_TOLERANCE) {
        if (i >= iPattern) {
            i = 0;
        }
        dCurSegLen = std::abs(pdPattern[i++]);
        if (patternOffset > dCurSegLen) {
            patternOffset -= dCurSegLen;
        }
        else {
            dSegOffs = patternOffset;
            patternOffset = 0.0;
        }
    }
    if (i > 0) {
        i--;
    }

    dCurSegLen = std::abs(pdPattern[i]) - dSegOffs;
    dSegOffs = 0.0;

    double dt1 = 0.0;
    double dt2 = 1.0;
    double dCurLen = dLen;
    if (dCurSegLen < dCurLen) {
        dt2 = getQuadPointAtDist(x1, c1, x2, dt1, dCurSegLen);
        if (!std::isfinite(dt2) || dt2 < dt1 || dt2 > 1.) return originalOffset;
        dCurLen -= dCurSegLen;
    }
    else {
        dSegOffs = dCurLen;
        dCurLen = 0.0;
    }

    RS_Vector c2;

    RS_Vector p2 = getQuadPoint(x1, c1, x2, dt2);
    if (!finiteValidPoint(p2)) return originalOffset;
    if (pdPattern[i] < 0) {
        stagedSteps.push_back({false, {}, QPointF(p2.x, p2.y)});
    }
    else {
        c2 = getSubQuadControlPoint(x1, c1, x2, dt1, dt2);
        if (!finiteValidPoint(c2)) return originalOffset;
        stagedSteps.push_back({true, QPointF(c2.x, c2.y), QPointF(p2.x, p2.y)});
    }

    i++;
    dt1 = dt2;

    while (dCurLen > RS_TOLERANCE) {
        if (i >= iPattern) {
            i = 0;
        }

        dCurSegLen = std::abs(pdPattern[i]);
        if (dCurLen > dCurSegLen) {
            dt2 = getQuadPointAtDist(x1, c1, x2, dt1, dCurSegLen);
            if (!std::isfinite(dt2) || dt2 < dt1 || dt2 > 1.) return originalOffset;
            dCurLen -= dCurSegLen;
        }
        else {
            dt2 = 1.0;
            dSegOffs = dCurLen;
            dCurLen = 0.0;
        }

        p2 = getQuadPoint(x1, c1, x2, dt2);
        if (!finiteValidPoint(p2)) return originalOffset;
        if (pdPattern[i] < 0) {
            stagedSteps.push_back({false, {}, QPointF(p2.x, p2.y)});
        }
        else {
            c2 = getSubQuadControlPoint(x1, c1, x2, dt1, dt2);
            if (!finiteValidPoint(c2)) return originalOffset;
            stagedSteps.push_back({true, QPointF(c2.x, c2.y), QPointF(p2.x, p2.y)});
        }

        i++;
        dt1 = dt2;
    }

    i--;

    while (i > 0) {
        dSegOffs += std::abs(pdPattern[--i]);
    }
    for (const auto& step : stagedSteps) {
        if (step.draw) qPath.quadTo(step.control, step.end);
        else qPath.moveTo(step.end);
    }
    return dSegOffs;
}

void LC_SplinePoints::draw(RS_Painter* painter) {
    // Adjust dash offset
    painter->updateDashOffset(this);
    painter->drawSplinePointsWCS(m_data.controlPoints, m_data.closed);
}

void LC_SplinePoints::updateLength() {
    size_t n = m_data.controlPoints.size();

    if (n < 2) {
        m_cachedLength = 0;
        return;
    }

    RS_Vector vStart(false), vControl(false), vEnd(false);

    //UpdateControlPoints();

    double dRes = 0.0;

    if (m_data.closed) {
        if (n < 3) {
            m_cachedLength = 0.0;
            return;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        dRes = getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            dRes += getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        dRes += getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
        if (n < 3) {
            m_cachedLength = (vEnd - vStart).magnitude();
            return;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            m_cachedLength = getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
            return;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        dRes = getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            dRes += getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        dRes += getQuadLength(vStart, vControl, vEnd, 0.0, 1.0);
    }

    m_cachedLength = dRes;
}

double LC_SplinePoints::getDirection1() const {
    const size_t n = m_data.controlPoints.size();

    if (n < 2) {
        return 0.0;
    }

    RS_Vector vStart, vEnd;

    if (m_data.closed) {
        if (n < 3) {
            return 0.0;
        }
        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vEnd = m_data.controlPoints.at(0);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
    }

    return vStart.angleTo(vEnd);
}

double LC_SplinePoints::getDirection2() const {
    const size_t n = m_data.controlPoints.size();

    if (n < 2) {
        return 0.0;
    }

    RS_Vector vStart, vEnd;

    if (m_data.closed) {
        if (n < 3) {
            return 0.0;
        }
        vStart = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
    }
    else {
        vStart = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);
    }

    return vEnd.angleTo(vStart);
}

RS_VectorSolutions LC_SplinePoints::getTangentPoint(const RS_Vector& point) const {
    RS_VectorSolutions ret;
    size_t n = m_data.controlPoints.size();

    if (n < 3) {
        return ret;
    }

    RS_Vector vStart(false), vControl(false), vEnd(false);

    if (m_data.closed) {
        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vControl = m_data.controlPoints.at(1);
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);
            return ret;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        addQuadTangentPoints(&ret, point, vStart, vControl, vEnd);
    }

    return ret;
}

RS_Vector LC_SplinePoints::getTangentDirection(const RS_Vector& point) const {
    const size_t n = m_data.controlPoints.size();

    RS_Vector vStart(false), vControl(false), vEnd(false), vRes(false);

    if (n < 2) {
        return vStart;
    }

    double dt = 0.0;
    const int iQuad = getNearestQuad(point, nullptr, &dt);
    if (iQuad < 0) {
        return vStart;
    }

    const int i = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);

    if (i < 2) {
        return vStart;
    }
    if (i < 3) {
        vRes = vEnd - vStart;
    }
    else {
        vRes = getQuadDirAtPoint(vStart, vControl, vEnd, dt);
    }

    return vRes;
}

/**
 * Dumps the spline's m_data to stdout.
 */
std::ostream& operator <<(std::ostream& os, const LC_SplinePoints& l) {
    os << " SplinePoints: " << l.getData() << "\n";
    return os;
}

RS2::EntityType LC_SplinePoints::rtti() const {
    return RS2::EntitySplinePoints;
}

/** @return false */
bool LC_SplinePoints::isEdge() const {
    return true;
}

/** @return Copy of m_data that defines the spline. */
const LC_SplinePointsData& LC_SplinePoints::getData() const {
    return m_data;
}

/** @return Copy of m_data that defines the spline. */
LC_SplinePointsData& LC_SplinePoints::getData() {
    return m_data;
}

/** @return Number of control points. */
size_t LC_SplinePoints::getNumberOfControlPoints() const {
    return m_data.controlPoints.size();
}

/**
* @retval true if the spline is closed.
* @retval false otherwise.
*/
bool LC_SplinePoints::isClosed() const {
    return m_data.closed;
}

/**
* Sets the closed flag of this spline.
*/
void LC_SplinePoints::setClosed(const bool c) {
    m_data.closed = c;
    update();
}

/*void LC_SplinePoints::trimStartpoint(const RS_Vector& pos)
{
}

void LC_SplinePoints::trimEndpoint(const RS_Vector& pos)
{
}*/

LC_SplinePoints* LC_SplinePoints::cut(const RS_Vector& pos) {
    LC_SplinePoints* ret = nullptr;

    double dt;
    const int iQuad = getNearestQuad(pos, nullptr, &dt);
    if (iQuad < 1) {
        return ret;
    }

    RS_Vector vStart(false);
    RS_Vector vControl(false);
    RS_Vector vEnd(false);

    const int iPts = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);
    if (iPts < 2) {
        return ret;
    }

    RS_Vector vPoint(false);
    if (iPts < 3) {
        vPoint = vStart * (1.0 - dt) + vEnd * dt;
    }
    else {
        vPoint = getQuadPoint(vStart, vControl, vEnd, dt);
    }

    const size_t n = m_data.controlPoints.size();

    RS_Vector vNewControl(false);
    if (m_data.closed) {
        // if the spline is closed, we must delete splinePoints, add the pos
        // as start and end point and reorder control points. We must return
        // nullptr since there will still be only one spline
        for (int i = 0; i < iQuad - 1; i++) {
            vNewControl = m_data.controlPoints.front();
            m_data.controlPoints.erase(m_data.controlPoints.begin());
            m_data.controlPoints.push_back(vNewControl);
        }

        if (iPts > 2) {
            vNewControl = getSubQuadControlPoint(vStart, vControl, vEnd, 0.0, dt);
            m_data.controlPoints.push_back(vNewControl);

            vNewControl = getSubQuadControlPoint(vStart, vControl, vEnd, dt, 1.0);
            m_data.controlPoints.front() = vNewControl;
        }
        m_data.controlPoints.push_back(vPoint);
        m_data.controlPoints.insert(m_data.controlPoints.begin(), vPoint);

        m_data.closed = false;
        m_data.cut = true;
    }
    else {
        LC_SplinePointsData newData(false, true);
        for (size_t i = iQuad + 1; i < n; i++) {
            newData.controlPoints.push_back(m_data.controlPoints.at(iQuad + 1));
            m_data.controlPoints.erase(m_data.controlPoints.begin() + iQuad + 1);
        }

        if (iPts > 2) {
            vNewControl = getSubQuadControlPoint(vStart, vControl, vEnd, 0.0, dt);
            m_data.controlPoints[iQuad] = vNewControl;

            vNewControl = getSubQuadControlPoint(vStart, vControl, vEnd, dt, 1.0);
            newData.controlPoints.insert(newData.controlPoints.begin(), vNewControl);
        }
        m_data.controlPoints.push_back(vPoint);
        newData.controlPoints.insert(newData.controlPoints.begin(), vPoint);

        ret = new LC_SplinePoints(m_parent, newData);

        m_data.cut = true;
    }

    return ret;
}

QPolygonF LC_SplinePoints::getBoundingRect(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2) {
    QPolygonF ret;
    ret << QPointF(x1.x, x1.y);
    //find t for tangent in parallel with x2 - x1
    const RS_Vector pt = (x1 - c1 * 2. + x2) * 2.;
    const RS_Vector pl = (x1 - x2);
    const double determinant = pt.x * pl.y - pt.y * pl.x;
    if (std::abs(determinant) < RS_TOLERANCE15) {
        //bezier is a straight line
        ret << QPointF(x2.x, x2.y) << ret.front();
        return ret;
    }
    const RS_Vector pc = (x1 - c1) * 2.;
    const double t = (pc.x * pl.y - pc.y * pl.x) / determinant;
    const double tr = 1. - t;
    //offset from x1 to the extreme point
    const RS_Vector pext = x1 * (tr * tr - 1) + c1 * (2. * t * tr) + x2 * (t * t);
    //perpendicular offset from x1 to the extreme point, the component of the offset perpendicular to x1-x2
    const RS_Vector dp = pext - pl * (pext.dotP(pl) / pl.squared());
    RS_Vector v1 = x1 + dp;
    ret << QPointF(v1.x, v1.y);
    v1 = x2 + dp;
    ret << QPointF(v1.x, v1.y);
    ret << ret.front();
    return ret;
}

/**
 * @brief areaLineIntegral, line integral for contour area calculation by Green's Theorem
 * Contour Area = \oint x dy
 * @return line integral \oint x dy along the spline entity
 * @author Dongxu Li
 */
double LC_SplinePoints::areaLineIntegral() const {
    size_t n = m_data.controlPoints.size();
    if (n < 2) {
        return 0.0;
    }

    auto quadAreaIntegral = [](const RS_Vector& p0, const RS_Vector& p1, const RS_Vector& p2) -> double {
        const double x0 = p0.x;
        const double y0 = p0.y;
        const double x1 = p1.x;
        const double y1 = p1.y;
        const double x2 = p2.x;
        const double y2 = p2.y;

        const double A = 2.0 * (y1 - y0);
        const double B = 2.0 * (y2 - 2.0 * y1 + y0);
        const double C = x0;
        const double D = 2.0 * (x1 - x0);
        const double E = x0 - 2.0 * x1 + x2;

        const double int1 = C * A;
        const double int2 = (C * B + D * A) / 2.0;
        const double int3 = (D * B + E * A) / 3.0;
        const double int4 = E * B / 4.0;

        return int1 + int2 + int3 + int4;
    };

    double res = 0.0;
    RS_Vector vStart, vControl, vEnd;

    if (!m_data.closed) {
        if (n == 2) {
            RS_Vector s = getStartpoint();
            RS_Vector e = getEndpoint();
            return (s.x + e.x) / 2.0 * (e.y - s.y);
        }

        // n >= 3
        vStart = m_data.controlPoints[0];
        vControl = m_data.controlPoints[1];
        if (n == 3) {
            vEnd = m_data.controlPoints[2];
            return quadAreaIntegral(vStart, vControl, vEnd);
        }

        vEnd = midpoint(m_data.controlPoints[1], m_data.controlPoints[2]);
        res += quadAreaIntegral(vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; ++i) {
            vStart = vEnd;
            vControl = m_data.controlPoints[i];
            vEnd = midpoint(m_data.controlPoints[i], m_data.controlPoints[i + 1]);
            res += quadAreaIntegral(vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints[n - 2];
        vEnd = m_data.controlPoints[n - 1];
        res += quadAreaIntegral(vStart, vControl, vEnd);
    }
    else {
        // closed, n >= 3
        if (n < 3) {
            return 0.0;
        }

        vStart = midpoint(m_data.controlPoints[n - 1], m_data.controlPoints[0]);
        vControl = m_data.controlPoints[0];
        vEnd = midpoint(m_data.controlPoints[0], m_data.controlPoints[1]);
        res += quadAreaIntegral(vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; ++i) {
            vStart = vEnd;
            vControl = m_data.controlPoints[i];
            vEnd = midpoint(m_data.controlPoints[i], m_data.controlPoints[i + 1]);
            res += quadAreaIntegral(vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints[n - 1];
        vEnd = midpoint(m_data.controlPoints[n - 1], m_data.controlPoints[0]);
        res += quadAreaIntegral(vStart, vControl, vEnd);
    }

    return res;
}

LC_AreaMoments LC_SplinePoints::momentLineIntegrals(const RS_Vector& origin) const {
    // Walk the spline's own segment decomposition: each Line or Quadratic
    // Bezier is integrated by its closed-form helper; the Quadratic Bezier
    // integrator is exact (degree-7 integrand, 8-node Gauss-Legendre).
    const size_t n = getSegmentCount();
    LC_AreaMoments res;
    for (size_t i = 0; i < n; ++i) {
        LC_SplinePointsSegment seg;
        if (!tryGetSegment(i, seg)) {
            return {};
        }
        switch (seg.kind) {
        case LC_SplinePointsSegment::Kind::Point:
            // Zero-length segment contributes nothing to the line integral.
            break;
        case LC_SplinePointsSegment::Kind::Line:
            res += LC_MomentQuadrature::segment(seg.start, seg.end, origin);
            break;
        case LC_SplinePointsSegment::Kind::Quadratic:
            res += LC_MomentQuadrature::quadraticBezier(
                seg.start, seg.control, seg.end, origin);
            break;
        }
    }
    return res;
}
