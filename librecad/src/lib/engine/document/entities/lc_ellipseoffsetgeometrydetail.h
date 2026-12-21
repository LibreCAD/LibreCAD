/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_ELLIPSEOFFSETGEOMETRYDETAIL_H
#define LC_ELLIPSEOFFSETGEOMETRYDETAIL_H

// Helpers the lc_ellipseoffset*.cpp files share; not an interface for other code.

#include "lc_ellipseoffsetgeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#include <boost/multiprecision/cpp_int.hpp>

namespace LC_EllipseOffsetGeometry::detail {

inline constexpr double turn = 2.0 * M_PI;
inline constexpr double fullTurnAllowance = 1e-12 * turn;

struct Frame {
    RS_Vector major;
    RS_Vector minor;
    RS_Vector unitMajor;
    RS_Vector unitMinor;
    double a = 0.0;
    double b = 0.0;
};

inline std::optional<Frame> frame(const RS_EllipseData& basis, const bool normalized = true) {
    using LC_EllipseOffsetGeometry::isFinite2D;
    if (!isFinite2D(basis.center) || !isFinite2D(basis.majorP) ||
        !std::isfinite(basis.ratio) || !(basis.ratio > 0.0) || (normalized && basis.ratio > 1.0)) {
        return std::nullopt;
    }
    Frame f;
    f.major = basis.majorP;
    f.a = std::hypot(f.major.x, f.major.y);
    f.b = f.a * basis.ratio;
    f.minor = RS_Vector{-f.major.y * basis.ratio, f.major.x * basis.ratio};
    if (!std::isfinite(f.a) || !(f.a > 0.0) || !std::isfinite(f.b) || !(f.b > 0.0) ||
        !isFinite2D(f.minor)) {
        return std::nullopt;
    }
    // RS_Vector's scalar division deliberately does nothing below RS_TOLERANCE.
    f.unitMajor = RS_Vector{f.major.x / f.a, f.major.y / f.a};
    f.unitMinor = RS_Vector{-f.unitMajor.y, f.unitMajor.x};
    return f;
}

inline bool finiteInterval(const LC_Interval& value) {
    return value.isValid() && std::isfinite(value.lo()) && std::isfinite(value.hi());
}

inline bool finiteBounds(const LC_CurveJetBounds& bounds) {
    return finiteInterval(bounds.x) && finiteInterval(bounds.y) && finiteInterval(bounds.dx) &&
           finiteInterval(bounds.dy) && finiteInterval(bounds.ddx) && finiteInterval(bounds.ddy);
}

/** Binary rescaling is exact unless the result is subnormal; enclose that rounding too. */
inline LC_Interval scaled(const LC_Interval& value, const int exponent) {
    if (!finiteInterval(value)) {
        return {};
    }
    const auto endpoint = [exponent](const double input, const double toward) {
        const double result = std::scalbn(input, exponent);
        // An inexact subnormal result may round up to the smallest normal double.
        const bool exactNormal = std::isnormal(result) && std::abs(result) > std::numeric_limits<double>::min();
        return input == 0.0 || exactNormal ? result : std::nextafter(result, toward);
    };
    const double lo = endpoint(value.lo(), -std::numeric_limits<double>::infinity());
    const double hi = endpoint(value.hi(), std::numeric_limits<double>::infinity());
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        return {};
    }
    return LC_Interval::hull(lo, hi);
}

inline LC_Interval unitRange(const LC_Interval& value) {
    if (!finiteInterval(value)) {
        return {};
    }
    const double lo = std::max(-1.0, value.lo());
    const double hi = std::min(1.0, value.hi());
    return lo <= hi ? LC_Interval::hull(lo, hi) : LC_Interval{};
}

/** R^order/order!, all coefficients and products enclosed without integer factorials. */
inline double taylorRemainder(const double radius, const int order) {
    LC_Interval error = LC_Interval::point(1.0);
    for (int k = 1; k <= order; ++k) {
        error = error * LC_Interval::point(radius) / LC_Interval::point(static_cast<double>(k));
    }
    return error.hi();
}

