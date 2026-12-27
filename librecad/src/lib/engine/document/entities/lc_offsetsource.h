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
#include <cstdint>
#include <map>
#include <memory>
#include <cstddef>
#include <limits>
#include <optional>
#include <type_traits>
#include <tuple>
#include <utility>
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

    Kind kind() const noexcept {
        if (value.valueless_by_exception()) return Kind::Invalid;
        return std::visit([](const auto& data) noexcept {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, RS_EllipseData>) return Kind::Ellipse;
            if constexpr (std::is_same_v<T, RS_SplineData>) return Kind::Spline;
            if constexpr (std::is_same_v<T, LC_SplinePointsData>) return Kind::SplinePoints;
            if constexpr (std::is_same_v<T, LC_ParabolaData>) return Kind::Parabola;
            if constexpr (std::is_same_v<T, LC_HyperbolaData>) return Kind::BoundedHyperbola;
            if constexpr (std::is_same_v<T, RS_LineData>) return Kind::Line;
            if constexpr (std::is_same_v<T, RS_ArcData>) return Kind::Arc;
            if constexpr (std::is_same_v<T, RS_CircleData>) return Kind::Circle;
            return Kind::Polyline;
        }, value);
    }

    /** Explicitly closed production sources. Do not let the spline constructor
     * repair an open control net merely tagged WrappedClosed. */
    bool supportsArea() const noexcept {
        if (const auto* path = std::get_if<LC_OffsetPolylineData>(&value)) return path->closed;
        if (const auto* ellipse = std::get_if<RS_EllipseData>(&value))
            return !ellipse->isArc && ellipse->angle1 == 0 && ellipse->angle2 == 0;
        if (const auto* spline = std::get_if<RS_SplineData>(&value)) {
            const auto degree = spline->degree;
            const auto count = spline->controlPoints.size();
            if (!spline->isClosed() || !degree || degree > RS_Spline::MaxSupportedDegree ||
                count <= 2 * degree || (!spline->weights.empty() && spline->weights.size() != count)) return false;
            for (std::size_t i = 0; i < degree; ++i) {
                const auto j = count - degree + i;
                if (spline->controlPoints[i] != spline->controlPoints[j] ||
                    (!spline->weights.empty() && spline->weights[i] != spline->weights[j])) return false;
            }
            return true;
        }
        if (const auto* points = std::get_if<LC_SplinePointsData>(&value)) return points->closed;
        return std::holds_alternative<RS_CircleData>(value);
    }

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

inline bool finitePoints(const std::vector<RS_Vector>& points) noexcept {
    return points.size() <= MaximumSourceItems &&
           std::all_of(points.begin(), points.end(), LC_OffsetSourceDetail::finite);
}

inline constexpr double MinimumAdjacentFitPointChordRatio = 5.0e-5;

inline bool fitPointChordsWellConditioned(const LC_SplinePointsData& data) noexcept {
    if (data.useControlPoints) return true;
    // Near-singular chord ratios make the interpolated offset report false precision.
    const auto samePoint = [](const RS_Vector& lhs, const RS_Vector& rhs) {
        return lhs.x == rhs.x && lhs.y == rhs.y && lhs.z == rhs.z;
    };
    const auto acceptablePair = [](const double lhs, const double rhs) {
        if (lhs == 0.0 || rhs == 0.0) return true;
        return std::min(lhs, rhs) >= MinimumAdjacentFitPointChordRatio * std::max(lhs, rhs);
    };

    const RS_Vector* first = nullptr;
    const RS_Vector* previous = nullptr;
    double firstChord = 0.0;
    double previousChord = 0.0;
    for (const RS_Vector& point : data.splinePoints) {
        if (previous != nullptr && samePoint(point, *previous)) continue;
        if (first == nullptr) {
            first = &point;
            previous = &point;
            continue;
        }
        const double chord = std::hypot(point.x - previous->x, point.y - previous->y);
        if (!std::isfinite(chord)) return false;
        if (chord > 0.0) {
            if (firstChord == 0.0) firstChord = chord;
            if (!acceptablePair(previousChord, chord)) return false;
            previousChord = chord;
        }
        previous = &point;
    }

    if (data.closed && first != nullptr && previous != nullptr && firstChord > 0.0 && previousChord > 0.0) {
        if (samePoint(*first, *previous)) {
            if (!acceptablePair(previousChord, firstChord)) return false;
        }
        else {
            const double closingChord = std::hypot(first->x - previous->x, first->y - previous->y);
            if (!std::isfinite(closingChord) || !acceptablePair(previousChord, closingChord) ||
                !acceptablePair(closingChord, firstChord)) return false;
        }
    }
    return true;
}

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

