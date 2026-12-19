/*******************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later version.
 ******************************************************************************/

#ifndef LC_SPLINEMIDPOINT_H
#define LC_SPLINEMIDPOINT_H

#include "rs_vector.h"

#include <cmath>
#include <limits>

namespace LC_SplineMidpoint {
// Keep the previous rounding whenever addition is representable. For very
// large same-sign coordinates, halve first to avoid an overflowing sum.
inline double coordinate(double a, double b) {
    const double maximum = std::numeric_limits<double>::max();
    if (std::isfinite(a) && std::isfinite(b) &&
        ((a > 0.0 && b > 0.0 && a >= maximum - b) ||
         (a < 0.0 && b < 0.0 && a <= -maximum - b)))
        return a * 0.5 + b * 0.5;
    return (a + b) * 0.5;
}

inline RS_Vector midpoint(const RS_Vector& a, const RS_Vector& b) {
    return {coordinate(a.x, b.x), coordinate(a.y, b.y), coordinate(a.z, b.z)};
}
} // namespace LC_SplineMidpoint

#endif