inline LC_Interval realPi() {
    // Adjacent binary64 values bracketing real pi, not an assumed libm rounding bound.
    return LC_Interval::hull(0x1.921fb54442d18p+1, 0x1.921fb54442d19p+1);
}

/**
 * Reduce by an enclosed real multiple of pi/2, not by a rounded period.
 * Taylor's theorem uses |sin^(n)|, |cos^(n)| <= 1 for the explicit remainder.
 */
inline bool referenceTrig(const LC_Interval& angle, LC_Interval& cosine, LC_Interval& sine) {
    cosine = {};
    sine = {};
    if (!finiteInterval(angle) || angle.lo() < -16.0 || angle.hi() > 16.0) {
        return false;
    }
    const LC_Interval halfPi = realPi() * LC_Interval::point(0.5);
    const double centre = 0.5 * angle.lo() + 0.5 * angle.hi();
    const int quadrant = static_cast<int>(std::round(centre / M_PI_2));
    const LC_Interval reduced = angle - LC_Interval::point(static_cast<double>(quadrant)) * halfPi;
    const double radius = std::max(std::abs(reduced.lo()), std::abs(reduced.hi()));
    if (radius > halfPi.lo()) {
        cosine = sine = LC_Interval::hull(-1.0, 1.0);
        return true;
    }
    const LC_Interval square = sqr(reduced);
    LC_Interval cosTerm = LC_Interval::point(1.0);
    LC_Interval sinTerm = reduced;
    LC_Interval c = cosTerm;
    LC_Interval s = sinTerm;
    for (int k = 1; k <= 10; ++k) {
        cosTerm = -(cosTerm * square) / LC_Interval::point(static_cast<double>((2 * k - 1) * (2 * k)));
        sinTerm = -(sinTerm * square) / LC_Interval::point(static_cast<double>((2 * k) * (2 * k + 1)));
        c = c + cosTerm;
        s = s + sinTerm;
    }
    const double cosError = taylorRemainder(radius, 22);
    const double sinError = taylorRemainder(radius, 23);
    c = unitRange(c + LC_Interval::hull(-cosError, cosError));
    s = unitRange(s + LC_Interval::hull(-sinError, sinError));
    if (!finiteInterval(c) || !finiteInterval(s)) {
        return false;
    }
    switch ((quadrant % 4 + 4) % 4) {
    case 0: cosine = c; sine = s; break;
    case 1: cosine = -s; sine = c; break;
    case 2: cosine = -c; sine = -s; break;
    case 3: cosine = s; sine = -c; break;
    }
    return true;
}

inline bool jetFromBounds(const LC_CurveJetBounds& bounds, LC_CurveJet& out) {
    out = {};
    if (!finiteBounds(bounds)) {
        return false;
    }
    const auto middle = [](const LC_Interval& value) { return 0.5 * value.lo() + 0.5 * value.hi(); };
    LC_CurveJet candidate;
    candidate.point = RS_Vector{middle(bounds.x), middle(bounds.y)};
    candidate.first = RS_Vector{middle(bounds.dx), middle(bounds.dy)};
    candidate.second = RS_Vector{middle(bounds.ddx), middle(bounds.ddy)};
    if (!LC_EllipseOffsetGeometry::isFinite2D(candidate.point) ||
        !LC_EllipseOffsetGeometry::isFinite2D(candidate.first) ||
        !LC_EllipseOffsetGeometry::isFinite2D(candidate.second)) {
        return false;
    }
    out = candidate;
    return true;
}

template<typename T>
inline bool reserveAdditional(std::vector<T>& values, const std::size_t count, WorkBudget& budget) {
    if (count > values.max_size() - values.size()) {
        budget.latchLimitExceeded();
        return false;
    }
    const auto required = values.size() + count;
    if (required > values.capacity()) {
        const auto grown = values.capacity() <= values.max_size() / 2 ?
            2 * values.capacity() : values.max_size();
        values.reserve(std::max(required, grown));
    }
    return true;
}

