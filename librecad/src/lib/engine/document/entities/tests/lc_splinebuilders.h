/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_SPLINEBUILDERS_H
#define LC_SPLINEBUILDERS_H

#include "lc_splinepoints.h"
#include "rs_spline.h"

#include <utility>
#include <vector>

namespace {
class CountingSpline final : public LC_SplinePoints {
public:
    explicit CountingSpline(LC_SplinePointsData data) : LC_SplinePoints(nullptr, std::move(data)) {}
    void update() override { ++updates; LC_SplinePoints::update(); }
    int updates = 0;
};

/** A spline built from these control points, as they are. */
inline LC_SplinePoints fromControlPoints(const std::vector<RS_Vector>& controls, const bool closed = false) {
    LC_SplinePointsData data(closed, false);
    data.useControlPoints = true;
    data.controlPoints = controls;
    return LC_SplinePoints(nullptr, data);
}

inline RS_Spline makeSpline(const std::size_t degree, const std::vector<RS_Vector>& controls,
                            const std::vector<double>& knots, std::vector<double> weights = {}) {
    RS_SplineData data(static_cast<int>(degree), false);
    data.controlPoints = controls;
    data.knotslist = knots;
    data.weights = weights.empty() ? std::vector<double>(controls.size(), 1.0) : std::move(weights);
    return RS_Spline(nullptr, data);
}

} // namespace

#endif
