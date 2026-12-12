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

namespace {
    using LC_SplineMidpoint::midpoint;

    bool finiteValidPoint(const RS_Vector& point) {
        return point.valid && std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    }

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

    bool finiteBinary64(double value) {
        if constexpr (sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return (bits & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
        }
        return false;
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

    RS_Vector getQuadPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
        const RS_Vector point = x1 * (1.0 - dt) * (1.0 - dt) + c1 * 2.0 * dt * (1.0 - dt) + x2 * dt * dt;
        if (finiteValidPoint(point) || dt < 0. || dt > 1. || !std::isfinite(dt) ||
            !finiteValidPoint(x1) || !finiteValidPoint(c1) || !finiteValidPoint(x2)) return point;
        // The polynomial form can overflow even when the point lies inside
        // the finite control hull. De Casteljau with safe convex interpolation
        // keeps opposite-sign subtraction and same-sign addition bounded.
        const auto lerp = [dt](double a, double b) {
            return std::signbit(a) == std::signbit(b)
                ? a + (b-a)*dt : a*(1.-dt) + b*dt;
        };
        return {lerp(lerp(x1.x,c1.x), lerp(c1.x,x2.x)),
                lerp(lerp(x1.y,c1.y), lerp(c1.y,x2.y)),
                lerp(lerp(x1.z,c1.z), lerp(c1.z,x2.z))};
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

    RS_Vector getQuadDir(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
        const RS_Vector vStart = c1 - x1;
        const RS_Vector vEnd = x2 - c1;
        RS_Vector vRes(false);

        double dDist = (vEnd - vStart).squared();
        if (dDist > RS_TOLERANCE2) {
            vRes = vStart * (1.0 - dt) + vEnd * dt;
            dDist = vRes.magnitude();
            if (dDist < RS_TOLERANCE) {
                return RS_Vector(false);
            }

            return vRes / dDist;
        }

        dDist = (x2 - x1).magnitude();
        if (dDist > RS_TOLERANCE) {
            return (x2 - x1) / dDist;
        }

        return vRes;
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

    RS_Vector getQuadAtPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
        // A local frame preserves small offsets at a large drawing origin and
        // avoids multiplying an absolute control coordinate by two. If a
        // difference itself overflows, use convex de Casteljau interpolation.
        if (dt == 0.0) return x1;
        if (dt == 1.0) return x2;
        const double v = 1.0 - dt;
        const RS_Vector local = x1 + (c1 - x1) * (2.0 * dt * v) + (x2 - x1) * (dt * dt);
        if (std::isfinite(local.x) && std::isfinite(local.y) && std::isfinite(local.z)) return local;
        const auto lerp = [dt, v](double a, double b) {
            return (a < 0.0) != (b < 0.0) ? a * v + b * dt : a + (b - a) * dt;
        };
        const auto quadratic = [&](double a, double b, double c) {
            return lerp(lerp(a, b), lerp(b, c));
        };
        return {quadratic(x1.x, c1.x, x2.x), quadratic(x1.y, c1.y, x2.y),
                quadratic(x1.z, c1.z, x2.z)};
    }

    RS_Vector getQuadDirAtPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
        const RS_Vector vRes = (c1 - x1) * (1.0 - dt) + (x2 - c1) * dt;
        return vRes;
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

    using IntersectionExact = boost::multiprecision::cpp_rational;
    using IntersectionWide = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<128>>;
    using IntersectionHuge = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<800>>;

    // Error-free sum/product transforms with an FMA residual. The filter uses
    // this only on exactly normalized, moderate binary64 values in round-to-
    // nearest mode; underflow, overflow and uncertain cases fall back.
    struct IntersectionFast {
        double hi=0., lo=0.;
        IntersectionFast() = default;
        IntersectionFast(double value) : hi(value) {}
        IntersectionFast(double high, double low) : hi(high), lo(low) {}
        static IntersectionFast invalid() {
            return {std::numeric_limits<double>::quiet_NaN(), 0.};
        }
        bool finite() const { return std::isfinite(hi) && std::isfinite(lo); }
        static IntersectionFast sum(double a, double b) {
            const double s=a+b, v=s-a;
            if (!std::isfinite(s)) return invalid();
            return {s, (a-(s-v))+(b-v)};
        }
        friend IntersectionFast operator-(const IntersectionFast& a) { return {-a.hi,-a.lo}; }
        friend IntersectionFast operator+(const IntersectionFast& a, const IntersectionFast& b) {
            if (!a.finite() || !b.finite()) return invalid();
            const auto s=sum(a.hi,b.hi);
            if (!s.finite()) return invalid();
            const double e=(s.lo+a.lo)+b.lo;
            const auto result=sum(s.hi,e);
            if (!result.finite() || (result.hi != 0. && !std::isnormal(result.hi))) return invalid();
            return result;
        }
        friend IntersectionFast operator-(const IntersectionFast& a, const IntersectionFast& b) { return a+(-b); }
        friend IntersectionFast operator*(const IntersectionFast& a, const IntersectionFast& b) {
            if (!a.finite() || !b.finite()) return invalid();
            const double p=a.hi*b.hi;
            constexpr double floor=std::numeric_limits<double>::min()*18446744073709551616.0;
            if (!std::isfinite(p) || (p == 0. && a.hi != 0. && b.hi != 0.) ||
                (p != 0. && std::abs(p) < floor)) return invalid();
            const double e=std::fma(a.hi,b.hi,-p)+a.hi*b.lo+a.lo*b.hi+a.lo*b.lo;
            return sum(p,e);
        }
        friend IntersectionFast operator/(const IntersectionFast& a, const IntersectionFast& b) {
            if (!a.finite() || !b.finite() || b.hi == 0.) return invalid();
            const double q=a.hi/b.hi;
            if (!std::isfinite(q) || (q == 0. && a.hi != 0.) || (q != 0. && !std::isnormal(q))) return invalid();
            const IntersectionFast remainder=a-b*IntersectionFast(q);
            if (!remainder.finite()) return invalid();
            return sum(q,(remainder.hi+remainder.lo)/b.hi);
        }
        friend bool operator<(const IntersectionFast& a, const IntersectionFast& b) {
            return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
        }
        friend bool operator>(const IntersectionFast& a, const IntersectionFast& b) { return b<a; }
        friend bool operator==(const IntersectionFast& a, const IntersectionFast& b) { return a.hi == b.hi && a.lo == b.lo; }
        friend bool operator<=(const IntersectionFast& a, const IntersectionFast& b) { return a<b || a==b; }
        friend bool operator>=(const IntersectionFast& a, const IntersectionFast& b) { return b<=a; }
    };

    IntersectionFast sqrt(const IntersectionFast& x) {
        if (!x.finite() || x.hi <= 0.) return IntersectionFast::invalid();
        const double q=std::sqrt(x.hi);
        if (!std::isnormal(q)) return IntersectionFast::invalid();
        return IntersectionFast::sum(q,(std::fma(-q,q,x.hi)+x.lo)/(2.*q));
    }

    bool fastIntersectionArithmeticAvailable() {
#if defined(__FAST_MATH__) || defined(_M_FP_FAST) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0) || !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
        return false;
#else
        return std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::radix == 2 &&
               std::fegetround() == FE_TONEAREST;
#endif
    }

    bool finiteIntersectionPoint(const RS_Vector& point) {
        if constexpr (sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559) {
#if defined(__FAST_MATH__) || defined(_M_FP_FAST) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0)
            // A finite-math compiler may assume an ordinary floating-point
            // argument is finite even when its caller passed infinity. Read
            // its representation through volatile bytes before rational input.
            const auto finiteBits = [](double value) {
                std::uint64_t bits=0;
                const volatile unsigned char* src=reinterpret_cast<const volatile unsigned char*>(&value);
                unsigned char* dst=reinterpret_cast<unsigned char*>(&bits);
                for (std::size_t i=0; i<sizeof(bits); ++i) dst[i]=src[i];
                return (bits & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
            };
            return point.valid && finiteBits(point.x) && finiteBits(point.y) && finiteBits(point.z);
#else
            return point.valid && finiteBinary64(point.x) && finiteBinary64(point.y) && finiteBinary64(point.z);
#endif
        }
        return finiteValidPoint(point);
    }

    struct ExactXY {
        IntersectionExact x, y;
        explicit ExactXY(const RS_Vector& p) : x(p.x), y(p.y) {}
        ExactXY(IntersectionExact xValue, IntersectionExact yValue)
            : x(std::move(xValue)), y(std::move(yValue)) {}
        ExactXY operator-(const ExactXY& rhs) const { return {x-rhs.x, y-rhs.y}; }
    };

    IntersectionExact exactCross(const ExactXY& a, const ExactXY& b) {
        return a.x*b.y - a.y*b.x;
    }

    bool lineIntersectionParameterInRange(const IntersectionExact& t) {
        return t >= IntersectionExact(-RS_TOLERANCE) &&
               t <= IntersectionExact(1.+RS_TOLERANCE);
    }

    int exactSign(const IntersectionExact& value) {
        return value > 0 ? 1 : (value < 0 ? -1 : 0);
    }

    // Exact comparison of (-b + radicalSign*sqrt(discriminant))/(2*a)
    // with a rational boundary, without evaluating an approximate root.
    int compareQuadraticRoot(const IntersectionExact& a, const IntersectionExact& b,
                             const IntersectionExact& discriminant, int radicalSign,
                             const IntersectionExact& boundary) {
        const IntersectionExact shifted = -b-2*a*boundary;
        int numerator = 0;
        if (radicalSign == 0 || discriminant == 0) numerator = exactSign(shifted);
        else if (radicalSign > 0) {
            numerator = shifted >= 0 ? 1 : exactSign(discriminant-shifted*shifted);
        } else {
            numerator = shifted <= 0 ? -1 : exactSign(shifted*shifted-discriminant);
        }
        return numerator*exactSign(a);
    }

    // A shared power-of-two grid maps all XY coordinates to small integers.
    // In this bounded domain every difference, cross product and quadratic
    // discriminant below is an exactly represented integer in binary64.
    template<std::size_t N>
    bool smallIntegerGrid(const std::array<const RS_Vector*, N>& points,
                          std::array<std::array<double, 2>, N>& xy) {
        if (!fastIntersectionArithmeticAvailable()) return false;
        double largest = 0.;
        for (const auto* p : points) largest = std::max({largest, std::abs(p->x), std::abs(p->y)});
        if (largest == 0.) return false;
        int exponent = 0;
        std::frexp(largest, &exponent);
        for (std::size_t i = 0; i < N; ++i) {
            xy[i] = {std::scalbn(points[i]->x, 7-exponent), std::scalbn(points[i]->y, 7-exponent)};
            for (int axis=0; axis<2; ++axis) {
                const double value=xy[i][axis];
                const double original=axis == 0 ? points[i]->x : points[i]->y;
                if (!std::isfinite(value) || std::trunc(value) != value ||
                    std::scalbn(value, exponent-7) != original) return false;
            }
        }
        return true;
    }

    bool nearIntersectionLimit(double value) {
        // Roundoff in a computed root/line parameter must not decide whether
        // it is inside the existing parameter-tolerance boundary.
        constexpr double guard = 1.e-12;
        return std::abs(value + RS_TOLERANCE) < guard ||
               std::abs(value - (1. + RS_TOLERANCE)) < guard;
    }

    bool needsIntersectionRefinement(const RS_Vector& point, const RS_Vector& start,
                                     const RS_Vector& control, const RS_Vector& end, int maxGap = 300,
                                     bool knownX = false, bool knownY = false) {
        const auto needs = [maxGap](double result, double a, double b, double c) {
            const double largest=std::max({std::abs(a), std::abs(b), std::abs(c)});
            if (largest == 0.) return false;
            if (!std::isfinite(result) || result == 0.) return true;
            return std::ilogb(largest)-std::ilogb(std::abs(result)) > maxGap;
        };
        return (!knownX && needs(point.x,start.x,control.x,end.x)) ||
               (!knownY && needs(point.y,start.y,control.y,end.y)) ||
               needs(point.z,start.z,control.z,end.z);
    }

    bool fastIntersectionPoint(const RS_Vector& start, const RS_Vector& control,
                               const RS_Vector& end, const IntersectionFast& t,
                               bool quadratic, RS_Vector& point) {
        if (!t.finite()) return false;
        const double values[3][3]{{start.x,control.x,end.x}, {start.y,control.y,end.y}, {start.z,control.z,end.z}};
        double result[3]{};
        const IntersectionFast u=IntersectionFast(1.)-t;
        for (int axis=0; axis<3; ++axis) {
            const double largest=std::max({std::abs(values[axis][0]),std::abs(values[axis][1]),std::abs(values[axis][2])});
            if (largest == 0.) continue;
            int exponent=0;
            std::frexp(largest,&exponent);
            double scaled[3];
            for (int i=0; i<3; ++i) {
                scaled[i]=std::scalbn(values[axis][i],-exponent);
                if (std::scalbn(scaled[i],exponent) != values[axis][i]) return false;
            }
            const IntersectionFast p0(scaled[0]), pc(scaled[1]), p1(scaled[2]);
            const IntersectionFast value=quadratic ? p0*u*u+IntersectionFast(2.)*pc*t*u+p1*t*t
                                                   : p0*u+p1*t;
            if (!value.finite()) return false;
            result[axis]=std::scalbn(value.hi+value.lo,exponent);
            if (!std::isfinite(result[axis]) || (result[axis] != 0. && !std::isnormal(result[axis]))) return false;
        }
        point={result[0],result[1],result[2]};
        return finiteIntersectionPoint(point);
    }

    bool trySmallGridLineQuad(RS_VectorSolutions* result, const RS_Vector& lineStart,
                              const RS_Vector& lineEnd, const RS_Vector& start,
                              const RS_Vector& control, const RS_Vector& end) {
        std::array<std::array<double, 2>, 5> p;
        if (!smallIntegerGrid<5>({&lineStart, &lineEnd, &start, &control, &end}, p)) return false;
        const double lx = p[1][0]-p[0][0], ly = p[1][1]-p[0][1];
        if (lx == 0. && ly == 0.) return true;
        const double ax = p[4][0]-2.*p[3][0]+p[2][0];
        const double ay = p[4][1]-2.*p[3][1]+p[2][1];
        const double a = ax*ly-ay*lx;
        const double b = 2.*((p[3][0]-p[2][0])*ly-(p[3][1]-p[2][1])*lx);
        const double c = (p[2][0]-p[0][0])*ly-(p[2][1]-p[0][1])*lx;
        double roots[2];
        int count = 0;
        if (a == 0.) {
            if (b == 0.) return true;
            roots[count++] = -c/b;
        } else {
            const double discriminant = b*b-4.*a*c;
            if (discriminant < 0.) return true;
            if (discriminant == 0.) roots[count++] = -b/(2.*a);
            else {
                const double q = -.5*(b+std::copysign(std::sqrt(discriminant), b));
                roots[count++] = q/a;
                roots[count++] = c/q;
            }
        }
        RS_Vector staged[2];
        int accepted = 0;
        for (int i = 0; i < count; ++i) {
            double t = roots[i];
            if (!std::isfinite(t) || nearIntersectionLimit(t)) return false;
            if (t <= -RS_TOLERANCE || t >= 1.+RS_TOLERANCE) continue;
            t = std::max(0., std::min(1., t));
            const double u = 1.-t;
            const double x = p[2][0]*u*u+2.*p[3][0]*t*u+p[4][0]*t*t;
            const double y = p[2][1]*u*u+2.*p[3][1]*t*u+p[4][1]*t*t;
            const double along = std::abs(lx) >= std::abs(ly) ? (x-p[0][0])/lx : (y-p[0][1])/ly;
            if (!std::isfinite(along) || nearIntersectionLimit(along)) return false;
            if (along <= -RS_TOLERANCE || along >= 1.+RS_TOLERANCE) continue;
            // Refine the exactly classified integer polynomial before
            // evaluating Cartesian coordinates; a rounded t can lose a small
            // representable intersection under cancellation.
            const IntersectionFast aw(a), bw(b), cw(c);
            IntersectionFast precise;
            if (a == 0.) precise = -cw/bw;
            else if (b*b-4.*a*c == 0.) precise = -bw/(2*aw);
            else {
                const IntersectionFast radical=sqrt(bw*bw-4*aw*cw);
                const IntersectionFast q=-(bw+(bw >= 0 ? radical : -radical))/2;
                precise=i == 0 ? IntersectionFast(q/aw) : IntersectionFast(cw/q);
            }
            if (!precise.finite()) return false;
            if (precise < 0) precise=0;
            if (precise > 1) precise=1;
            if (!fastIntersectionPoint(start, control, end, precise, true, staged[accepted])) return false;
            const bool rootInside = roots[i] >= 0. && roots[i] <= 1.;
            const bool knownX = rootInside && lineStart.x == lineEnd.x;
            const bool knownY = rootInside && lineStart.y == lineEnd.y;
            if (knownX) staged[accepted].x=lineStart.x;
            if (knownY) staged[accepted].y=lineStart.y;
            if (needsIntersectionRefinement(staged[accepted],start,control,end,40,knownX,knownY)) return false;
            ++accepted;
        }
        for (int i = 0; i < accepted; ++i) result->push_back(staged[i]);
        return true;
    }

    template<std::size_t N>
    bool normalizedIntersectionPoints(const std::array<const RS_Vector*, N>& points,
                                      std::array<std::array<double, 2>, N>& xy) {
        if (!fastIntersectionArithmeticAvailable()) return false;
        double largest = 0.;
        for (const auto* p : points) largest = std::max({largest, std::abs(p->x), std::abs(p->y)});
        if (largest == 0.) return false;
        int exponent = 0;
        std::frexp(largest, &exponent);
        for (std::size_t i = 0; i < N; ++i) {
            xy[i] = {std::scalbn(points[i]->x, -exponent), std::scalbn(points[i]->y, -exponent)};
            if (std::scalbn(xy[i][0], exponent) != points[i]->x ||
                std::scalbn(xy[i][1], exponent) != points[i]->y) return false;
        }
        return true;
    }

    struct IntervalXY {
        LC_Interval x, y;
        explicit IntervalXY(const std::array<double, 2>& p)
            : x(LC_Interval::point(p[0])), y(LC_Interval::point(p[1])) {}
        IntervalXY(LC_Interval xValue, LC_Interval yValue) : x(xValue), y(yValue) {}
        IntervalXY operator-(const IntervalXY& rhs) const { return {x-rhs.x, y-rhs.y}; }
    };

    LC_Interval intervalCross(const IntervalXY& a, const IntervalXY& b) {
        return a.x*b.y-a.y*b.x;
    }

    // -1 means certainly outside, 0 means uncertain, and 1 means inside.
    int intervalParameterDisposition(const LC_Interval& t, bool inclusive = false) {
        if (!t.isValid() || !std::isfinite(t.lo()) || !std::isfinite(t.hi())) return 0;
        const double lower = -RS_TOLERANCE, upper = 1.+RS_TOLERANCE;
        if (inclusive) {
            if (t.hi() < lower || t.lo() > upper) return -1;
            if (t.lo() < lower || t.hi() > upper) return 0;
        } else {
            if (t.hi() <= lower || t.lo() >= upper) return -1;
            if (t.lo() <= lower || t.hi() >= upper) return 0;
        }
        return 1;
    }

    bool tryIntervalLineQuad(RS_VectorSolutions* result, const RS_Vector& lineStart,
                             const RS_Vector& lineEnd, const RS_Vector& start,
                             const RS_Vector& control, const RS_Vector& end) {
        std::array<std::array<double, 2>, 5> p;
        if (!normalizedIntersectionPoints<5>({&lineStart, &lineEnd, &start, &control, &end}, p)) return false;
        const IntervalXY l0(p[0]), l1(p[1]), p0(p[2]), pc(p[3]), p1(p[4]);
        const IntervalXY line = l1-l0, first = pc-p0, second = p1-pc;
        const auto two = LC_Interval::point(2.), four = LC_Interval::point(4.);
        const LC_Interval a = intervalCross(second-first, line);
        const LC_Interval b = two*intervalCross(first, line);
        const LC_Interval c = intervalCross(p0-l0, line);
        if (!a.excludesZero() || !b.excludesZero()) return false;
        const LC_Interval discriminant = sqr(b)-four*a*c;
        if (discriminant.isNegative()) return true;
        if (!discriminant.isPositive()) return false;
        const LC_Interval radical = sqrt(discriminant);
        const LC_Interval q = -(b + (b.isPositive() ? radical : -radical))*LC_Interval::point(.5);
        if (!q.excludesZero()) return false;
        const LC_Interval roots[2]{q/a, c/q};
        const bool useX = std::abs(p[1][0]-p[0][0]) >= std::abs(p[1][1]-p[0][1]);
        const LC_Interval direction = useX ? line.x : line.y;
        if (!direction.excludesZero()) return false;
        RS_Vector staged[2];
        int accepted = 0;
        IntersectionFast refined[2];
        bool haveRefined = false;
        for (int i=0; i<2; ++i) {
            const auto& root = roots[i];
            const int disposition = intervalParameterDisposition(root);
            if (disposition == -1) continue;
            if (disposition == 0 || root.width() > 1.e-13) return false;
            const LC_Interval t = LC_Interval::hull(std::max(0., std::min(1., root.lo())),
                                                    std::max(0., std::min(1., root.hi())));
            const LC_Interval u = LC_Interval::point(1.)-t;
            const LC_Interval coordinate = useX ? p0.x*sqr(u)+two*pc.x*t*u+p1.x*sqr(t)
                                                : p0.y*sqr(u)+two*pc.y*t*u+p1.y*sqr(t);
            const LC_Interval along = (coordinate - (useX ? l0.x : l0.y))/direction;
            const int lineDisposition = intervalParameterDisposition(along);
            if (lineDisposition == -1) continue;
            if (lineDisposition == 0) return false;
            if (!haveRefined) {
                // Refine accepted roots with substantially more precision than
                // the certification interval; the interval controls topology,
                // not the accuracy of an arbitrary midpoint used for output.
                const IntersectionFast lx = IntersectionFast(p[1][0])-p[0][0];
                const IntersectionFast ly = IntersectionFast(p[1][1])-p[0][1];
                const IntersectionFast ax = IntersectionFast(p[4][0])-2*IntersectionFast(p[3][0])+p[2][0];
                const IntersectionFast ay = IntersectionFast(p[4][1])-2*IntersectionFast(p[3][1])+p[2][1];
                const IntersectionFast aw = ax*ly-ay*lx;
                const IntersectionFast bw = 2*((IntersectionFast(p[3][0])-p[2][0])*ly-
                                                (IntersectionFast(p[3][1])-p[2][1])*lx);
                const IntersectionFast cw = (IntersectionFast(p[2][0])-p[0][0])*ly-
                                            (IntersectionFast(p[2][1])-p[0][1])*lx;
                const IntersectionFast dw = bw*bw-4*aw*cw;
                if (!aw.finite() || !bw.finite() || !cw.finite() || !dw.finite() || aw == 0 || dw <= 0) return false;
                const IntersectionFast radicalWide = sqrt(dw);
                const IntersectionFast qw = -(bw+(bw >= 0 ? radicalWide : -radicalWide))/2;
                if (!radicalWide.finite() || !qw.finite() || qw == 0) return false;
                refined[0] = qw/aw;
                refined[1] = cw/qw;
                if (!refined[0].finite() || !refined[1].finite()) return false;
                haveRefined = true;
            }
            if (refined[i] < IntersectionFast(root.lo()) || refined[i] > IntersectionFast(root.hi())) return false;
            IntersectionFast parameter = refined[i];
            if (parameter < 0) parameter=0;
            if (parameter > 1) parameter=1;
            if (!fastIntersectionPoint(start, control, end, parameter, true, staged[accepted])) return false;
            const bool rootInside = root.lo() >= 0. && root.hi() <= 1.;
            const bool knownX = rootInside && lineStart.x == lineEnd.x;
            const bool knownY = rootInside && lineStart.y == lineEnd.y;
            if (knownX) staged[accepted].x=lineStart.x;
            if (knownY) staged[accepted].y=lineStart.y;
            if (needsIntersectionRefinement(staged[accepted],start,control,end,40,knownX,knownY)) return false;
            ++accepted;
        }
        for (int i = 0; i < accepted; ++i) result->push_back(staged[i]);
        return true;
    }

    bool trySmallGridLineLine(RS_VectorSolutions* result, const RS_Vector& lineStart,
                              const RS_Vector& lineEnd, const RS_Vector& start, const RS_Vector& end) {
        std::array<std::array<double, 2>, 4> p;
        if (!smallIntegerGrid<4>({&lineStart, &lineEnd, &start, &end}, p)) return false;
        const double lx=p[1][0]-p[0][0], ly=p[1][1]-p[0][1];
        const double rx=p[3][0]-p[2][0], ry=p[3][1]-p[2][1];
        const double dx=p[0][0]-p[2][0], dy=p[0][1]-p[2][1];
        const double determinant=rx*ly-ry*lx;
        if (determinant == 0.) return true;
        double t=(dx*ly-dy*lx)/determinant;
        const double along=(dx*ry-dy*rx)/determinant;
        if (!std::isfinite(t) || !std::isfinite(along) ||
            nearIntersectionLimit(t) || nearIntersectionLimit(along)) return false;
        if (t < -RS_TOLERANCE || t > 1.+RS_TOLERANCE ||
            along < -RS_TOLERANCE || along > 1.+RS_TOLERANCE) return true;
        IntersectionFast precise=(IntersectionFast(dx)*ly-IntersectionFast(dy)*lx)/IntersectionFast(determinant);
        if (!precise.finite()) return false;
        if (precise < 0) precise=0;
        if (precise > 1) precise=1;
        RS_Vector point(false);
        if (!fastIntersectionPoint(start, start, end, precise, false, point)) return false;
        const bool rootInside = t >= 1.e-12 && t <= 1.-1.e-12;
        const bool knownX = rootInside && lineStart.x == lineEnd.x;
        const bool knownY = rootInside && lineStart.y == lineEnd.y;
        if (knownX) point.x=lineStart.x;
        if (knownY) point.y=lineStart.y;
        if (needsIntersectionRefinement(point,start,start,end,40,knownX,knownY)) return false;
        result->push_back(point);
        return true;
    }

    bool tryIntervalLineLine(RS_VectorSolutions* result, const RS_Vector& lineStart,
                             const RS_Vector& lineEnd, const RS_Vector& start, const RS_Vector& end) {
        std::array<std::array<double, 2>, 4> p;
        if (!normalizedIntersectionPoints<4>({&lineStart, &lineEnd, &start, &end}, p)) return false;
        const IntervalXY l0(p[0]), l1(p[1]), p0(p[2]), p1(p[3]);
        const IntervalXY line=l1-l0, curve=p1-p0, delta=l0-p0;
        const LC_Interval determinant=intervalCross(curve, line);
        if (!determinant.excludesZero()) return false;
        const LC_Interval t=intervalCross(delta, line)/determinant;
        const LC_Interval along=intervalCross(delta, curve)/determinant;
        const int tDisposition=intervalParameterDisposition(t, true), lineDisposition=intervalParameterDisposition(along, true);
        if (tDisposition == -1 || lineDisposition == -1) return true;
        if (tDisposition == 0 || lineDisposition == 0 || t.width() > 1.e-13) return false;
        const IntersectionFast lx=IntersectionFast(p[1][0])-p[0][0], ly=IntersectionFast(p[1][1])-p[0][1];
        const IntersectionFast rx=IntersectionFast(p[3][0])-p[2][0], ry=IntersectionFast(p[3][1])-p[2][1];
        const IntersectionFast dx=IntersectionFast(p[0][0])-p[2][0], dy=IntersectionFast(p[0][1])-p[2][1];
        const IntersectionFast det=rx*ly-ry*lx;
        if (!det.finite() || det == 0) return false;
        IntersectionFast parameter=(dx*ly-dy*lx)/det;
        if (!parameter.finite()) return false;
        if (parameter < IntersectionFast(t.lo()) || parameter > IntersectionFast(t.hi())) return false;
        if (parameter < 0) parameter=0;
        if (parameter > 1) parameter=1;
        RS_Vector point(false);
        if (!fastIntersectionPoint(start, start, end, parameter, false, point)) return false;
        const bool rootInside = t.lo() >= 0. && t.hi() <= 1.;
        const bool knownX = rootInside && lineStart.x == lineEnd.x;
        const bool knownY = rootInside && lineStart.y == lineEnd.y;
        if (knownX) point.x=lineStart.x;
        if (knownY) point.y=lineStart.y;
        if (needsIntersectionRefinement(point,start,start,end,40,knownX,knownY)) return false;
        result->push_back(point);
        return true;
    }

    void addLineQuadIntersect(RS_VectorSolutions* pVS, const RS_Vector& vStart, const RS_Vector& vEnd, const RS_Vector& vx1,
                              const RS_Vector& vc1, const RS_Vector& vx2) {
        if (!finiteIntersectionPoint(vStart) || !finiteIntersectionPoint(vEnd) || !finiteIntersectionPoint(vx1) ||
            !finiteIntersectionPoint(vc1) || !finiteIntersectionPoint(vx2)) return;
        if (trySmallGridLineQuad(pVS, vStart, vEnd, vx1, vc1, vx2)) return;
        if (tryIntervalLineQuad(pVS, vStart, vEnd, vx1, vc1, vx2)) return;
        const ExactXY lineStart(vStart), lineEnd(vEnd), start(vx1), control(vc1), end(vx2);
        const ExactXY direction = lineEnd-lineStart;
        if (direction.x == 0 && direction.y == 0) return;
        const ExactXY first = control-start, second = end-control;
        const IntersectionExact a = exactCross(second-first, direction);
        const IntersectionExact b = 2*exactCross(first, direction);
        const IntersectionExact c = exactCross(start-lineStart, direction);
        // A collinear overlap has no isolated roots, as before. Coefficients
        // and the discriminant are exact for the represented double inputs;
        // no absolute drawing-unit threshold or squared world value is used.
        IntersectionWide roots[2];
        int rootSigns[2]{};
        IntersectionExact linearRoot = 0, discriminant = 0;
        int count = 0;
        if (a == 0) {
            if (b == 0) return;
            linearRoot = -c/b;
            roots[count++] = linearRoot.convert_to<IntersectionWide>();
        } else {
            discriminant = b*b-4*a*c;
            if (discriminant < 0) return;
            const IntersectionWide aw = a.convert_to<IntersectionWide>();
            const IntersectionWide bw = b.convert_to<IntersectionWide>();
            if (discriminant == 0) {
                roots[count++] = -bw/(2*aw);
            } else {
                const IntersectionWide radical = sqrt(discriminant.convert_to<IntersectionWide>());
                const IntersectionWide q = -(bw + (bw >= 0 ? radical : -radical))/2;
                rootSigns[0] = b >= 0 ? -1 : 1;
                rootSigns[1] = -rootSigns[0];
                roots[count++] = q/aw;
                roots[count++] = c.convert_to<IntersectionWide>()/q;
            }
        }
        const bool useX = abs(direction.x) >= abs(direction.y);
        const IntersectionExact axis0 = useX ? start.x-lineStart.x : start.y-lineStart.y;
        const IntersectionExact axis1 = 2*(useX ? first.x : first.y);
        const IntersectionExact axis2 = useX ? second.x-first.x : second.y-first.y;
        const IntersectionExact lineAxis = useX ? direction.x : direction.y;
        const IntersectionExact lower(-RS_TOLERANCE), upper(1.+RS_TOLERANCE);
        for (int i = 0; i < count; ++i) {
            const auto compareRoot = [&](const IntersectionExact& boundary) {
                return a == 0 ? exactSign(linearRoot-boundary)
                              : compareQuadraticRoot(a, b, discriminant, rootSigns[i], boundary);
            };
            if (compareRoot(lower) <= 0 || compareRoot(upper) >= 0) continue;
            const int belowZero = compareRoot(0), aboveOne = compareRoot(1);
            const bool clamped = belowZero < 0 || aboveOne > 0;
            IntersectionExact clampedT = belowZero < 0 ? 0 : 1;
            const auto compareAlong = [&](const IntersectionExact& boundary) {
                if (a == 0 || clamped) {
                    const IntersectionExact t = clamped ? clampedT : linearRoot;
                    return exactSign((axis0+axis1*t+axis2*t*t)-boundary*lineAxis)*exactSign(lineAxis);
                }
                // Reduce the quadratic coordinate modulo a*t^2+b*t+c=0;
                // then compare its remaining linear function of the root.
                const IntersectionExact constant = a*axis0-axis2*c-boundary*a*lineAxis;
                const IntersectionExact linear = a*axis1-axis2*b;
                const int numerator = linear == 0 ? exactSign(constant)
                    : compareRoot(-constant/linear)*exactSign(linear);
                return numerator*exactSign(a*lineAxis);
            };
            if (compareAlong(lower) <= 0 || compareAlong(upper) >= 0) continue;
            if (a == 0 || discriminant == 0 || clamped) {
                IntersectionExact exactT = clamped ? clampedT : (a == 0 ? linearRoot : -b/(2*a));
                const IntersectionExact u = 1-exactT;
                const auto coordinateExact = [&](double p0, double pc, double p1) -> double {
                    return (IntersectionExact(p0)*u*u+2*IntersectionExact(pc)*exactT*u+
                            IntersectionExact(p1)*exactT*exactT).convert_to<double>();
                };
                const RS_Vector point{coordinateExact(vx1.x,vc1.x,vx2.x), coordinateExact(vx1.y,vc1.y,vx2.y),
                                      coordinateExact(vx1.z,vc1.z,vx2.z)};
                if (finiteIntersectionPoint(point)) pVS->push_back(point);
                continue;
            }
            IntersectionWide t = roots[i];
            if (belowZero < 0 || t < 0) t = 0;
            if (aboveOne > 0 || t > 1) t = 1;
            const IntersectionWide u = 1-t;
            const auto coordinate = [&](double p0, double pc, double p1) -> IntersectionWide {
                return IntersectionWide(p0)*u*u + 2*IntersectionWide(pc)*t*u + IntersectionWide(p1)*t*t;
            };
            const IntersectionWide px = coordinate(vx1.x, vc1.x, vx2.x);
            const IntersectionWide py = coordinate(vx1.y, vc1.y, vx2.y);
            const IntersectionWide pz = coordinate(vx1.z, vc1.z, vx2.z);
            RS_Vector point{px.convert_to<double>(), py.convert_to<double>(), pz.convert_to<double>()};
            const bool knownX = !clamped && vStart.x == vEnd.x;
            const bool knownY = !clamped && vStart.y == vEnd.y;
            if (knownX) point.x=vStart.x;
            if (knownY) point.y=vStart.y;
            if (needsIntersectionRefinement(point, vx1, vc1, vx2, 300, knownX, knownY)) {
                // A small representable Cartesian coordinate can result from
                // cancellation across the entire binary64 exponent range.
                // Re-evaluate rare severe cases at 800 decimal digits.
                const IntersectionHuge ah=a.convert_to<IntersectionHuge>();
                const IntersectionHuge bh=b.convert_to<IntersectionHuge>();
                const IntersectionHuge ch=c.convert_to<IntersectionHuge>();
                const IntersectionHuge radical=sqrt(discriminant.convert_to<IntersectionHuge>());
                const IntersectionHuge q=-(bh+(bh >= 0 ? radical : -radical))/2;
                IntersectionHuge parameter=i == 0 ? IntersectionHuge(q/ah) : IntersectionHuge(ch/q);
                if (parameter < 0) parameter=0;
                if (parameter > 1) parameter=1;
                const IntersectionHuge v=1-parameter;
                const auto highCoordinate = [&](double p0, double pc, double p1) -> double {
                    return (IntersectionHuge(p0)*v*v+2*IntersectionHuge(pc)*parameter*v+
                            IntersectionHuge(p1)*parameter*parameter).convert_to<double>();
                };
                point={highCoordinate(vx1.x,vc1.x,vx2.x), highCoordinate(vx1.y,vc1.y,vx2.y),
                       highCoordinate(vx1.z,vc1.z,vx2.z)};
                if (knownX) point.x=vStart.x;
                if (knownY) point.y=vStart.y;
            }
            if (finiteIntersectionPoint(point)) pVS->push_back(point);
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

LC_SplinePointsData gddLineOffset(const RS_Vector& vx1, const RS_Vector& vx2, const double distance) {
    LC_SplinePointsData ret(false, false);

    double dDist = (vx2 - vx1).magnitude();

    if (dDist < RS_TOLERANCE) {
        return ret;
    }

    dDist = distance / dDist;

    ret.splinePoints.emplace_back(vx1.x - dDist * (vx2.y - vx1.y), vx1.y + dDist * (vx2.x - vx1.x));
    ret.splinePoints.emplace_back(vx2.x - dDist * (vx2.y - vx1.y), vx2.y + dDist * (vx2.x - vx1.x));
    return ret;
}

bool LC_SplinePoints::offsetCut(const RS_Vector& coord, const double& distance) {
    size_t n = m_data.controlPoints.size();
    if (n < 2) {
        return false;
    }

    double dt;
    int iQuad = getNearestQuad(coord, nullptr, &dt);
    if (iQuad < 0) {
        return false;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);
    RS_Vector vPoint(false), vTan(false);

    // getQuadPoints() returns the number of points it set: 3 for a quadratic, 2
    // for a line segment, which has no control point.
    const int iPts = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);
    if (iPts > 2) {
        vPoint = getQuadAtPoint(vStart, vControl, vEnd, dt);
        vTan = getQuadDirAtPoint(vStart, vControl, vEnd, dt);
    }
    else if (iPts == 2) {
        vPoint = vStart * (1.0 - dt) + vEnd * dt;
        vTan = vEnd - vStart;
    }
    else {
        return false;
    }

    double dDist = distance;
    if ((coord.x - vPoint.x) * vTan.y - (coord.y - vPoint.y) * vTan.x > 0) {
        dDist *= -1.0;
    }

    LC_SplinePointsData spd(m_data.closed, false);

    if (m_data.closed) {
        if (n < 3) {
            return false;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = midpoint(m_data.controlPoints.at(i - 1), m_data.controlPoints.at(i));
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
        }

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            spd = gddLineOffset(vStart, vEnd, dDist);
            bool bRes = spd.splinePoints.size() > 0;
            if (bRes) {
                m_data = spd;
                update();
                m_data.cut = true;
            }
            return bRes;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            vTan = getQuadDir(vStart, vControl, vEnd, 0.0);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vStart.x - dDist * vTan.y, vStart.y + dDist * vTan.x);

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

            vTan = getQuadDir(vStart, vControl, vEnd, 1.0);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vEnd.x - dDist * vTan.y, vEnd.y + dDist * vTan.x);

            m_data = spd;
            update();
            m_data.cut = true;
            return true;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        vTan = getQuadDir(vStart, vControl, vEnd, 0.0);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vStart.x - dDist * vTan.y, vStart.y + dDist * vTan.x);

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
            vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        vPoint = getQuadAtPoint(vStart, vControl, vEnd, 0.5);
        vTan = getQuadDir(vStart, vControl, vEnd, 0.5);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        vTan = getQuadDir(vStart, vControl, vEnd, 1.0);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vEnd.x - dDist * vTan.y, vEnd.y + dDist * vTan.x);
    }
    m_data = spd;
    update();
    m_data.cut = true;
    return true;
}

bool LC_SplinePoints::offsetSpline(const RS_Vector& coord, const double& distance) {
    size_t iPoints = m_data.splinePoints.size();
    size_t n = m_data.controlPoints.size();

    if (iPoints < 2) {
        return false;
    }
    if (n < 2) {
        return false;
    }

    double dt;
    int iQuad = getNearestQuad(coord, nullptr, &dt);
    if (iQuad < 0) {
        return false;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);
    RS_Vector vPoint(false), vTan(false);

    // getQuadPoints() returns the number of points it set: 3 for a quadratic, 2
    // for a line segment, which has no control point.
    const int iPts = getQuadPoints(iQuad, &vStart, &vControl, &vEnd);
    if (iPts > 2) {
        vPoint = getQuadAtPoint(vStart, vControl, vEnd, dt);
        vTan = getQuadDirAtPoint(vStart, vControl, vEnd, dt);
    }
    else if (iPts == 2) {
        vPoint = vStart * (1.0 - dt) + vEnd * dt;
        vTan = vEnd - vStart;
    }
    else {
        return false;
    }

    double dDist = distance;
    if ((coord.x - vPoint.x) * vTan.y - (coord.y - vPoint.y) * vTan.x > 0) {
        dDist *= -1.0;
    }

    LC_SplinePointsData spd(m_data.closed, m_data.cut);

    double dl1, dl2;

    if (m_data.closed) {
        if (n < 3) {
            return false;
        }

        vPoint = m_data.splinePoints.at(0);

        dl1 = (m_data.splinePoints.at(iPoints - 1) - vPoint).magnitude();
        dl2 = (m_data.splinePoints.at(1) - vPoint).magnitude();
        dt = dl1 / (dl1 + dl2);

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        vTan = getQuadDir(vStart, vControl, vEnd, dt);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        for (size_t i = 1; i < n - 1; i++) {
            vPoint = m_data.splinePoints.at(i);

            dl1 = dl2;
            dl2 = (m_data.splinePoints.at(i + 1) - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            vStart = midpoint(m_data.controlPoints.at(i - 1), m_data.controlPoints.at(i));
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vTan = getQuadDir(vStart, vControl, vEnd, dt);

            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
        }

        vPoint = m_data.splinePoints.at(iPoints - 1);
        dl1 = (vPoint - m_data.splinePoints.at(iPoints - 2)).magnitude();
        dl2 = (vPoint - m_data.splinePoints.at(0)).magnitude();
        dt = dl1 / (dl1 + dl2);

        vTan = getQuadDir(vStart, vControl, vEnd, dt);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);

        if (n < 3) {
            spd = gddLineOffset(vStart, vEnd, dDist);
            bool bRes = !spd.splinePoints.empty();
            if (bRes) {
                m_data = spd;
            }
            return bRes;
        }

        vPoint = m_data.splinePoints.at(1);

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            dl1 = (vPoint - vStart).magnitude();
            dl2 = (vEnd - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            vTan = getQuadDir(vStart, vControl, vEnd, 0.0);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vStart.x - dDist * vTan.y, vStart.y + dDist * vTan.x);

            vTan = getQuadDir(vStart, vControl, vEnd, dt);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

            vTan = getQuadDir(vStart, vControl, vEnd, 1.0);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vEnd.x - dDist * vTan.y, vEnd.y + dDist * vTan.x);

            m_data = spd;
            return true;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));

        vTan = getQuadDir(vStart, vControl, vEnd, 0.0);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vStart.x - dDist * vTan.y, vStart.y + dDist * vTan.x);

        dl1 = (vPoint - m_data.splinePoints.at(0)).magnitude();
        dl2 = (m_data.splinePoints.at(2) - vPoint).magnitude();
        dt = dl1 / (dl1 + dl2 / 2.0);

        vTan = getQuadDir(vStart, vControl, vEnd, dt);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        for (size_t i = 2; i < n - 2; i++) {
            vPoint = m_data.splinePoints.at(i);

            dl1 = dl2;
            dl2 = (m_data.splinePoints.at(i + 1) - vPoint).magnitude();
            dt = dl1 / (dl1 + dl2);

            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            vTan = getQuadDir(vStart, vControl, vEnd, dt);
            if (!vTan.valid) {
                return false; // skipping the sample would change the shape silently
            }
            spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);
        }

        vPoint = m_data.splinePoints.at(n - 2);

        dl1 = dl2;
        dl2 = (vPoint - m_data.splinePoints.at(n - 1)).magnitude();
        dt = dl1 / (dl1 + 2.0 * dl2);

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        vTan = getQuadDir(vStart, vControl, vEnd, dt);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vPoint.x - dDist * vTan.y, vPoint.y + dDist * vTan.x);

        vTan = getQuadDir(vStart, vControl, vEnd, 1.0);
        if (!vTan.valid) {
            return false; // skipping the sample would change the shape silently
        }
        spd.splinePoints.emplace_back(vEnd.x - dDist * vTan.y, vEnd.y + dDist * vTan.x);
    }
    m_data = spd;
    return true;
}