template<typename T>
inline bool reserveProofQueue(std::vector<T>& values, const unsigned cacheDepth, const unsigned referenceDepth,
                       WorkBudget& budget) {
    if (cacheDepth > budget.depthLimit() || referenceDepth > budget.depthLimit() - cacheDepth ||
        budget.remainingVertices() == 0) {
        budget.latchLimitExceeded();
        return false;
    }
    const auto splits = std::min({std::size_t(budget.depthLimit() - cacheDepth - referenceDepth),
        budget.remainingPairs(), (budget.remainingVertices() - 1) / 2});
    // One live root plus at most one retained DFS sibling per affordable split.
    return reserveAdditional(values, splits + 1, budget);
}

template<typename T>
inline bool orderByParameter(std::vector<T>& values, WorkBudget& budget) {
    static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>);
    // Fixed inventories: at most 21 axes or 20 critical occurrences. Equal keys stay stable.
    for (std::size_t i = 1; i < values.size(); ++i) {
        T value = std::move(values[i]);
        std::size_t position = i;
        while (position != 0) {
            if (!budget.consumeOrderingComparisons(1)) { return false; }
            if (!(value.parameter.lo() < values[position - 1].parameter.lo())) { break; }
            values[position] = std::move(values[position - 1]);
            --position;
        }
        values[position] = std::move(value);
    }
    return true;
}

template<typename T>
inline bool rangeOfFour(const std::array<T, 4>& values, std::size_t& low, std::size_t& high, WorkBudget& budget) {
    low = high = 0;
    for (std::size_t i = 1; i < values.size(); ++i) {
        if (!budget.consumeOrderingComparisons(1)) { return false; }
        if (values[i] < values[low]) { low = i; }
        if (!budget.consumeOrderingComparisons(1)) { return false; }
        if (values[high] < values[i]) { high = i; }
    }
    return true;
}

inline double middle(const LC_Interval& interval) {
    return interval.lo() + (interval.hi() - interval.lo()) / 2;
}

inline CacheSpan orientedCacheSpan(const CacheLayoutResult& layout, const std::size_t span, const bool reversed) {
    auto out = layout.spans[reversed ? layout.spanCount() - 1 - span : span];
    if (reversed) { std::reverse(out.controls.begin(), out.controls.begin() + out.degree + 1); }
    return out;
}

enum class CachePairDisposition { Separated, Within, Refine, Invalid };
struct CachePairCertificate {
    CachePairDisposition disposition = CachePairDisposition::Invalid;
    CurveChordBounds candidate, reference;
    LC_Interval geometryError, candidateNodeError, clearance;
};

bool boxDistance(const LC_Interval& ax, const LC_Interval& ay,
                 const LC_Interval& bx, const LC_Interval& by, LC_Interval& out);
CachePairCertificate proveCachePair(const CacheSpan& span, const ReferenceFrame& frame,
                                    const LC_Interval& cacheParameter, const LC_Interval& referenceParameter,
                                    const CacheWitnessKind kind, const LC_Interval& nodeX, const LC_Interval& nodeY,
                                    const LC_Interval& fringeError, const LC_Interval& threshold,
                                    const LC_Interval& distance, const LC_Interval& floor);

