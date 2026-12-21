/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_SPLINEPOINTSDETAIL_H
#define LC_SPLINEPOINTSDETAIL_H

// Finite checks and quadratic Bezier evaluation shared by the lc_splinepoints*.cpp files only.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "rs_vector.h"

namespace LC_SplinePointsDetail {

inline bool finiteValidPoint(const RS_Vector& point) {
    return point.valid && std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

inline bool finiteBinary64(double value) {
    if constexpr (sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return (bits & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
    }
    return false;
}

inline RS_Vector getQuadPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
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

inline RS_Vector getQuadAtPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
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

inline RS_Vector getQuadDirAtPoint(const RS_Vector& x1, const RS_Vector& c1, const RS_Vector& x2, const double dt) {
    const RS_Vector vRes = (c1 - x1) * (1.0 - dt) + (x2 - c1) * dt;
    return vRes;
}

} // namespace LC_SplinePointsDetail

#endif