using PolylineVertexBuckets =
    std::map<std::tuple<int, std::int64_t, std::int64_t>, std::vector<RS_Vector>>;

inline int vertexScaleExponent(const RS_Vector& point) noexcept {
    const double scale = std::max({1.0, std::abs(point.x), std::abs(point.y)});
    int exponent = 0;
    std::frexp(scale, &exponent);
    return exponent;
}

inline double vertexBucketWidth(const int exponent) noexcept {
    return std::ldexp(128.0 * std::numeric_limits<double>::epsilon(), exponent);
}

inline std::int64_t vertexBucketCoordinate(const double coordinate, const double width) noexcept {
    return static_cast<std::int64_t>(std::floor(coordinate / width));
}

inline bool insertUniqueVertex(PolylineVertexBuckets& buckets, const RS_Vector& point) noexcept {
    const int exponent = vertexScaleExponent(point);
    for (int candidateExponent = exponent - 1; candidateExponent <= exponent + 1; ++candidateExponent) {
        const double width = vertexBucketWidth(candidateExponent);
        const auto x = vertexBucketCoordinate(point.x, width);
        const auto y = vertexBucketCoordinate(point.y, width);
        for (std::int64_t dx = -1; dx <= 1; ++dx) {
            for (std::int64_t dy = -1; dy <= 1; ++dy) {
                const auto found = buckets.find({candidateExponent, x + dx, y + dy});
                if (found == buckets.end()) continue;
                if (std::any_of(found->second.begin(), found->second.end(),
                                [&](const RS_Vector& existing) { return sameEndpoint(existing, point); }))
                    return false;
            }
        }
    }

    const double width = vertexBucketWidth(exponent);
    try {
        buckets[{exponent, vertexBucketCoordinate(point.x, width),
                 vertexBucketCoordinate(point.y, width)}].push_back(point);
    } catch (...) {
        return false;
    }
    return true;
}

inline bool eraseVertex(PolylineVertexBuckets& buckets, const RS_Vector& point) noexcept {
    const int exponent = vertexScaleExponent(point);
    const double width = vertexBucketWidth(exponent);
    const auto found = buckets.find({exponent, vertexBucketCoordinate(point.x, width),
                                     vertexBucketCoordinate(point.y, width)});
    if (found == buckets.end()) return false;
    auto& vertices = found->second;
    const auto vertex = std::find_if(vertices.begin(), vertices.end(), [&](const RS_Vector& existing) {
        return existing.x == point.x && existing.y == point.y;
    });
    if (vertex == vertices.end()) return false;
    vertices.erase(vertex);
    if (vertices.empty()) buckets.erase(found);
    return true;
}

bool hasNoNonAdjacentSegmentIntersections(const LC_OffsetPolylineData& data) noexcept;

inline double segmentScale(const LC_OffsetPolylineSegment& segment) noexcept {
    if (segment.valueless_by_exception()) return 1.0;
    return std::visit([](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_ArcData>)
            return std::isfinite(data.radius) ? std::max(1.0, data.radius) : 1.0;
        return 1.0;
    }, segment);
}

inline bool endpoints(const LC_OffsetPolylineSegment& segment, RS_Vector& start,
                      RS_Vector& end) noexcept {
    if (segment.valueless_by_exception()) return false;
    return std::visit([&](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_LineData>) {
            start = data.startpoint;
            end = data.endpoint;
        } else {
            start = {data.center.x + data.radius * std::cos(data.angle1),
                     data.center.y + data.radius * std::sin(data.angle1)};
            end = {data.center.x + data.radius * std::cos(data.angle2),
                   data.center.y + data.radius * std::sin(data.angle2)};
        }
        return finite(start) && finite(end);
    }, segment);
}
}

inline std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::capture(const RS_Entity& entity) {
    return captureImpl(entity, false);
}

inline std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::captureForGeneration(
    const RS_Entity& entity) {
    return captureImpl(entity, true);
}

