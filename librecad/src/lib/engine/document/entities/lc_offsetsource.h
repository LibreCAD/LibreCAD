/*
 * This file is part of LibreCAD.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef LC_OFFSETSOURCE_H
#define LC_OFFSETSOURCE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

#include "lc_hyperbola.h"
#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_spline.h"

class RS_EntityContainer;

using LC_OffsetPolylineSegment = std::variant<RS_LineData, RS_ArcData>;
struct LC_OffsetPolylineData {
    RS_Vector startpoint;
    RS_Vector endpoint;
    bool closed = false;
    std::vector<LC_OffsetPolylineSegment> segments;
};

/** Geometry-only, value-owned source data for editable offset definitions. */
struct LC_OffsetSourceGeometry {
    using Value = std::variant<RS_EllipseData, RS_SplineData, LC_SplinePointsData,
                               LC_ParabolaData, LC_HyperbolaData, RS_LineData,
                               RS_ArcData, RS_CircleData, LC_OffsetPolylineData>;

    enum class Kind { Ellipse, Spline, SplinePoints, Parabola, BoundedHyperbola,
                      Line, Arc, Circle, Polyline, Invalid };
    static constexpr std::array<Kind, 9> SupportedKinds{
        Kind::Ellipse, Kind::Spline, Kind::SplinePoints, Kind::Parabola,
        Kind::BoundedHyperbola, Kind::Line, Kind::Arc, Kind::Circle, Kind::Polyline};

    Value value;

    Kind kind() const noexcept;

    /** Explicitly closed production sources. Do not let the spline constructor
     * repair an open control net merely tagged WrappedClosed. */
    bool supportsArea() const noexcept;

    bool supportsTrimmedOffset() const noexcept {
        const auto k = kind();
        return k == Kind::Spline || k == Kind::SplinePoints || k == Kind::Parabola || k == Kind::BoundedHyperbola;
    }

    static std::optional<LC_OffsetSourceGeometry> capture(const RS_Entity& entity);
    static std::optional<LC_OffsetSourceGeometry> captureForGeneration(const RS_Entity& entity);
    /** Generation source with reversed children oriented from the stored start. */
    static std::optional<LC_OffsetSourceGeometry> captureOrdered(const RS_Polyline& source);
    std::unique_ptr<RS_Entity> makeEntity(RS_EntityContainer* parent = nullptr) const;
    std::unique_ptr<RS_Entity> makeGenerationEntity(RS_EntityContainer* parent = nullptr) const;
    bool isWellFormed() const noexcept;
    bool isWellFormedForGeneration() const noexcept;
    bool isWellFormedOutput() const noexcept;
    std::unique_ptr<RS_Entity> makeOutputEntity(RS_EntityContainer* parent = nullptr) const;

private:
    static std::optional<LC_OffsetSourceGeometry> captureImpl(
        const RS_Entity& entity, bool allowSelfIntersectingPolyline);
    std::unique_ptr<RS_Entity> makeEntityImpl(RS_EntityContainer* parent) const;
    bool isWellFormedImpl(bool allowSelfIntersectingPolyline) const noexcept;
};

/** Source plus the common signed left-normal distance and native cache options. */
struct LC_OffsetSourceDefinition {
    LC_OffsetSourceGeometry source;
    double signedDistance = 0.0;
    double relativeTolerance = 0.0;
    bool cacheReversed = false;
    // Modify Offset removes loops. Preserve this choice when editing or reopening the cache.
    bool trimmed = false;

    bool isWellFormed() const noexcept {
        return (!trimmed || source.supportsTrimmedOffset()) && source.isWellFormed() && std::isfinite(signedDistance) &&
               std::isfinite(relativeTolerance) && relativeTolerance >= 0.0;
    }

    bool isWellFormedForGeneration() const noexcept {
        return (!trimmed || source.supportsTrimmedOffset()) && source.isWellFormedForGeneration() && std::isfinite(signedDistance) &&
               std::isfinite(relativeTolerance) && relativeTolerance >= 0.0;
    }
};

namespace LC_OffsetSourceDetail {
inline constexpr std::size_t MaximumSourceItems = 65536;

bool hasUnsupportedPolylineProjectionProvenance(
    const RS_Polyline& polyline) noexcept;
bool hasUnsupportedProjectionProvenance(
    const RS_Entity& entity) noexcept;

inline bool finite(const RS_Vector& point) noexcept {
    return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
           std::isfinite(point.z) && point.z == 0.0;
}

bool fitPointChordsWellConditioned(const LC_SplinePointsData& data) noexcept;

inline bool boundedSourceSize(const RS_SplineData& data) noexcept {
    return data.controlPoints.size() <= MaximumSourceItems && data.weights.size() <= MaximumSourceItems &&
           data.fitPoints.size() <= MaximumSourceItems && data.knotslist.size() <= 2 * MaximumSourceItems &&
           data.savedOpenKnots.size() <= 2 * MaximumSourceItems;
}

inline bool boundedSourceSize(const LC_SplinePointsData& data) noexcept {
    return data.splinePoints.size() <= MaximumSourceItems && data.controlPoints.size() <= MaximumSourceItems;
}

inline bool sameEndpoint(const RS_Vector& lhs, const RS_Vector& rhs,
                         const double geometricScale = 1.0) noexcept {
    const double scale = std::max({1.0, std::abs(lhs.x), std::abs(lhs.y),
                                   std::abs(rhs.x), std::abs(rhs.y),
                                   geometricScale});
    return std::hypot(lhs.x - rhs.x, lhs.y - rhs.y) <=
           128.0 * std::numeric_limits<double>::epsilon() * scale;
}

bool hasNoNonAdjacentSegmentIntersections(const LC_OffsetPolylineData& data) noexcept;
} // namespace LC_OffsetSourceDetail

#endif
