/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <boost/multiprecision/cpp_int.hpp>
#include <cmath>
#include <limits>

namespace LC_OffsetCurveDetail {

// A fit tolerance is a distance. Round its positive scaled value outward so
// rounding alone cannot exclude a residual admitted before the similarity.
// Refuse overflow and underflow to zero without changing the input.
inline bool scaleFitTolerance(double& tolerance, double scale) {
    if (scale == 1.0) return true;
    if (!std::isfinite(tolerance) || !(tolerance > 0.0) ||
        !std::isfinite(scale) || !(scale > 0.0)) return false;
    using Exact = boost::multiprecision::cpp_rational;
    const Exact product = Exact(tolerance) * Exact(scale);
    double scaled = product.convert_to<double>();
    if (!std::isfinite(scaled) || !(scaled > 0.0)) return false;
    if (Exact(scaled) < product)
        scaled = std::nextafter(scaled, std::numeric_limits<double>::infinity());
    if (!std::isfinite(scaled)) return false;
    tolerance = scaled;
    return true;
}

} // namespace LC_OffsetCurveDetail
