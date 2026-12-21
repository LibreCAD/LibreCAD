/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_CURVEINTERSECTIONDETAIL_H
#define LC_CURVEINTERSECTIONDETAIL_H

// Shared by the curve intersection solvers only; not an interface for other code.

#include <algorithm>
#include <cmath>
#include <limits>

#include "lc_parametriccurveintersection.h"

namespace LC_CurveIntersectionDetail {

inline bool isFinite(const RS_Vector& v) {
    return v.valid && std::isfinite(v.x) && std::isfinite(v.y);
}

inline LC_Interval intersect(const LC_Interval& a, const LC_Interval& b) {
    if (!a.isValid() || !b.isValid() || a.hi() < b.lo() || b.hi() < a.lo()) {
        return {};
    }
    return LC_Interval::hull(std::max(a.lo(), b.lo()), std::min(a.hi(), b.hi()));
}

/** Prove that one linear projection is strictly monotone over the derivative box. */
inline bool hasStrictProjection(const LC_Interval& dx, const LC_Interval& dy) {
    if (!dx.isValid() || !dy.isValid() || !std::isfinite(dx.width()) || !std::isfinite(dy.width()) ||
        (dx.containsZero() && dy.containsZero())) {
        return false;
    }
    const double x = dx.lo() > 0.0 ? dx.lo() : dx.hi() < 0.0 ? dx.hi() : 0.0;
    const double y = dy.lo() > 0.0 ? dy.lo() : dy.hi() < 0.0 ? dy.hi() : 0.0;
    const double scale = std::max(std::abs(x), std::abs(y));
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return false;
    }
    return (LC_Interval::point(x / scale) * dx + LC_Interval::point(y / scale) * dy).isPositive();
}

struct Bounds {
    LC_Interval x;
    LC_Interval y;
    LC_Interval dx;
    LC_Interval dy;
};

/** The proof-only solver behind findIntersections() with options.strict. */
LC_IntersectionResult findStrictIntersections(const LC_ParametricCurves& curves, const LC_IntersectionOptions& options);

} // namespace LC_CurveIntersectionDetail

#endif