bool LC_SplinePoints::offset(const RS_Vector& coord, const double distance) {
    // A same-type offset kept for compatibility; general offsets, which may
    // change type or have several pieces, come from createOffset(). A failure
    // leaves this spline exactly as it was.
    const LC_SplinePointsData saved = m_data;
    const bool done = m_data.cut ? offsetCut(coord, distance) : offsetSpline(coord, distance);
    if (!done) {
        m_data = saved;
        return false;
    }
    if (!m_data.cut) {
        // offsetSpline() keeps only the spline points: rebuild the control points, borders and length
        update();
    }
    return true;
}

std::vector<RS_Entity*> LC_SplinePoints::createOffset(const RS_Vector& coord, const double& distance) const {
    return LC_CurveOffset::createLegacyOffset(*this, coord, distance);
}

std::vector<RS_Entity*> LC_SplinePoints::offsetTwoSides(const double distance) const {
    // Both sides from the offset engine; neither is returned unless both succeed.
    // Direct, not trimmed: the tangent-circle construction needs every centre
    // at the distance along a normal, including those of circles that touch
    // the curve at one point and cross it elsewhere.
    const double magnitude = std::abs(distance);
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(*this, magnitude);
    const LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget();
    LC_CurveOffsetMaterializationResult left = LC_CurveOffset::createEntities(
        *this, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, magnitude), options, budget);
    if (left.status != LC_CurveOffsetStatus::Ok) {
        return {};
    }
    LC_CurveOffsetMaterializationResult right = LC_CurveOffset::createEntities(
        *this, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, magnitude), options, budget);
    if (right.status != LC_CurveOffsetStatus::Ok) {
        return {};
    }
    std::vector<RS_Entity*> result;
    for (auto* side : {&left, &right}) {
        for (std::unique_ptr<RS_Entity>& entity : side->entities) {
            result.push_back(entity.release());
        }
    }
    return result;
}