inline bool cacheDerivativeControlsInFrame(const CacheSpan& span, const ReferenceFrame& frame,
                                    const double a, const double b,
                                    std::array<CacheBezierPoint, 4>& net, std::size_t& degree) {
    net = {};
    if ((span.degree != 1 && span.degree != 3) || !std::isfinite(a) || !std::isfinite(b) ||
        !(0.0 <= a && a <= b && b <= 1.0) || !std::isfinite(frame.scale()) || !(frame.scale() > 0.0)) {
        return false;
    }
    degree = span.degree - 1;
    const auto scale = LC_Interval::point(frame.scale());
    for (std::size_t i = 0; i <= degree; ++i) {
        const auto scaledDifference = [&](const double end, const double start) {
            if (end == start) { return LC_Interval::point(0); }
            return (LC_Interval::point(end) - LC_Interval::point(start)) *
                LC_Interval::point(static_cast<double>(span.degree)) / scale;
        };
        net[i] = {scaledDifference(span.controls[i + 1].x, span.controls[i].x),
                  scaledDifference(span.controls[i + 1].y, span.controls[i].y)};
        if (!finiteInterval(net[i].x) || !finiteInterval(net[i].y)) { return false; }
    }
    const auto split = [&](const std::array<CacheBezierPoint, 4>& input, const LC_Interval& t,
                           std::array<CacheBezierPoint, 4>& left, std::array<CacheBezierPoint, 4>& right) {
        auto work = input;
        const auto oneMinus = LC_Interval::point(1) - t;
        left[0] = work[0]; right[degree] = work[degree];
        for (std::size_t level = 1; level <= degree; ++level) {
            for (std::size_t i = 0; i <= degree - level; ++i) {
                work[i] = {oneMinus * work[i].x + t * work[i + 1].x,
                           oneMinus * work[i].y + t * work[i + 1].y};
            }
            left[level] = work[0]; right[degree - level] = work[degree - level];
        }
    };
    if (a == b) {
        if (a == 0 || a == 1) {
            net.fill(net[a == 0 ? 0 : degree]);
            return finiteInterval(net[0].x) && finiteInterval(net[0].y);
        }
        auto work = net;
        const auto t = LC_Interval::point(a), oneMinus = LC_Interval::point(1) - t;
        for (std::size_t level = degree; level > 0; --level) {
            for (std::size_t i = 0; i < level; ++i) {
                work[i] = {oneMinus * work[i].x + t * work[i + 1].x,
                           oneMinus * work[i].y + t * work[i + 1].y};
            }
        }
        net.fill(work[0]);
        return finiteInterval(work[0].x) && finiteInterval(work[0].y);
    }
    if (degree != 0 && b < 1.0) {
        std::array<CacheBezierPoint, 4> left, right;
        split(net, LC_Interval::point(b), left, right); net = std::move(left);
    }
    if (degree != 0 && a > 0.0) {
        const auto ratio = LC_Interval::point(a) / LC_Interval::point(b);
        if (!finiteInterval(ratio)) { return false; }
        const double low = std::max(0.0, ratio.lo()), high = std::min(1.0, ratio.hi());
        if (low > high) { return false; }
        std::array<CacheBezierPoint, 4> left, right;
        split(net, LC_Interval::hull(low, high), left, right); net = std::move(right);
    }
    for (std::size_t i = 0; i <= degree; ++i) {
        if (!finiteInterval(net[i].x) || !finiteInterval(net[i].y)) { return false; }
    }
    return true;
}

using Rational = boost::multiprecision::cpp_rational;
using Integer = boost::multiprecision::cpp_int;

inline Rational exactDouble(const double value) {
    if (value == 0.0) {
        return Rational{0};
    }
    int exponent = 0;
    const double fraction = std::frexp(value, &exponent);
    const auto significand = static_cast<std::int64_t>(std::ldexp(fraction, 53));
    exponent -= 53;
    Integer numerator{significand};
    Integer denominator{1};
    if (exponent >= 0) { numerator <<= exponent; }
    else { denominator <<= -exponent; }
    return Rational{numerator} / Rational{denominator};
}

inline bool rationalBounds(const Rational& low, const Rational& high, LC_Interval& out) {
    out = {};
    if (low > high) {
        return false;
    }
    double a = low.convert_to<double>();
    double b = high.convert_to<double>();
    if (!std::isfinite(a) || !std::isfinite(b)) {
        return false;
    }
    // Conversion is only a seed. The exact inequalities, not a rounding-mode assumption, certify the result.
    for (unsigned i = 0; i < 8 && exactDouble(a) > low; ++i) {
        a = std::nextafter(a, -std::numeric_limits<double>::infinity());
        if (!std::isfinite(a)) {
            return false;
        }
    }
    for (unsigned i = 0; i < 8 && exactDouble(b) < high; ++i) {
        b = std::nextafter(b, std::numeric_limits<double>::infinity());
        if (!std::isfinite(b)) {
            return false;
        }
    }
    if (exactDouble(a) > low || exactDouble(b) < high) {
        return false;
    }
    out = LC_Interval::hull(a, b);
    return true;
}