inline std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::captureImpl(
    const RS_Entity& entity, const bool allowSelfIntersectingPolyline) {
    if (LC_OffsetSourceDetail::hasUnsupportedProjectionProvenance(entity))
        return std::nullopt;
    const auto wellFormed = [allowSelfIntersectingPolyline](const LC_OffsetSourceGeometry& geometry) {
        return allowSelfIntersectingPolyline ? geometry.isWellFormedForGeneration()
                                             : geometry.isWellFormed();
    };
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&entity)) {
        LC_OffsetSourceGeometry result{ellipse->getData()};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&entity)) {
        const auto& data = spline->getData();
        if (!LC_OffsetSourceDetail::boundedSourceSize(data)) return std::nullopt;
        LC_OffsetSourceGeometry result{data};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    // LC_Parabola derives from LC_SplinePoints, so preserve its exact identity first.
    if (const auto* parabola = dynamic_cast<const LC_Parabola*>(&entity)) {
        LC_OffsetSourceGeometry result{parabola->getData()};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* points = dynamic_cast<const LC_SplinePoints*>(&entity)) {
        const auto& data = points->getData();
        if (!LC_OffsetSourceDetail::boundedSourceSize(data)) return std::nullopt;
        LC_OffsetSourceGeometry result{data};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* hyperbola = dynamic_cast<const LC_Hyperbola*>(&entity)) {
        if (hyperbola->isInfinite()) {
            return std::nullopt;
        }
        LC_OffsetSourceGeometry result{hyperbola->getData()};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* line = dynamic_cast<const RS_Line*>(&entity)) {
        LC_OffsetSourceGeometry result{RS_LineData{line->getStartpoint(), line->getEndpoint()}};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* arc = dynamic_cast<const RS_Arc*>(&entity)) {
        LC_OffsetSourceGeometry result{arc->getData()};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* circle = dynamic_cast<const RS_Circle*>(&entity)) {
        LC_OffsetSourceGeometry result{circle->getData()};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    if (const auto* polyline = dynamic_cast<const RS_Polyline*>(&entity)) {
        if (polyline->size() > LC_OffsetSourceDetail::MaximumSourceItems) return std::nullopt;
        if (LC_OffsetSourceDetail::hasUnsupportedPolylineProjectionProvenance(*polyline))
            return std::nullopt;
        LC_OffsetPolylineData data;
        data.startpoint = polyline->getStartpoint();
        data.endpoint = polyline->getEndpoint();
        data.closed = polyline->isClosed();
        data.segments.reserve(polyline->size());
        for (const RS_Entity* child : *polyline) {
            if (const auto* line = dynamic_cast<const RS_Line*>(child)) data.segments.emplace_back(line->getData());
            else if (const auto* arc = dynamic_cast<const RS_Arc*>(child)) data.segments.emplace_back(arc->getData());
            else return std::nullopt;
        }
        LC_OffsetSourceGeometry result{std::move(data)};
        return wellFormed(result) ? std::optional{std::move(result)} : std::nullopt;
    }
    return std::nullopt;
}

inline std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeEntity(RS_EntityContainer* parent) const {
    if (!isWellFormed()) return nullptr;
    return makeEntityImpl(parent);
}

inline std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeGenerationEntity(
    RS_EntityContainer* parent) const {
    if (!isWellFormedForGeneration()) return nullptr;
    return makeEntityImpl(parent);
}

inline std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeEntityImpl(
    RS_EntityContainer* parent) const {
    return std::visit([parent](const auto& data) -> std::unique_ptr<RS_Entity> {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_EllipseData>) return std::make_unique<RS_Ellipse>(parent, data);
        else if constexpr (std::is_same_v<T, RS_SplineData>) {
            auto materialized = data;
            // An omitted NURBS weight is implicitly one, but RS_Spline evaluation expects explicit weights.
            if (materialized.weights.empty())
                materialized.weights.assign(materialized.controlPoints.size(), 1.0);
            return std::make_unique<RS_Spline>(parent, materialized);
        }
        else if constexpr (std::is_same_v<T, LC_SplinePointsData>) return std::make_unique<LC_SplinePoints>(parent, data);
        else if constexpr (std::is_same_v<T, LC_ParabolaData>) return std::make_unique<LC_Parabola>(parent, data);
        else if constexpr (std::is_same_v<T, LC_HyperbolaData>) return std::make_unique<LC_Hyperbola>(parent, data);
        else if constexpr (std::is_same_v<T, RS_LineData>) return std::make_unique<RS_Line>(parent, data);
        else if constexpr (std::is_same_v<T, RS_ArcData>) return std::make_unique<RS_Arc>(parent, data);
        else if constexpr (std::is_same_v<T, RS_CircleData>) return std::make_unique<RS_Circle>(parent, data);
        else {
            auto result = std::make_unique<RS_Polyline>(parent,
                RS_PolylineData{data.startpoint, data.endpoint, data.closed});
            result->setClosed(data.closed);
            for (const auto& segment : data.segments) {
                std::unique_ptr<RS_Entity> child = std::visit([&](const auto& value) -> std::unique_ptr<RS_Entity> {
                    using S = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<S, RS_LineData>) return std::make_unique<RS_Line>(result.get(), value);
                    else return std::make_unique<RS_Arc>(result.get(), value);
                }, segment);
                result->RS_EntityContainer::addEntity(child.get());
                child.release();
            }
            result->calculateBorders();
            return result;
        }
    }, value);
}

