/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_SPLINEDETAIL_H
#define LC_SPLINEDETAIL_H

// Helpers shared by RS_Spline's translation units only; not an interface for other code.

#include "rs_spline.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace LC_SplineDetail {

inline constexpr size_t g_maximumDisplaySegments = 4096;

/**
 * The multiplicity of each of @p breaks among @p knots, which are
 * non-decreasing and in the same order, in one walk over both. A count over
 * the whole knot vector for every break is quadratic in the control points,
 * and this runs for every spline of a drawing on every mouse move.
 */
inline std::vector<size_t> breakMultiplicities(const std::vector<double> &knots,
                                        const std::vector<double> &breaks) {
  std::vector<size_t> multiplicity(breaks.size(), 0);
  if (!std::is_sorted(knots.begin(), knots.end())) {
    // not a curve; counted the slow way rather than silently wrongly
    for (size_t k = 0; k < breaks.size(); ++k) {
      multiplicity[k] = static_cast<size_t>(std::count(knots.begin(), knots.end(), breaks[k]));
    }
    return multiplicity;
  }
  size_t i = 0;
  for (size_t k = 0; k < breaks.size(); ++k) {
    while (i < knots.size() && knots[i] < breaks[k]) {
      ++i;
    }
    size_t j = i;
    while (j < knots.size() && knots[j] == breaks[k]) {
      ++j;
    }
    multiplicity[k] = j - i;
  }
  return multiplicity;
}

// At an interior knot of multiplicity degree+1, the one-sided limits are
// adjacent control points, irrespective of their positive weights. Compare
// their represented coordinates exactly: RS_Vector equality is tolerant and
// would turn a small genuine gap into a synthetic segment.
inline bool fullKnotHasGap(const RS_SplineData &data, double knot, bool &gap) {
  const auto first = data.knotslist.begin() +
                     static_cast<std::ptrdiff_t>(data.degree + 1);
  const auto end = data.knotslist.begin() +
                   static_cast<std::ptrdiff_t>(data.controlPoints.size());
  const auto found = std::lower_bound(first, end, knot);
  if (found == end || *found != knot) return false;
  const auto rightIndex = static_cast<size_t>(found - data.knotslist.begin());
  if (rightIndex == 0 || rightIndex >= data.controlPoints.size()) return false;
  const auto &left = data.controlPoints[rightIndex - 1];
  const auto &right = data.controlPoints[rightIndex];
  gap = left.x != right.x || left.y != right.y || left.z != right.z;
  return true;
}

} // namespace LC_SplineDetail

#endif