inline LC_Interval intersect(const LC_Interval& a, const LC_Interval& b) {
    if (!finiteInterval(a) || !finiteInterval(b)) { return {}; }
    const double lo = std::max(a.lo(), b.lo());
    const double hi = std::min(a.hi(), b.hi());
    return lo <= hi ? LC_Interval::hull(lo, hi) : LC_Interval{};
}

struct ExactAngle { Rational constant; Rational pi; };

inline Rational dyadicRootUpper(const Rational& value, const unsigned degree) {
    const Integer n = boost::multiprecision::numerator(value);
    const Integer d = boost::multiprecision::denominator(value);
    // Fixed-degree expressions in finite binary64 inputs have only a bounded number of bits.
    const int exponent = static_cast<int>(boost::multiprecision::msb(n)) -
        static_cast<int>(boost::multiprecision::msb(d)) + 1;
    const int divisor = static_cast<int>(degree);
    const int rootExponent = exponent <= 0 ? exponent / divisor : (exponent + divisor - 1) / divisor;
    Integer magnitude{1};
    magnitude <<= rootExponent >= 0 ? rootExponent : -rootExponent;
    const Rational upper = rootExponent >= 0 ? Rational{magnitude} : Rational{1} / Rational{magnitude};
    Rational power = 1;
    for (unsigned i = 0; i < degree; ++i) { power *= upper; }
    return power >= value ? upper : Rational{0};
}

struct CriticalKernel {
    Rational axisSquared;
    Rational r2;
    Rational difference;
    Rational distanceSquared;
    std::array<Rational, 4> coefficient;

    CriticalKernel(const RS_EllipseData& basis, const double distance) {
        const Rational x = exactDouble(basis.majorP.x);
        const Rational y = exactDouble(basis.majorP.y);
        const Rational r = exactDouble(basis.ratio);
        const Rational d = exactDouble(distance);
        axisSquared = x * x + y * y;
        r2 = r * r;
        difference = 1 - r2;
        distanceSquared = distance < 0.0 ? Rational{d * d} : Rational{0};
        coefficient[0] = r2 * (axisSquared * r2 * r2 - distanceSquared);
        coefficient[1] = 3 * axisSquared * r2 * r2 * difference;
        coefficient[2] = 3 * axisSquared * r2 * difference * difference;
        coefficient[3] = axisSquared * difference * difference * difference;
    }
    Rational polynomial(const Rational& z) const {
        return ((coefficient[3] * z + coefficient[2]) * z + coefficient[1]) * z + coefficient[0];
    }
    Rational derivative(const Rational& z) const {
        return (3 * coefficient[3] * z + 2 * coefficient[2]) * z + coefficient[1];
    }
};

inline bool exactAngleBounds(const ExactAngle& angle, const Rational& piLow, const Rational& piHigh, LC_Interval& out) {
    const Rational low = angle.constant + angle.pi * (angle.pi < 0 ? piHigh : piLow);
    const Rational high = angle.constant + angle.pi * (angle.pi < 0 ? piLow : piHigh);
    return rationalBounds(low, high, out);
}