inline bool LC_OffsetSourceGeometry::isWellFormed() const noexcept {
    return isWellFormedImpl(false);
}

inline bool LC_OffsetSourceGeometry::isWellFormedForGeneration() const noexcept {
    return isWellFormedImpl(true);
}

inline bool LC_OffsetSourceGeometry::isWellFormedImpl(
    const bool allowSelfIntersectingPolyline) const noexcept {
    using namespace LC_OffsetSourceDetail;
    if (value.valueless_by_exception()) return false;
    return std::visit([allowSelfIntersectingPolyline](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_EllipseData>) {
            const double majorLength = std::hypot(data.majorP.x, data.majorP.y);
            return finite(data.center) && finite(data.majorP) && std::isfinite(majorLength) && majorLength > 0.0 &&
                   std::isfinite(data.ratio) && data.ratio > 0.0 &&
                   std::isfinite(data.angle1) && std::isfinite(data.angle2);
        } else if constexpr (std::is_same_v<T, RS_SplineData>) {
            const auto degree = data.degree;
            const auto validSplineType = [](RS_SplineData::SplineType type) {
                return type == RS_SplineData::SplineType::Standard ||
                       type == RS_SplineData::SplineType::ClampedOpen ||
                       type == RS_SplineData::SplineType::WrappedClosed;
            };
            const auto validKnots = [](const std::vector<double>& knots) {
                return std::all_of(knots.begin(), knots.end(), [](double value) { return std::isfinite(value); }) &&
                       std::is_sorted(knots.begin(), knots.end());
            };
            return degree >= 1 && degree <= RS_Spline::MaxSupportedDegree &&
                   boundedSourceSize(data) && data.controlPoints.size() >= degree + 1 &&
                   data.knotslist.size() == data.controlPoints.size() + degree + 1 &&
                   finitePoints(data.controlPoints) &&
                   finitePoints(data.fitPoints) &&
                   (data.weights.empty() || data.weights.size() == data.controlPoints.size()) &&
                   validSplineType(data.type) && validSplineType(data.savedOpenType) &&
                   validKnots(data.knotslist) && validKnots(data.savedOpenKnots) &&
                   std::all_of(data.weights.begin(), data.weights.end(), [](double value) { return std::isfinite(value) && value > 0.0; });
        } else if constexpr (std::is_same_v<T, LC_SplinePointsData>) {
            const auto& activePoints = data.useControlPoints ? data.controlPoints : data.splinePoints;
            return activePoints.size() >= 2 && boundedSourceSize(data) &&
                   std::isfinite(data.fitTolerance) && data.fitTolerance > 0.0 &&
                   finitePoints(data.splinePoints) && finitePoints(data.controlPoints) &&
                   fitPointChordsWellConditioned(data);
        } else if constexpr (std::is_same_v<T, LC_ParabolaData>) {
            return data.isValid() &&
                   std::all_of(data.m_controlPoints.begin(), data.m_controlPoints.end(),
                               LC_OffsetSourceDetail::finite) &&
                   finite(data.m_focus) && finite(data.m_axis) && finite(data.m_vertex);
        } else if constexpr (std::is_same_v<T, LC_HyperbolaData>) {
            const double majorLength = std::hypot(data.majorP.x, data.majorP.y);
            return data.isValid() && finite(data.center) && finite(data.majorP) && std::isfinite(data.ratio) &&
                   data.ratio > 0.0 && std::isfinite(majorLength) && majorLength > 0.0 && std::isfinite(data.angle1) &&
                   std::isfinite(data.angle2) && data.angle1 != data.angle2 &&
                   std::max(std::abs(data.angle1), std::abs(data.angle2)) < 700.0;
        } else if constexpr (std::is_same_v<T, RS_LineData>) {
            return finite(data.startpoint) && finite(data.endpoint) &&
                   (data.startpoint.x != data.endpoint.x || data.startpoint.y != data.endpoint.y);
        } else if constexpr (std::is_same_v<T, RS_ArcData>) {
            return data.isValid() && finite(data.center) && std::isfinite(data.radius) && data.radius > 0.0 &&
                   std::isfinite(data.angle1) && std::isfinite(data.angle2);
        } else if constexpr (std::is_same_v<T, RS_CircleData>) {
            return data.isValid() && finite(data.center) && std::isfinite(data.radius) && data.radius > 0.0;
        } else {
            if (!finite(data.startpoint) || !finite(data.endpoint) || data.segments.empty() ||
                data.segments.size() > MaximumSourceItems) return false;
            const bool validSegments = std::all_of(data.segments.begin(), data.segments.end(), [](const auto& segment) {
                if (segment.valueless_by_exception()) return false;
                return std::visit([](const auto& value) {
                    using S = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<S, RS_LineData>)
                        return finite(value.startpoint) && finite(value.endpoint) &&
                               (value.startpoint.x != value.endpoint.x || value.startpoint.y != value.endpoint.y);
                    else
                        return value.isValid() && finite(value.center) && std::isfinite(value.radius) &&
                               value.radius > 0.0 && std::isfinite(value.angle1) && std::isfinite(value.angle2);
                }, segment);
            });
            if (!validSegments) return false;

            RS_Vector firstStart;
            RS_Vector previousEnd;
            RS_Vector lastStart;
            RS_Vector lastEnd;
            PolylineVertexBuckets uniqueVertices;
            double firstScale = 1.0;
            double previousScale = 1.0;
            double lastScale = 1.0;
            for (std::size_t i = 0; i < data.segments.size(); ++i) {
                RS_Vector start;
                RS_Vector end;
                if (!endpoints(data.segments[i], start, end)) return false;
                if (!insertUniqueVertex(uniqueVertices, start)) return false;
                const double scale = segmentScale(data.segments[i]);
                if (i == 0) {
                    firstStart = start;
                    firstScale = scale;
                } else if (!sameEndpoint(previousEnd, start,
                                         std::max(previousScale, scale))) {
                    return false;
                }
                previousEnd = end;
                previousScale = scale;
                lastStart = start;
                lastEnd = end;
                lastScale = scale;
            }
            if (!sameEndpoint(firstStart, data.startpoint, firstScale)) return false;
            if (data.closed) {
                if (!sameEndpoint(lastEnd, data.startpoint,
                                  std::max(lastScale, firstScale))) return false;
                if (!eraseVertex(uniqueVertices, firstStart) ||
                    !insertUniqueVertex(uniqueVertices, lastEnd)) return false;
                if (!sameEndpoint(data.endpoint, lastStart, lastScale) &&
                    !sameEndpoint(data.endpoint, lastEnd, lastScale)) return false;
            } else {
                if (!insertUniqueVertex(uniqueVertices, lastEnd) ||
                    !sameEndpoint(lastEnd, data.endpoint, lastScale)) return false;
            }
            return (allowSelfIntersectingPolyline && data.closed) || hasNoNonAdjacentSegmentIntersections(data);
        }
    }, value);
}

