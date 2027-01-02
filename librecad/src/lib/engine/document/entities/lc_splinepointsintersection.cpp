/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Intersections of an LC_SplinePoints with lines, quadratic pieces, other splines and conics.

#include "lc_splinepointsdetail.h"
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
#include "lc_interval.h"
#include "lc_quadratic.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_information.h"
#include "rs_entitycontainer.h"
#include "rs_line.h"
#include "rs_spline.h"
#include "rs_math.h"
#include "lc_splinemidpoint.h"

using namespace LC_SplinePointsDetail;

namespace {

    using LC_SplineMidpoint::midpoint;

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

} // namespace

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
    // Degree follows the coefficient scale. An absolute cutoff treats a small
    // but nonzero quadratic as a constant and drops both chord roots.
    const double polyScale = std::max({std::abs(a0), std::abs(a1), std::abs(a2)});
    const auto leading = [polyScale](double coefficient) {
        return polyScale > 0.0 && std::isfinite(polyScale)
            && std::abs(coefficient) > RS_TOLERANCE * polyScale;
    };

    if (leading(a2)) {
        // quadraticSolver accepts only the monic pair. A size-2 fill followed
        // by push_back makes a four-element vector and drops every root.
        const std::vector<double> dCoefs{a1 / a2, a0 / a2};
        dSol = RS_Math::quadraticSolver(dCoefs);
    }
    else if (leading(a1)) {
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
    const double polyScale = std::max({std::abs(a0), std::abs(a1), std::abs(a2), std::abs(a3), std::abs(a4)});
    const auto leading = [polyScale](double coefficient) {
        return polyScale > 0.0 && std::isfinite(polyScale)
            && std::abs(coefficient) > RS_TOLERANCE * polyScale;
    };

    if (leading(a4)) {
        dCoefs.push_back(a3 / a4);
        dCoefs.push_back(a2 / a4);
        dCoefs.push_back(a1 / a4);
        dCoefs.push_back(a0 / a4);
        dSol = RS_Math::quarticSolver(dCoefs);
    }
    else if (leading(a3)) {
        dCoefs.push_back(a2 / a3);
        dCoefs.push_back(a1 / a3);
        dCoefs.push_back(a0 / a3);
        dSol = RS_Math::cubicSolver(dCoefs);
    }
    else if (leading(a2)) {
        dCoefs.push_back(a1 / a2);
        dCoefs.push_back(a0 / a2);
        dSol = RS_Math::quadraticSolver(dCoefs);
    }
    else if (leading(a1)) {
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
    if (entity.rtti() == RS2::EntityCircle || entity.rtti() == RS2::EntityArc) {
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

static double boundedTolerance(const RS_Entity& entity) {
    const double radius = entity.getRadius();
    if (!(radius > 0) || !std::isfinite(radius)) {
        return 0;
    }
    // Distance tolerance. A default absolute tolerance would cover a tiny
    // arc entirely, so scale it with the radius.
    return radius < 1.0 ? 1e-6 * radius : 1e-7 * radius;
}

static bool onBoundedConic(const RS_Entity& entity, const RS_Vector& point) {
    if (entity.rtti() == RS2::EntityArc) {
        const double tolerance = boundedTolerance(entity);
        return tolerance > 0 && entity.isPointOnEntity(point, tolerance);
    }
    const auto* ellipse = entity.rtti() == RS2::EntityEllipse
        ? static_cast<const RS_Ellipse*>(&entity) : nullptr;
    if (ellipse == nullptr || !ellipse->isEllipticArc()) {
        return true;
    }
    // Ellipse membership is a unitless residual. An absolute residual, and the
    // default point-on-entity tolerance, cover a tiny elliptic arc entirely.
    const double major = ellipse->getMajorRadius();
    const double ratio = ellipse->getRatio();
    if (!(major > 0) || !(ratio > 0) || !std::isfinite(major) || !std::isfinite(ratio)) {
        return false;
    }
    const RS_Vector local = (point - ellipse->getCenter()).rotate(-ellipse->getAngle());
    const double angle = std::atan2(local.y / ratio, local.x);
    if (RS_Math::isAngleBetween(angle, ellipse->getAngle1(), ellipse->getAngle2(), ellipse->isReversed())) {
        return true;
    }
    const double slack = major < 1.0 ? 1e-6 * major : 1e-7 * major;
    return point.distanceTo(ellipse->getStartpoint()) <= slack
        || point.distanceTo(ellipse->getEndpoint()) <= slack;
}

static bool isFiniteOpenConic(const RS_Entity& entity) {
    return entity.rtti() == RS2::EntityParabola || entity.rtti() == RS2::EntityHyperbola;
}

static bool isBoundedConic(const RS_Entity& entity) {
    if (entity.rtti() == RS2::EntityArc) {
        return true;
    }
    const auto* ellipse = entity.rtti() == RS2::EntityEllipse
        ? static_cast<const RS_Ellipse*>(&entity) : nullptr;
    return ellipse != nullptr && ellipse->isEllipticArc();
}

static double finiteCurveTolerance(const RS_Entity& entity) {
    if (isBoundedConic(entity) && entity.rtti() == RS2::EntityArc) {
        return boundedTolerance(entity);
    }
    const RS_Vector size = entity.getSize();
    const double span = std::hypot(size.x, size.y);
    if (!(span > 0) || !std::isfinite(span)) {
        return 0;
    }
    // Distance tolerance scaled to the finite curve. The default absolute
    // tolerance covers a tiny parabola or hyperbola entirely.
    return span < 1.0 ? 1e-6 * span : 1e-7 * span;
}

static bool onFiniteCurve(const RS_Entity& entity, const RS_Vector& point) {
    if (isBoundedConic(entity)) {
        return onBoundedConic(entity, point);
    }
    if (!isFiniteOpenConic(entity)) {
        return true;
    }
    const double tolerance = finiteCurveTolerance(entity);
    return tolerance > 0 && entity.isPointOnEntity(point, tolerance);
}

static RS_VectorSolutions keepBoundedHits(const RS_Entity& entity, const RS_VectorSolutions& hits) {
    if (!isBoundedConic(entity) && !isFiniteOpenConic(entity)) {
        return hits;
    }
    RS_VectorSolutions kept;
    for (const RS_Vector& hit : hits) {
        if (!hit.valid || !onFiniteCurve(entity, hit)) {
            continue;
        }
        bool duplicate = false;
        for (const RS_Vector& existing : kept) {
            double merge = 1e-9;
            if (entity.rtti() == RS2::EntityArc || isFiniteOpenConic(entity)) {
                merge = finiteCurveTolerance(entity);
            } else if (entity.rtti() == RS2::EntityEllipse) {
                const double major = entity.getRadius();
                if (major > 0 && std::isfinite(major) && major < 1.0) {
                    merge = 1e-9 * major;
                }
            }
            if (merge > 0 && existing.distanceTo(hit) <= merge) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            kept.push_back(hit);
        }
    }
    return kept;
}

RS_VectorSolutions LC_SplinePoints::getQuadraticIntersect(const RS_Entity* e1) const {
    RS_VectorSolutions ret;

    size_t n = m_data.controlPoints.size();
    if (n < 2 || e1 == nullptr) {
        return ret;
    }
    // Built-in full conics and bounded arcs use the local segment solver.
    // Subclasses may override getQuadratic(), so those stay on that definition.
    const bool fullCircle=typeid(*e1) == typeid(RS_Circle);
    const bool arc=e1->rtti() == RS2::EntityArc;
    const auto* ellipse=typeid(*e1) == typeid(RS_Ellipse) ? static_cast<const RS_Ellipse*>(e1) : nullptr;
    const bool fullEllipse=ellipse && !ellipse->isEllipticArc();
    const bool ellipticArc=ellipse && ellipse->isEllipticArc();
    if (!m_data.closed && n == 2 && (fullCircle || fullEllipse || arc || ellipticArc)) {
        return keepBoundedHits(*e1, getLocalConicSegmentIntersect(*e1, m_data.controlPoints[0], m_data.controlPoints[1]));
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
            return keepBoundedHits(*e1, getQuadraticLineIntersect(dQuadCoefs, vStart, vEnd));
        }

        vControl = vEnd;
        vEnd = m_data.controlPoints.at(2);
        if (n < 4) {
            addQuadraticQuadIntersect(&ret, dQuadCoefs, vStart, vControl, vEnd);
            return keepBoundedHits(*e1, ret);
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

    return keepBoundedHits(*e1, ret);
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
        case RS2::EntitySpline:
            // An RS_Spline is a container, so getQuadratic() does not describe
            // the curve. Use the spline solver, which already intersects the
            // spline-points segments.
            return static_cast<const RS_Spline*>(e2)->getIntersection(spline);
        case RS2::EntityPolyline: {
            // A polyline is a container. Intersect each child and keep the
            // distinct hits.
            RS_VectorSolutions hits;
            const auto* polyline = static_cast<const RS_EntityContainer*>(e2);
            for (const RS_Entity* child : *polyline) {
                if (child == nullptr) {
                    continue;
                }
                for (const RS_Vector& hit : getIntersection(spline, child)) {
                    if (!hit.valid) {
                        continue;
                    }
                    bool duplicate = false;
                    for (const RS_Vector& kept : hits) {
                        if (kept.distanceTo(hit) <= 1e-8) {
                            duplicate = true;
                            break;
                        }
                    }
                    if (!duplicate) {
                        hits.push_back(hit);
                    }
                }
            }
            return hits;
        }
        default:
            return {spline->getQuadraticIntersect(e2)};
    }
}