/** Pure bounded predicate shared by critical membership and construction contacts. */
inline int exactFactorSign(const CriticalKernel& kernel, const Rational& piLow, const Rational& piHigh,
                    const ExactAngle& first, const ExactAngle& last) {
    LC_Interval a, b;
    if (!exactAngleBounds(first, piLow, piHigh, a) || !exactAngleBounds(last, piLow, piHigh, b)) { return 2; }
    const double middle = 0.25 * a.lo() + 0.25 * a.hi() + 0.25 * b.lo() + 0.25 * b.hi();
    if (!std::isfinite(middle) || std::abs(middle) > 20.0) { return 2; }
    const int axis = static_cast<int>(std::round(middle / M_PI_2));
    const bool complement = axis % 2 != 0;
    const ExactAngle reducedA{first.constant, first.pi - Rational{axis} / 2};
    const ExactAngle reducedB{last.constant, last.pi - Rational{axis} / 2};
    LC_Interval variable;
    if (reducedA.constant == 0 && reducedA.pi == 0 && reducedB.constant == 0 && reducedB.pi == 0) {
        variable = LC_Interval::point(0.0);
    } else {
        if (!exactAngleBounds(reducedA, piLow, piHigh, a) || !exactAngleBounds(reducedB, piLow, piHigh, b)) {
            return 2;
        }
        LC_Interval cosine, sine;
        if (!referenceTrig(LC_Interval::hull(a, b), cosine, sine)) { return 2; }
        const LC_Interval z = sqr(sine);
        variable = LC_Interval::hull(std::max(0.0, z.lo()), std::min(1.0, z.hi()));
        if (!finiteInterval(variable)) { return 2; }
    }
    // Preserve 1-sin^2(reduced) exactly near a minor axis, including tiny P(1).
    const Rational low = complement ? Rational{1 - exactDouble(variable.hi())} : exactDouble(variable.lo());
    const Rational high = complement ? Rational{1 - exactDouble(variable.lo())} : exactDouble(variable.hi());
    if (kernel.polynomial(low) > 0) { return 1; }
    if (kernel.polynomial(high) < 0) { return -1; }
    return 2;
}

struct RationalRange { Rational lo, hi; };


inline bool product(const RationalRange& a, const RationalRange& b, RationalRange& out, WorkBudget& budget) {
    const std::array<Rational, 4> values{{a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi}};
    std::size_t low, high;
    if (!rangeOfFour(values, low, high, budget)) { return false; }
    out = {values[low], values[high]};
    return true;
}

inline RationalRange product(const RationalRange& a, const Rational& b) {
    return b < 0 ? RationalRange{a.hi * b, a.lo * b} : RationalRange{a.lo * b, a.hi * b};
}

inline bool powerThreeHalves(const RationalRange& value, RationalRange& out, WorkBudget& budget) {
    LC_Interval bounds;
    if (value.lo < 0 || !rationalBounds(value.lo, value.hi, bounds)) { return false; }
    const LC_Interval root = sqrt(bounds);
    if (!finiteInterval(root)) { return false; }
    return product(value, RationalRange{exactDouble(std::max(0.0, root.lo())), exactDouble(root.hi())}, out, budget);
}

} // namespace LC_EllipseOffsetGeometry::detail

namespace LC_EllipseOffsetGeometry {

using namespace detail;

/** Immutable factory provenance shared independently by the adapter and its refinement session. */
struct CriticalProvenance {
    RS_EllipseData basis;
    ReferenceFrame frame;
    CriticalKernel kernel;
    Rational piLow, piHigh, duration;
    ExactAngle start, extent;
    CriticalCanonicalBounds initial;
    unsigned initialDepth = 0;

    CriticalProvenance(const RS_EllipseData& raw, const ReferenceFrame& reference, const CriticalKernel& exact,
                       const Rational& lowPi, const Rational& highPi, const Rational& time,
                       const ExactAngle& first, const ExactAngle& span,
                       const CriticalCanonicalBounds& seed, const unsigned depth)
        : basis{raw}, frame{reference}, kernel{exact}, piLow{lowPi}, piHigh{highPi}, duration{time},
          start{first}, extent{span}, initial{seed}, initialDepth{depth} {}