/**
 * Dumps the spline's m_data to stdout.
 */
std::ostream& operator <<(std::ostream& os, const LC_SplinePoints& l) {
    os << " SplinePoints: " << l.getData() << "\n";
    return os;
}

RS_VectorSolutions getLineLineIntersect(const RS_Vector& vStart, const RS_Vector& vEnd, const RS_Vector& vx1, const RS_Vector& vx2) {
    RS_VectorSolutions result;
    if (!finiteIntersectionPoint(vStart) || !finiteIntersectionPoint(vEnd) || !finiteIntersectionPoint(vx1) || !finiteIntersectionPoint(vx2)) return result;
    if (trySmallGridLineLine(&result, vStart, vEnd, vx1, vx2) ||
        tryIntervalLineLine(&result, vStart, vEnd, vx1, vx2)) return result;
    const ExactXY lineStart(vStart), lineEnd(vEnd), curveStart(vx1), curveEnd(vx2);
    const ExactXY lineDirection = lineEnd-lineStart, curveDirection = curveEnd-curveStart;
    const ExactXY delta = lineStart-curveStart;
    const IntersectionExact determinant = exactCross(curveDirection, lineDirection);
    if (determinant == 0) return result;
    IntersectionExact t = exactCross(delta, lineDirection)/determinant;
    const IntersectionExact along = exactCross(delta, curveDirection)/determinant;
    if (!lineIntersectionParameterInRange(t) || !lineIntersectionParameterInRange(along)) return result;
    if (t < 0) t=0;
    if (t > 1) t=1;
    const auto coordinate = [&](double p0, double p1) -> double {
        return (IntersectionExact(p0)+t*(IntersectionExact(p1)-IntersectionExact(p0))).convert_to<double>();
    };
    const RS_Vector point{coordinate(vx1.x, vx2.x), coordinate(vx1.y, vx2.y), coordinate(vx1.z, vx2.z)};
    if (finiteIntersectionPoint(point)) result.push_back(point);
    return result;
}