inline bool LC_OffsetSourceGeometry::isWellFormedOutput() const noexcept {
    using namespace LC_OffsetSourceDetail;
    if (value.valueless_by_exception()) return false;
    return std::visit([](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_ArcData>) {
            return data.isValid() && finite(data.center) && std::isfinite(data.radius) && data.radius > 0.0 &&
                   std::isfinite(data.angle1) && std::isfinite(data.angle2);
        } else if constexpr (std::is_same_v<T, RS_CircleData>) {
            return data.isValid() && finite(data.center) && std::isfinite(data.radius) && data.radius > 0.0;
        } else if constexpr (std::is_same_v<T, LC_OffsetPolylineData>) {
            if (!finite(data.startpoint) || !finite(data.endpoint) || data.segments.empty() ||
                data.segments.size() > MaximumSourceItems) return false;
            return std::all_of(data.segments.begin(), data.segments.end(), [](const auto& segment) {
                if (segment.valueless_by_exception()) return false;
                return std::visit([](const auto& value) noexcept {
                    using S = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<S, RS_LineData>)
                        return finite(value.startpoint) && finite(value.endpoint) &&
                               (value.startpoint.x != value.endpoint.x || value.startpoint.y != value.endpoint.y);
                    else
                        return value.isValid() && finite(value.center) && std::isfinite(value.radius) &&
                               value.radius > 0.0 && std::isfinite(value.angle1) && std::isfinite(value.angle2);
                }, segment);
            });
        } else {
            return false;
        }
    }, value);
}

inline std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeOutputEntity(RS_EntityContainer* parent) const {
    if (!isWellFormedOutput()) return nullptr;
    return makeEntityImpl(parent);
}

#endif