    Rational residual(const Rational& u) const {
        return initial.complement ? Rational{-kernel.polynomial(1 - u)} : kernel.polynomial(u);
    }
    int factorSign(const double t) const {
        const Rational fraction = exactDouble(t) / duration;
        const ExactAngle angle{start.constant + extent.constant * fraction, start.pi + extent.pi * fraction};
        return exactFactorSign(kernel, piLow, piHigh, angle, angle);
    }
    bool map(const CriticalOccurrence& occurrence, const LC_Interval& alpha, LC_Interval& out,
             WorkBudget& budget) const {
        const int q = occurrence.quadrant + 4 * occurrence.winding;
        const bool even = q % 2 == 0;
        // Use alpha directly: in complement mode beta=real*pi/2-alpha, not rounded pi/2-beta.
        const int sign = (even != initial.complement) ? 1 : -1;
        const Rational axis = Rational{even ? q : q + 1} / 2 +
            (initial.complement ? Rational{even ? 1 : -1} / 2 : Rational{0});
        const ExactAngle low{exactDouble(sign > 0 ? alpha.lo() : -alpha.hi()), axis};
        const ExactAngle high{exactDouble(sign > 0 ? alpha.hi() : -alpha.lo()), axis};
        std::array<Rational, 4> values;
        std::size_t i = 0;
        for (const auto* angle : {&low, &high}) {
            for (const auto* pi : {&piLow, &piHigh}) {
                const Rational denominator = extent.constant + extent.pi * *pi;
                if (denominator == 0 || (denominator < 0) != basis.reversed) { return false; }
                values[i++] = duration * (angle->constant - start.constant + (angle->pi - start.pi) * *pi) /
                    denominator;
            }
        }
        std::size_t lowIndex, highIndex;
        return rangeOfFour(values, lowIndex, highIndex, budget) &&
            rationalBounds(values[lowIndex], values[highIndex], out);
    }
    bool image(const CriticalOccurrence& occurrence, const LC_Interval& u, LC_Interval& x, LC_Interval& y,
               WorkBudget& budget) const {
        x = {};
        y = {};
        const Rational r = exactDouble(basis.ratio);
        const Rational scale = exactDouble(frame.scale());
        const Rational mx = exactDouble(basis.majorP.x) / scale;
        const Rational my = exactDouble(basis.majorP.y) / scale;
        const Rational c = kernel.difference;
        if (occurrence.kind == CriticalKind::CriticalStationary) {
            const bool major = occurrence.quadrant % 2 == 0;
            const Rational factor = major ? c : Rational{r - 1 / r};
            const int sign = occurrence.quadrant < 2 ? 1 : -1;
            const Rational a = sign * factor * (major ? mx : Rational{-my});
            const Rational b = sign * factor * (major ? my : mx);
            return rationalBounds(a, a, x) && rationalBounds(b, b, y);
        }
        if (!finiteInterval(u) || u.lo() < 0.0 || u.hi() > 0.5) { return false; }
        const RationalRange small{exactDouble(u.lo()), exactDouble(u.hi())};
        const RationalRange large{1 - small.hi, 1 - small.lo};
        RationalRange zPower, cosPower;
        if (!powerThreeHalves(initial.complement ? large : small, zPower, budget) ||
            !powerThreeHalves(initial.complement ? small : large, cosPower, budget)) { return false; }
        const int cosSign = occurrence.quadrant == 0 || occurrence.quadrant == 3 ? 1 : -1;
        const int sinSign = occurrence.quadrant < 2 ? 1 : -1;
        // Keep coefficients rational until AFTER multiplication by raw axes/scale and tiny powers.
        const auto ax = product(cosPower, Rational{c * cosSign * mx});
        const auto bx = product(zPower, Rational{c * sinSign * my / r});
        const auto ay = product(cosPower, Rational{c * cosSign * my});
        const auto by = product(zPower, Rational{-c * sinSign * mx / r});
        return rationalBounds(ax.lo + bx.lo, ax.hi + bx.hi, x) &&
            rationalBounds(ay.lo + by.lo, ay.hi + by.hi, y);
    }
};

} // namespace LC_EllipseOffsetGeometry

#endif