RS_VectorSolutions LC_SplinePoints::getLineIntersect(const RS_Vector& x1, const RS_Vector& x2) const {
    RS_VectorSolutions ret;

    size_t n = m_data.controlPoints.size();
    if (n < 2) {
        return ret;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);

    if (m_data.closed) {
        if (n < 3) {
            return ret;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
        if (n < 3) {
            return getLineLineIntersect(x1, x2, vStart, vEnd);
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);
            return ret;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));
        addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        addLineQuadIntersect(&ret, x1, x2, vStart, vControl, vEnd);
    }

    return ret;
}

void addQuadQuadIntersect(RS_VectorSolutions* pVS, const RS_Vector& vStart, const RS_Vector& vControl, const RS_Vector& vEnd,
                          const RS_Vector& vx1, const RS_Vector& vc1, const RS_Vector& vx2) {
    //avoid intersection if there's no intersection between lines
    //TODO, avoid O(N^2) complexity
    //tangential direction along (start, control, end)
    const std::array<RS_Line, 2> lines0{{{vStart, vControl}, {vEnd, vControl}}};

    //tangential direction along (start, control, end)
    const std::array<RS_Line, 2> lines1{{{vx1, vc1}, {vx2, vc1}}};

    //if lines0, lines1 do not overlap, there's no intersection
    bool overlap = false;
    for (const auto& l0 : lines0) {
        for (const auto& l1 : lines1) {
            if (RS_Information::getIntersection(&l0, &l1, true).size()) {
                overlap = true;
                break;
            }
        }
        if (overlap) {
            break;
        }
    }
    if (!overlap) {
        //if there's no overlap, return now
        return;
    }

    const RS_Vector va0 = vStart;
    const RS_Vector va1 = (vControl - vStart) * 2.0;
    const RS_Vector va2 = vEnd - vControl * 2.0 + vStart;

    const RS_Vector vb0 = vx1;
    const RS_Vector vb1 = (vc1 - vx1) * 2.0;
    const RS_Vector vb2 = vx2 - vc1 * 2.0 + vx1;

    std::vector<double> a1(0, 0.), b1(0, 0.);
    a1.push_back(va2.x);
    b1.push_back(va2.y);
    a1.push_back(0.0);
    b1.push_back(0.0);
    a1.push_back(-vb2.x);
    b1.push_back(-vb2.y);
    a1.push_back(va1.x);
    b1.push_back(va1.y);
    a1.push_back(-vb1.x);
    b1.push_back(-vb1.y);
    a1.push_back(va0.x - vb0.x);
    b1.push_back(va0.y - vb0.y);

    std::vector<std::vector<double>> m(0);
    m.push_back(a1);
    m.push_back(b1);

    const RS_VectorSolutions& pvRes = RS_Math::simultaneousQuadraticSolverFull(m);

    for (RS_Vector vSol : pvRes) {
        if (vSol.x > -RS_TOLERANCE && vSol.x < 1.0 + RS_TOLERANCE && vSol.y > -RS_TOLERANCE && vSol.y < 1.0 + RS_TOLERANCE) {
            if (vSol.x < 0.0) {
                vSol.x = 0.0;
            }
            if (vSol.x > 1.0) {
                vSol.x = 1.0;
            }
            pVS->push_back(getQuadPoint(vStart, vControl, vEnd, vSol.x));
        }
    }
}

void LC_SplinePoints::addQuadIntersect(RS_VectorSolutions* sol, const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2) const {
    size_t n = m_data.controlPoints.size();
    if (n < 2) {
        return;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);

    if (m_data.closed) {
        if (n < 3) {
            return;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
        if (n < 3) {
            addLineQuadIntersect(sol, vStart, vEnd, x1, c1, x2);
            return;
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);
            return;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));
        addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        addQuadQuadIntersect(sol, vStart, vControl, vEnd, x1, c1, x2);
    }
}

RS_VectorSolutions LC_SplinePoints::getSplinePointsIntersect(LC_SplinePoints* l1) const {
    RS_VectorSolutions ret;

    size_t n = m_data.controlPoints.size();
    if (n < 2) {
        return ret;
    }

    RS_Vector vStart(false), vEnd(false), vControl(false);

    if (m_data.closed) {
        if (n < 3) {
            return ret;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        l1->addQuadIntersect(&ret, vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            l1->addQuadIntersect(&ret, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        l1->addQuadIntersect(&ret, vStart, vControl, vEnd);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
        if (n < 3) {
            return l1->getLineIntersect(vStart, vEnd);
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            l1->addQuadIntersect(&ret, vStart, vControl, vEnd);
            return ret;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));
        l1->addQuadIntersect(&ret, vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            l1->addQuadIntersect(&ret, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        l1->addQuadIntersect(&ret, vStart, vControl, vEnd);
    }

    return ret;
}

RS_VectorSolutions getQuadraticLineIntersect(const std::vector<double>& dQuadCoefs, const RS_Vector& vx1, const RS_Vector& vx2) {
    RS_VectorSolutions ret;
    if (dQuadCoefs.size() < 3) {
        return ret;
    }

    const RS_Vector x1 = vx2 - vx1;

    double a0 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;

    if (dQuadCoefs.size() > 3) {
        a2 = dQuadCoefs[0] * x1.x * x1.x + dQuadCoefs[1] * x1.x * x1.y + dQuadCoefs[2] * x1.y * x1.y;
        a1 = 2.0 * (dQuadCoefs[0] * x1.x * vx1.x + dQuadCoefs[2] * x1.y * vx1.y) + dQuadCoefs[1] * (x1.x * vx1.y + x1.y * vx1.x) +
            dQuadCoefs[3] * x1.x + dQuadCoefs[4] * x1.y;
        a0 = dQuadCoefs[0] * vx1.x * vx1.x + dQuadCoefs[1] * vx1.x * vx1.y + dQuadCoefs[2] * vx1.y * vx1.y + dQuadCoefs[3] * vx1.x +
            dQuadCoefs[4] * vx1.y + dQuadCoefs[5];
    }
    else {
        a1 = dQuadCoefs[0] * x1.x + dQuadCoefs[1] * x1.y;
        a0 = dQuadCoefs[0] * vx1.x + dQuadCoefs[1] * vx1.y + dQuadCoefs[2];
    }

    std::vector<double> dSol(0, 0.);

    if (std::abs(a2) > RS_TOLERANCE) {
        std::vector<double> dCoefs(2, 0.);
        dCoefs.push_back(a1 / a2);
        dCoefs.push_back(a0 / a2);
        dSol = RS_Math::quadraticSolver(dCoefs);
    }
    else if (std::abs(a1) > RS_TOLERANCE) {
        dSol.push_back(-a0 / a1);
    }

    for (double& d : dSol) {
        if (d > -RS_TOLERANCE && d < 1.0 + RS_TOLERANCE) {
            d = qBound(0.0, d, 1.0);
            ret.push_back(vx1 * (1.0 - d) + vx2 * d);
        }
    }

    return ret;
}

void addQuadraticQuadIntersect(RS_VectorSolutions* pVS, const std::vector<double>& dQuadCoefs, const RS_Vector& vx1, const RS_Vector& vc1,
                               const RS_Vector& vx2) {
    if (dQuadCoefs.size() < 3) {
        return;
    }

    const RS_Vector x1 = vx2 - vc1 * 2.0 + vx1;
    const RS_Vector x2 = vc1 - vx1;

    double a0 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;
    double a4 = 0.0;

    if (dQuadCoefs.size() > 3) {
        a4 = dQuadCoefs[0] * x1.x * x1.x + dQuadCoefs[1] * x1.x * x1.y + dQuadCoefs[2] * x1.y * x1.y;
        a3 = 4.0 * dQuadCoefs[0] * x1.x * x2.x + 2.0 * dQuadCoefs[1] * (x1.x * x2.y + x1.y * x2.x) + 4.0 * dQuadCoefs[2] * x1.y * x2.y;
        a2 = dQuadCoefs[0] * (2.0 * x1.x * vx1.x + 4.0 * x2.x * x2.x) + dQuadCoefs[1] * (x1.x * vx1.y + x1.y * vx1.x + 4.0 * x2.x * x2.y) +
            dQuadCoefs[2] * (2.0 * x1.y * vx1.y + 4.0 * x2.y * x2.y) + dQuadCoefs[3] * x1.x + dQuadCoefs[4] * x1.y;
        a1 = 4.0 * (dQuadCoefs[0] * x2.x * vx1.x + dQuadCoefs[2] * x2.y * vx1.y) + 2.0 * (dQuadCoefs[1] * (x2.x * vx1.y + x2.y * vx1.x) +
            dQuadCoefs[3] * x2.x + dQuadCoefs[4] * x2.y);
        a0 = dQuadCoefs[0] * vx1.x * vx1.x + dQuadCoefs[1] * vx1.x * vx1.y + dQuadCoefs[2] * vx1.y * vx1.y + dQuadCoefs[3] * vx1.x +
            dQuadCoefs[4] * vx1.y + dQuadCoefs[5];
    }
    else {
        a2 = dQuadCoefs[0] * x1.x + dQuadCoefs[1] * x1.y;
        a1 = 2.0 * (dQuadCoefs[0] * x2.x + dQuadCoefs[1] * x2.y);
        a0 = dQuadCoefs[0] * vx1.x + dQuadCoefs[1] * vx1.y + dQuadCoefs[2];
    }

    std::vector<double> dSol(0, 0.);
    std::vector<double> dCoefs(0, 0.);

    if (std::abs(a4) > RS_TOLERANCE) {
        dCoefs.push_back(a3 / a4);
        dCoefs.push_back(a2 / a4);
        dCoefs.push_back(a1 / a4);
        dCoefs.push_back(a0 / a4);
        dSol = RS_Math::quarticSolver(dCoefs);
    }
    else if (std::abs(a3) > RS_TOLERANCE) {
        dCoefs.push_back(a2 / a3);
        dCoefs.push_back(a1 / a3);
        dCoefs.push_back(a0 / a3);
        dSol = RS_Math::cubicSolver(dCoefs);
    }
    else if (std::abs(a2) > RS_TOLERANCE) {
        dCoefs.push_back(a1 / a2);
        dCoefs.push_back(a0 / a2);
        dSol = RS_Math::quadraticSolver(dCoefs);
    }
    else if (std::abs(a1) > RS_TOLERANCE) {
        dSol.push_back(-a0 / a1);
    }

    for (double& d : dSol) {
        if (d > -RS_TOLERANCE && d < 1.0 + RS_TOLERANCE) {
            if (d < 0.0) {
                d = 0.0;
            }
            if (d > 1.0) {
                d = 1.0;
            }
            pVS->push_back(getQuadAtPoint(vx1, vc1, vx2, d));
        }
    }
}

// Two-control-point splines are finite straight segments. Form the conic
// equation in the entity's own local geometry rather than using translated
// world-space implicit coefficients, which can lose the radius by cancellation.
static RS_VectorSolutions getLocalConicSegmentIntersect(const RS_Entity& entity,
                                                         const RS_Vector& start,
                                                         const RS_Vector& end) {
    RS_VectorSolutions result;
    const RS_Vector center = entity.getCenter();
    if (!finiteIntersectionPoint(start) || !finiteIntersectionPoint(end) ||
        !finiteIntersectionPoint(center)) return result;
    const IntersectionExact x = IntersectionExact(start.x)-IntersectionExact(center.x);
    const IntersectionExact y = IntersectionExact(start.y)-IntersectionExact(center.y);
    const IntersectionExact dx = IntersectionExact(end.x)-IntersectionExact(start.x);
    const IntersectionExact dy = IntersectionExact(end.y)-IntersectionExact(start.y);
    IntersectionExact a=0, b=0, c=0;
    if (entity.rtti() == RS2::EntityCircle) {
        const double radius = entity.getRadius();
        if (!finiteIntersectionPoint(RS_Vector{radius,0}) || radius <= 0.) return result;
        const IntersectionExact r(radius);
        a=dx*dx+dy*dy;
        b=2*(x*dx+y*dy);
        c=x*x+y*y-r*r;
    } else if (entity.rtti() == RS2::EntityEllipse) {
        const auto* ellipse=dynamic_cast<const RS_Ellipse*>(&entity);
        if (!ellipse || !finiteIntersectionPoint(ellipse->getMajorP()) ||
            !finiteIntersectionPoint(RS_Vector{ellipse->getRatio(),ellipse->getAngle1(),ellipse->getAngle2()}) ||
            ellipse->getRatio() <= 0.) return result;
        IntersectionExact mx(ellipse->getMajorP().x), my(ellipse->getMajorP().y);
        const IntersectionExact mz(ellipse->getMajorP().z), ratio(ellipse->getRatio());
        IntersectionExact direction2=mx*mx+my*my;
        const IntersectionExact major2=direction2+mz*mz, ratio2=ratio*ratio;
        if (major2 == 0 || ratio2 == 0) return result;
        if (direction2 == 0) { mx=1; my=0; direction2=1; }
        const IntersectionExact u=x*mx+y*my, du=dx*mx+dy*my;
        const IntersectionExact v=x*my-y*mx, dv=dx*my-dy*mx;
        a=ratio2*du*du+dv*dv;
        b=2*(ratio2*u*du+v*dv);
        c=ratio2*u*u+v*v-ratio2*direction2*major2;
    } else {
        return result;
    }
    if (a == 0) return result;
    const IntersectionExact discriminant=b*b-4*a*c;
    if (discriminant < 0) return result;
    const IntersectionExact lower(-RS_TOLERANCE), upper(1.+RS_TOLERANCE);
    const int count=discriminant == 0 ? 1 : 2;
    const int firstSign=b >= 0 ? -1 : 1;
    IntersectionWide roots[2];
    if (count == 2) {
        const IntersectionWide aw=a.convert_to<IntersectionWide>();
        const IntersectionWide bw=b.convert_to<IntersectionWide>();
        const IntersectionWide radical=sqrt(discriminant.convert_to<IntersectionWide>());
        const IntersectionWide q=-(bw+(bw >= 0 ? radical : -radical))/2;
        roots[0]=q/aw;
        roots[1]=c.convert_to<IntersectionWide>()/q;
    }
    for (int i=0; i<count; ++i) {
        const int radicalSign=count == 1 ? 0 : (i == 0 ? firstSign : -firstSign);
        const auto compare=[&](const IntersectionExact& boundary) {
            return compareQuadraticRoot(a,b,discriminant,radicalSign,boundary);
        };
        if (compare(lower) <= 0 || compare(upper) >= 0) continue;
        const int belowZero=compare(0), aboveOne=compare(1);
        const bool clamped=belowZero < 0 || aboveOne > 0;
        if (count == 1 || clamped) {
            IntersectionExact t=clamped ? IntersectionExact(belowZero < 0 ? 0 : 1)
                                        : IntersectionExact(-b/(2*a));
            const auto coordinate=[&](double p0,double p1) -> double {
                return (IntersectionExact(p0)+t*(IntersectionExact(p1)-IntersectionExact(p0))).convert_to<double>();
            };
            const RS_Vector point{coordinate(start.x,end.x),coordinate(start.y,end.y),coordinate(start.z,end.z)};
            if (finiteIntersectionPoint(point)) result.push_back(point);
            continue;
        }
        IntersectionWide t=roots[i];
        if (t < 0) t=0;
        if (t > 1) t=1;
        const auto coordinate=[&](double p0,double p1) -> double {
            return (IntersectionWide(p0)+t*(IntersectionWide(p1)-IntersectionWide(p0))).convert_to<double>();
        };
        RS_Vector point{coordinate(start.x,end.x),coordinate(start.y,end.y),coordinate(start.z,end.z)};
        if (needsIntersectionRefinement(point,start,start,end)) {
            const IntersectionHuge ah=a.convert_to<IntersectionHuge>(), bh=b.convert_to<IntersectionHuge>();
            const IntersectionHuge ch=c.convert_to<IntersectionHuge>();
            const IntersectionHuge radical=sqrt(discriminant.convert_to<IntersectionHuge>());
            const IntersectionHuge q=-(bh+(bh >= 0 ? radical : -radical))/2;
            IntersectionHuge precise=i == 0 ? IntersectionHuge(q/ah) : IntersectionHuge(ch/q);
            if (precise < 0) precise=0;
            if (precise > 1) precise=1;
            const auto coordinateHuge=[&](double p0,double p1) -> double {
                return (IntersectionHuge(p0)+precise*(IntersectionHuge(p1)-IntersectionHuge(p0))).convert_to<double>();
            };
            point={coordinateHuge(start.x,end.x),coordinateHuge(start.y,end.y),coordinateHuge(start.z,end.z)};
        }
        if (finiteIntersectionPoint(point)) result.push_back(point);
    }
    return result;
}

RS_VectorSolutions LC_SplinePoints::getQuadraticIntersect(const RS_Entity* e1) const {
    RS_VectorSolutions ret;

    size_t n = m_data.controlPoints.size();
    if (n < 2 || e1 == nullptr) {
        return ret;
    }
    // Only built-in full conics have the contract assumed by this solver;
    // subclasses may override getQuadratic(), and bounded arc filtering needs
    // a certified angular-side decision before those types can be admitted.
    const bool fullCircle=typeid(*e1) == typeid(RS_Circle);
    const auto* ellipse=typeid(*e1) == typeid(RS_Ellipse) ? static_cast<const RS_Ellipse*>(e1) : nullptr;
    const bool fullEllipse=ellipse && !ellipse->isEllipticArc();
    if (!m_data.closed && n == 2 && (fullCircle || fullEllipse)) {
        return getLocalConicSegmentIntersect(*e1, m_data.controlPoints[0], m_data.controlPoints[1]);
    }

    LC_Quadratic lcQuad = e1->getQuadratic();
    std::vector<double> dQuadCoefs = lcQuad.getCoefficients();

    RS_Vector vStart(false), vEnd(false), vControl(false);

    if (m_data.closed) {
        if (n < 3) {
            return ret;
        }

        vStart = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));
        vControl = m_data.controlPoints.at(0);
        vEnd = midpoint(m_data.controlPoints.at(0), m_data.controlPoints.at(1));

        addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);

        for (size_t i = 1; i < n - 1; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 1);
        vEnd = midpoint(m_data.controlPoints.at(n - 1), m_data.controlPoints.at(0));

        addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
    }
    else {
        vStart = m_data.controlPoints.at(0);
        vEnd = m_data.controlPoints.at(1);
        if (n < 3) {
            return getQuadraticLineIntersect(dQuadCoefs, vStart, vEnd);
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
            return ret;
        }

        vEnd = midpoint(m_data.controlPoints.at(1), m_data.controlPoints.at(2));
        addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);

        for (size_t i = 2; i < n - 2; i++) {
            vStart = vEnd;
            vControl = m_data.controlPoints.at(i);
            vEnd = midpoint(m_data.controlPoints.at(i), m_data.controlPoints.at(i + 1));

            addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
        }

        vStart = vEnd;
        vControl = m_data.controlPoints.at(n - 2);
        vEnd = m_data.controlPoints.at(n - 1);

        addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
    }

    return ret;
}

RS_VectorSolutions LC_SplinePoints::getIntersection(const RS_Entity* e1, const RS_Entity* e2) {
    if (e1 == nullptr || e2 == nullptr) return {};
    if (e2 == nullptr || (e1 != nullptr && e1->rtti() != RS2::EntitySplinePoints)) {
        std::swap(e1, e2);
    }
    if (e1 == nullptr || e1->rtti() != RS2::EntitySplinePoints) {
        return {};
    }

    const auto spline = static_cast<LC_SplinePoints*>(const_cast<RS_Entity*>(e1));

    switch (e2->rtti()) {
        case RS2::EntityLine:
            return {spline->getLineIntersect(e2->getStartpoint(), e2->getEndpoint())};
        case RS2::EntitySplinePoints:
            return {spline->getSplinePointsIntersect(static_cast<LC_SplinePoints*>(const_cast<RS_Entity*>(e2)))};
        default:
            return {spline->getQuadraticIntersect(e2)};
    }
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
