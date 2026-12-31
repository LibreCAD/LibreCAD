/*
 * This file is part of LibreCAD.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "lc_offsetsource.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/geometry.hpp>
#include <boost/geometry/index/rtree.hpp>

#include "rs_information.h"
#include "drw_base.h"

namespace LC_OffsetSourceDetail {
namespace {
bool validOutputArc(const RS_ArcData& arc) noexcept {
    // Output arcs also carry cached rendering angles over the worker protocol.
    return arc.isValid() && arc.center.z == 0.0 && std::isfinite(arc.startAngleDegrees) &&
           std::isfinite(arc.otherAngleDegrees) && std::isfinite(arc.angularLength);
}

bool finitePoints(const std::vector<RS_Vector>& points) noexcept {
    return points.size() <= MaximumSourceItems &&
           std::all_of(points.begin(), points.end(), LC_OffsetSourceDetail::finite);
}

using PolylineVertexBuckets =
    std::map<std::tuple<int, std::int64_t, std::int64_t>, std::vector<RS_Vector>>;

int vertexScaleExponent(const RS_Vector& point) noexcept {
    const double scale = std::max({1.0, std::abs(point.x), std::abs(point.y)});
    int exponent = 0;
    std::frexp(scale, &exponent);
    return exponent;
}

double vertexBucketWidth(const int exponent) noexcept {
    return std::ldexp(128.0 * std::numeric_limits<double>::epsilon(), exponent);
}

std::int64_t vertexBucketCoordinate(const double coordinate, const double width) noexcept {
    return static_cast<std::int64_t>(std::floor(coordinate / width));
}

bool insertUniqueVertex(PolylineVertexBuckets& buckets, const RS_Vector& point) noexcept {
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

bool eraseVertex(PolylineVertexBuckets& buckets, const RS_Vector& point) noexcept {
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

double segmentScale(const LC_OffsetPolylineSegment& segment) noexcept {
    if (segment.valueless_by_exception()) return 1.0;
    return std::visit([](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_ArcData>)
            return std::isfinite(data.radius) ? std::max(1.0, data.radius) : 1.0;
        return 1.0;
    }, segment);
}

bool endpoints(const LC_OffsetPolylineSegment& segment, RS_Vector& start,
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
} // namespace

constexpr double MinimumAdjacentFitPointChordRatio = 5.0e-5;

bool fitPointChordsWellConditioned(const LC_SplinePointsData& data) noexcept {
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
} // namespace LC_OffsetSourceDetail

namespace {
namespace bg = boost::geometry;
namespace bgi = boost::geometry::index;

using IndexPoint = bg::model::point<double, 2, bg::cs::cartesian>;
using IndexBox = bg::model::box<IndexPoint>;
using IndexValue = std::pair<IndexBox, std::size_t>;
using SegmentIndex = bgi::rtree<IndexValue, bgi::quadratic<16>>;

IndexBox segmentBounds(const LC_OffsetPolylineSegment& segment) {
    return std::visit([](const auto& data) {
        using T = std::decay_t<decltype(data)>;
        RS_Vector min;
        RS_Vector max;
        if constexpr (std::is_same_v<T, RS_LineData>) {
            const RS_Line line{nullptr, data};
            min = line.getMin();
            max = line.getMax();
        } else {
            const RS_Arc arc{nullptr, data};
            min = arc.getMin();
            max = arc.getMax();
        }
        return IndexBox{IndexPoint{min.x, min.y}, IndexPoint{max.x, max.y}};
    }, segment);
}

RS_VectorSolutions segmentIntersections(const LC_OffsetPolylineSegment& lhs,
                                        const LC_OffsetPolylineSegment& rhs) {
    return std::visit([](const auto& first, const auto& second) {
        using A = std::decay_t<decltype(first)>;
        using B = std::decay_t<decltype(second)>;
        if constexpr (std::is_same_v<A, RS_LineData> && std::is_same_v<B, RS_LineData>) {
            const RS_Line a{nullptr, first};
            const RS_Line b{nullptr, second};
            return RS_Information::getIntersectionLineLine(&a, &b);
        } else if constexpr (std::is_same_v<A, RS_LineData>) {
            const RS_Line a{nullptr, first};
            const RS_Arc b{nullptr, second};
            return RS_Information::getIntersectionLineArc(&a, &b);
        } else if constexpr (std::is_same_v<B, RS_LineData>) {
            const RS_Arc a{nullptr, first};
            const RS_Line b{nullptr, second};
            return RS_Information::getIntersectionLineArc(&b, &a);
        } else {
            const RS_Arc a{nullptr, first};
            const RS_Arc b{nullptr, second};
            return RS_Information::getIntersectionArcArc(&a, &b);
        }
    }, lhs, rhs);
}

std::optional<RS_VectorSolutions> lineLineIntersections(const RS_LineData& lhs,
                                                        const RS_LineData& rhs) noexcept {
    const double rx = lhs.endpoint.x - lhs.startpoint.x;
    const double ry = lhs.endpoint.y - lhs.startpoint.y;
    const double sx = rhs.endpoint.x - rhs.startpoint.x;
    const double sy = rhs.endpoint.y - rhs.startpoint.y;
    const double qx = rhs.startpoint.x - lhs.startpoint.x;
    const double qy = rhs.startpoint.y - lhs.startpoint.y;
    const double scale = std::max({std::abs(rx), std::abs(ry), std::abs(sx),
                                   std::abs(sy), std::abs(qx), std::abs(qy)});
    if (!std::isfinite(scale) || scale <= 0.0) return std::nullopt;

    const double nrx = rx / scale;
    const double nry = ry / scale;
    const double nsx = sx / scale;
    const double nsy = sy / scale;
    const double nqx = qx / scale;
    const double nqy = qy / scale;
    const double denominator = nrx * nsy - nry * nsx;
    const double denominatorTolerance = 256.0 * std::numeric_limits<double>::epsilon() *
        std::hypot(nrx, nry) * std::hypot(nsx, nsy);
    if (!std::isfinite(denominator) || !std::isfinite(denominatorTolerance))
        return std::nullopt;
    if (std::abs(denominator) <= denominatorTolerance) {
        if (denominator == 0.0) return RS_VectorSolutions{};
        return std::nullopt;
    }

    const double firstParameter = (nqx * nsy - nqy * nsx) / denominator;
    if (!std::isfinite(firstParameter)) return std::nullopt;
    const RS_Vector point{lhs.startpoint.x + rx * firstParameter,
                          lhs.startpoint.y + ry * firstParameter};
    if (!LC_OffsetSourceDetail::finite(point)) return std::nullopt;
    return RS_VectorSolutions{point};
}

std::optional<RS_VectorSolutions> lineArcIntersections(const RS_LineData& line,
                                                       const RS_ArcData& arc) noexcept {
    const double dx = line.endpoint.x - line.startpoint.x;
    const double dy = line.endpoint.y - line.startpoint.y;
    const double qx = arc.center.x - line.startpoint.x;
    const double qy = arc.center.y - line.startpoint.y;
    const double coordinateScale = std::max({1.0, std::abs(line.startpoint.x),
        std::abs(line.startpoint.y), std::abs(line.endpoint.x), std::abs(line.endpoint.y),
        std::abs(arc.center.x), std::abs(arc.center.y), arc.radius});
    const double coordinateTolerance = 128.0 * std::numeric_limits<double>::epsilon() *
                                       coordinateScale;
    if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(qx) ||
        !std::isfinite(qy) || !std::isfinite(arc.radius) || arc.radius <= 0.0 ||
        !std::isfinite(coordinateTolerance)) return std::nullopt;

    const double scale = std::max({std::abs(dx), std::abs(dy), std::abs(qx),
                                   std::abs(qy), arc.radius});
    if (!std::isfinite(scale) || scale <= 0.0) return std::nullopt;
    const double sx = dx / scale;
    const double sy = dy / scale;
    const double cx = qx / scale;
    const double cy = qy / scale;
    const double radius = arc.radius / scale;
    const double lengthSquared = sx * sx + sy * sy;
    if (!std::isfinite(lengthSquared) || lengthSquared <= 0.0) return std::nullopt;

    const double projection = (cx * sx + cy * sy) / lengthSquared;
    const double perpendicularX = cx - projection * sx;
    const double perpendicularY = cy - projection * sy;
    const double perpendicularSquared = perpendicularX * perpendicularX +
                                        perpendicularY * perpendicularY;
    const double radiusSquared = radius * radius;
    const double discriminant = radiusSquared - perpendicularSquared;
    const double discriminantTolerance = 256.0 * std::numeric_limits<double>::epsilon() *
        std::max({radiusSquared, perpendicularSquared,
                  std::numeric_limits<double>::min()});
    if (!std::isfinite(projection) || !std::isfinite(perpendicularSquared) ||
        !std::isfinite(discriminant) || !std::isfinite(discriminantTolerance))
        return std::nullopt;
    if (discriminant < -discriminantTolerance) return RS_VectorSolutions{};

    const auto pointAt = [&](const double parameter) -> std::optional<RS_Vector> {
        const RS_Vector point{line.startpoint.x + dx * parameter,
                              line.startpoint.y + dy * parameter};
        if (!LC_OffsetSourceDetail::finite(point)) return std::nullopt;
        return point;
    };
    if (discriminant <= discriminantTolerance) {
        auto tangent = pointAt(projection);
        if (!tangent) return std::nullopt;
        return RS_VectorSolutions{*tangent};
    }

    const double root = std::sqrt(discriminant / lengthSquared);
    if (!std::isfinite(root)) return std::nullopt;
    auto first = pointAt(projection - root);
    auto second = pointAt(projection + root);
    if (!first || !second) return std::nullopt;
    return RS_VectorSolutions{*first, *second};
}

std::optional<RS_VectorSolutions> arcArcIntersections(const RS_ArcData& lhs,
                                                     const RS_ArcData& rhs) noexcept {
    const double dx = rhs.center.x - lhs.center.x;
    const double dy = rhs.center.y - lhs.center.y;
    const double centerDistance = std::hypot(dx, dy);
    const double coordinateScale = std::max({1.0, std::abs(lhs.center.x),
        std::abs(lhs.center.y), std::abs(rhs.center.x), std::abs(rhs.center.y),
        lhs.radius, rhs.radius});
    const double coordinateTolerance = 128.0 * std::numeric_limits<double>::epsilon() *
                                       coordinateScale;
    if (!std::isfinite(centerDistance) || !std::isfinite(coordinateTolerance))
        return std::nullopt;

    const double scale = std::max({lhs.radius, rhs.radius, centerDistance});
    if (!std::isfinite(scale) || scale <= 0.0) return std::nullopt;
    const double r1 = lhs.radius / scale;
    const double r2 = rhs.radius / scale;
    const double distance = centerDistance / scale;
    const double tolerance = coordinateTolerance / scale;
    if (!std::isfinite(tolerance)) return std::nullopt;
    if (centerDistance <= coordinateTolerance) {
        const double radiusDifference = std::abs(lhs.radius - rhs.radius);
        // The caller has already rejected overlapping coincident arc spans.
        // Treat roundoff-sized center/radius differences as the same circle;
        // otherwise valid adjacent bulges from one circle become indeterminate.
        if (radiusDifference <= coordinateTolerance)
            return RS_VectorSolutions{};
        if (radiusDifference > centerDistance + coordinateTolerance) return RS_VectorSolutions{};
        return std::nullopt;
    }
    if (distance > r1 + r2 + tolerance ||
        distance < std::abs(r1 - r2) - tolerance) return RS_VectorSolutions{};

    // Scale before squaring to keep very large circle radii in range.
    const double along = (r1 - r2) * (r1 + r2) + distance * distance;
    const double alongCenter = along / (2.0 * distance);
    const double heightSquared = r1 * r1 - alongCenter * alongCenter;
    const double squareTolerance = 256.0 * std::numeric_limits<double>::epsilon() *
        std::max({r1 * r1, r2 * r2, alongCenter * alongCenter,
                  std::numeric_limits<double>::min()});
    if (!std::isfinite(alongCenter) || !std::isfinite(heightSquared) ||
        !std::isfinite(squareTolerance)) return std::nullopt;
    if (heightSquared < -squareTolerance) return RS_VectorSolutions{};

    const double projection = alongCenter / distance;
    const double height = scale * std::sqrt(std::max(0.0, heightSquared));
    const double normalX = -dy / centerDistance;
    const double normalY = dx / centerDistance;
    const RS_Vector base{lhs.center.x + dx * projection,
                         lhs.center.y + dy * projection};
    const RS_Vector offset{normalX * height, normalY * height};
    if (!LC_OffsetSourceDetail::finite(base) ||
        !LC_OffsetSourceDetail::finite(offset)) return std::nullopt;
    if (heightSquared <= squareTolerance) return RS_VectorSolutions{base};
    const RS_Vector first = base + offset;
    const RS_Vector second = base - offset;
    if (!LC_OffsetSourceDetail::finite(first) ||
        !LC_OffsetSourceDetail::finite(second)) return std::nullopt;
    return RS_VectorSolutions{first, second};
}

std::optional<RS_VectorSolutions> intersectionsOnSegments(
    const LC_OffsetPolylineSegment& lhs, const LC_OffsetPolylineSegment& rhs) {
    RS_VectorSolutions points;
    if (const auto* firstLine = std::get_if<RS_LineData>(&lhs)) {
        if (const auto* secondLine = std::get_if<RS_LineData>(&rhs)) {
            auto intersections = lineLineIntersections(*firstLine, *secondLine);
            if (!intersections) return std::nullopt;
            points = std::move(*intersections);
        } else if (const auto* secondArc = std::get_if<RS_ArcData>(&rhs)) {
            auto intersections = lineArcIntersections(*firstLine, *secondArc);
            if (!intersections) return std::nullopt;
            points = std::move(*intersections);
        }
    } else if (const auto* firstArc = std::get_if<RS_ArcData>(&lhs)) {
        if (const auto* secondLine = std::get_if<RS_LineData>(&rhs)) {
            auto intersections = lineArcIntersections(*secondLine, *firstArc);
            if (!intersections) return std::nullopt;
            points = std::move(*intersections);
        } else if (const auto* secondArc = std::get_if<RS_ArcData>(&rhs)) {
            auto intersections = arcArcIntersections(*firstArc, *secondArc);
            if (!intersections) return std::nullopt;
            points = std::move(*intersections);
        }
    } else {
        points = segmentIntersections(lhs, rhs);
    }
    RS_VectorSolutions onSegments;
    const double scale = std::visit([](const auto& first, const auto& second) {
        const auto pointScale = [](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, RS_LineData>)
                return std::max({1.0, std::abs(item.startpoint.x), std::abs(item.startpoint.y),
                                 std::abs(item.endpoint.x), std::abs(item.endpoint.y)});
            else
                return std::max({1.0, std::abs(item.center.x), std::abs(item.center.y), item.radius});
        };
        return std::max(pointScale(first), pointScale(second));
    }, lhs, rhs);
    const double tolerance = 128.0 * std::numeric_limits<double>::epsilon() * scale;
    std::visit([&](const auto& first, const auto& second) {
        using A = std::decay_t<decltype(first)>;
        using B = std::decay_t<decltype(second)>;
        if constexpr (std::is_same_v<A, RS_LineData> && std::is_same_v<B, RS_LineData>) {
            const RS_Line a{nullptr, first};
            const RS_Line b{nullptr, second};
            for (const RS_Vector& point : points)
                if (a.isPointOnEntity(point, tolerance) && b.isPointOnEntity(point, tolerance))
                    onSegments.push_back(point);
        } else if constexpr (std::is_same_v<A, RS_LineData>) {
            const RS_Line a{nullptr, first};
            const RS_Arc b{nullptr, second};
            for (const RS_Vector& point : points)
                if (a.isPointOnEntity(point, tolerance) && b.isPointOnEntity(point, tolerance))
                    onSegments.push_back(point);
        } else if constexpr (std::is_same_v<B, RS_LineData>) {
            const RS_Arc a{nullptr, first};
            const RS_Line b{nullptr, second};
            for (const RS_Vector& point : points)
                if (a.isPointOnEntity(point, tolerance) && b.isPointOnEntity(point, tolerance))
                    onSegments.push_back(point);
        } else {
            const RS_Arc a{nullptr, first};
            const RS_Arc b{nullptr, second};
            for (const RS_Vector& point : points)
                if (a.isPointOnEntity(point, tolerance) && b.isPointOnEntity(point, tolerance))
                    onSegments.push_back(point);
        }
    }, lhs, rhs);
    return onSegments;
}

bool collinearLinesOverlap(const RS_LineData& lhs, const RS_LineData& rhs) noexcept {
    const double ax = lhs.endpoint.x - lhs.startpoint.x;
    const double ay = lhs.endpoint.y - lhs.startpoint.y;
    const double bx = rhs.endpoint.x - rhs.startpoint.x;
    const double by = rhs.endpoint.y - rhs.startpoint.y;
    const double lengthA = std::hypot(ax, ay);
    const double lengthB = std::hypot(bx, by);
    const double scale = std::max({1.0, lengthA, lengthB,
                                   std::abs(lhs.startpoint.x), std::abs(lhs.startpoint.y),
                                   std::abs(rhs.startpoint.x), std::abs(rhs.startpoint.y)});
    const double tolerance = 128.0 * std::numeric_limits<double>::epsilon() * scale;
    const double crossDirections = ax * by - ay * bx;
    const double crossOffset = (rhs.startpoint.x - lhs.startpoint.x) * ay -
                               (rhs.startpoint.y - lhs.startpoint.y) * ax;
    if (!std::isfinite(tolerance) || !std::isfinite(crossDirections) ||
        !std::isfinite(crossOffset)) return true;
    if (std::abs(crossDirections) > tolerance * std::max(lengthA, lengthB) ||
        std::abs(crossOffset) > tolerance * lengthA) return false;

    if (std::abs(ax) >= std::abs(ay)) {
        const double low = std::max(std::min(lhs.startpoint.x, lhs.endpoint.x),
                                    std::min(rhs.startpoint.x, rhs.endpoint.x));
        const double high = std::min(std::max(lhs.startpoint.x, lhs.endpoint.x),
                                     std::max(rhs.startpoint.x, rhs.endpoint.x));
        return high - low > tolerance;
    }
    const double low = std::max(std::min(lhs.startpoint.y, lhs.endpoint.y),
                                std::min(rhs.startpoint.y, rhs.endpoint.y));
    const double high = std::min(std::max(lhs.startpoint.y, lhs.endpoint.y),
                                 std::max(rhs.startpoint.y, rhs.endpoint.y));
    return high - low > tolerance;
}

bool lineSegmentsStrictlySeparated(const RS_LineData& lhs,
                                   const RS_LineData& rhs) noexcept {
    const long double coordinateScale = std::max({1.0L,
        std::abs(static_cast<long double>(lhs.startpoint.x)),
        std::abs(static_cast<long double>(lhs.startpoint.y)),
        std::abs(static_cast<long double>(lhs.endpoint.x)),
        std::abs(static_cast<long double>(lhs.endpoint.y)),
        std::abs(static_cast<long double>(rhs.startpoint.x)),
        std::abs(static_cast<long double>(rhs.startpoint.y)),
        std::abs(static_cast<long double>(rhs.endpoint.x)),
        std::abs(static_cast<long double>(rhs.endpoint.y))});
    const long double coordinateTolerance =
        128.0L * std::numeric_limits<double>::epsilon() * coordinateScale;
    const auto endpointsStrictlyOnOneSide = [coordinateTolerance](
        const RS_LineData& line, const RS_Vector& first, const RS_Vector& second) noexcept {
        const long double dx = static_cast<long double>(line.endpoint.x) - line.startpoint.x;
        const long double dy = static_cast<long double>(line.endpoint.y) - line.startpoint.y;
        const long double firstX = static_cast<long double>(first.x) - line.startpoint.x;
        const long double firstY = static_cast<long double>(first.y) - line.startpoint.y;
        const long double secondX = static_cast<long double>(second.x) - line.startpoint.x;
        const long double secondY = static_cast<long double>(second.y) - line.startpoint.y;
        const long double firstSide = dx * firstY - dy * firstX;
        const long double secondSide = dx * secondY - dy * secondX;
        const long double sideTolerance = coordinateTolerance * std::hypot(dx, dy);
        return std::isfinite(firstSide) && std::isfinite(secondSide) &&
               std::isfinite(sideTolerance) &&
               ((firstSide > sideTolerance && secondSide > sideTolerance) ||
                (firstSide < -sideTolerance && secondSide < -sideTolerance));
    };
    return endpointsStrictlyOnOneSide(lhs, rhs.startpoint, rhs.endpoint) ||
           endpointsStrictlyOnOneSide(rhs, lhs.startpoint, lhs.endpoint);
}

bool coincidentArcSpansOverlap(const RS_ArcData& lhs, const RS_ArcData& rhs) noexcept {
    constexpr double TwoPi = 2.0 * M_PI;
    const double scale = std::max({1.0, std::abs(lhs.center.x), std::abs(lhs.center.y),
        std::abs(rhs.center.x), std::abs(rhs.center.y), lhs.radius, rhs.radius});
    const double geometryTolerance = 128.0 * std::numeric_limits<double>::epsilon() * scale;
    const double centerDistance = std::hypot(lhs.center.x - rhs.center.x,
                                             lhs.center.y - rhs.center.y);
    if (!std::isfinite(geometryTolerance) || !std::isfinite(centerDistance)) return true;
    if (centerDistance > geometryTolerance ||
        std::abs(lhs.radius - rhs.radius) > geometryTolerance) return false;

    struct AngularIntervals {
        std::array<std::pair<double, double>, 2> values{};
        std::size_t count = 0;
    };
    const auto intervals = [=](const RS_ArcData& arc) noexcept {
        AngularIntervals result;
        const double start = arc.reversed ? arc.angle2 : arc.angle1;
        const double end = arc.reversed ? arc.angle1 : arc.angle2;
        const double rawSweep = end - start;
        if (!std::isfinite(rawSweep)) {
            result.count = 2;
            result.values = {{{0.0, TwoPi}, {0.0, 0.0}}};
            return result;
        }
        double normalizedStart = std::fmod(start, TwoPi);
        if (normalizedStart < 0.0) normalizedStart += TwoPi;
        double sweep = std::fmod(rawSweep, TwoPi);
        if (sweep < 0.0) sweep += TwoPi;
        const double finish = normalizedStart + sweep;
        if (finish <= TwoPi) {
            result.values[0] = {normalizedStart, finish};
            result.count = 1;
        } else {
            result.values[0] = {normalizedStart, TwoPi};
            result.values[1] = {0.0, finish - TwoPi};
            result.count = 2;
        }
        return result;
    };
    const AngularIntervals first = intervals(lhs);
    const AngularIntervals second = intervals(rhs);
    const double angularTolerance = std::max(
        128.0 * std::numeric_limits<double>::epsilon(),
        geometryTolerance / std::max(std::numeric_limits<double>::min(),
                                     std::min(lhs.radius, rhs.radius)));
    if (!std::isfinite(angularTolerance) || angularTolerance >= TwoPi) return true;
    for (std::size_t i = 0; i < first.count; ++i) {
        for (std::size_t j = 0; j < second.count; ++j) {
            const double overlap = std::min(first.values[i].second, second.values[j].second) -
                                   std::max(first.values[i].first, second.values[j].first);
            if (overlap > angularTolerance) return true;
        }
    }
    return false;
}

bool segmentsIntersectOnlyAtJoin(const LC_OffsetPolylineData& data,
                                 const std::size_t first,
                                 const std::size_t second) {
    const bool sequential = second == first + 1;
    const bool closedSeam = data.closed && first == 0 && second + 1 == data.segments.size();
    if (const auto* lineA = std::get_if<RS_LineData>(&data.segments[first])) {
        if (const auto* lineB = std::get_if<RS_LineData>(&data.segments[second]);
            lineB) {
            if (collinearLinesOverlap(*lineA, *lineB)) return false;
            if (lineSegmentsStrictlySeparated(*lineA, *lineB)) return true;
        }
    }
    if (const auto* arcA = std::get_if<RS_ArcData>(&data.segments[first])) {
        if (const auto* arcB = std::get_if<RS_ArcData>(&data.segments[second]);
            arcB && coincidentArcSpansOverlap(*arcA, *arcB)) return false;
    }
    if ((sequential || closedSeam) &&
        std::holds_alternative<RS_LineData>(data.segments[first]) &&
        std::holds_alternative<RS_LineData>(data.segments[second])) return true;
    const auto foundIntersections = intersectionsOnSegments(data.segments[first],
                                                             data.segments[second]);
    if (!foundIntersections) return false;
    const auto& intersections = *foundIntersections;
    if (intersections.empty()) return true;
    if (!sequential && !closedSeam) return false;

    RS_Vector firstStart;
    RS_Vector firstEnd;
    RS_Vector otherStart;
    RS_Vector otherEnd;
    if (!LC_OffsetSourceDetail::endpoints(data.segments[first], firstStart, firstEnd) ||
        !LC_OffsetSourceDetail::endpoints(data.segments[second], otherStart, otherEnd)) return false;
    const auto atJoin = [&](const RS_Vector& point, const RS_Vector& shared) {
        const double geometryScale = std::max({1.0, std::abs(shared.x), std::abs(shared.y),
            LC_OffsetSourceDetail::segmentScale(data.segments[first]),
            LC_OffsetSourceDetail::segmentScale(data.segments[second])});
        const double joinTolerance = 8192.0 * std::numeric_limits<double>::epsilon() * geometryScale;
        return std::isfinite(joinTolerance) &&
               std::hypot(point.x - shared.x, point.y - shared.y) <= joinTolerance;
    };
    // Two children of a closed polyline are neighbours at both ends. The
    // overlap checks above still exclude retracing either lines or arcs.
    return std::all_of(intersections.begin(), intersections.end(), [&](const RS_Vector& point) {
        return (sequential && atJoin(point, firstEnd)) || (closedSeam && atJoin(point, firstStart));
    });
}
}

namespace LC_OffsetSourceDetail {
template<std::size_t N>
static bool hasProjectionMarker(const RS_Entity& entity,
                                const std::array<std::string_view, N>& markers) noexcept {
    for (const auto& value : entity.getDrwExtData()) {
        if (!value) return true;
        if (value->code() != 1001) continue;
        if (value->type() != DRW_Variant::STRING || value->c_str() == nullptr)
            return true;
        const std::string_view app{value->c_str()};
        for (const auto marker : markers) {
            if (app.size() == marker.size() &&
                std::equal(app.begin(), app.end(), marker.begin(),
                           [](unsigned char lhs, unsigned char rhs) {
                               return std::tolower(lhs) == std::tolower(rhs);
                           }))
                return true;
        }
    }
    return false;
}

bool hasUnsupportedProjectionProvenance(const RS_Entity& entity) noexcept {
    static constexpr std::array<std::string_view, 2> markers{
        "LibreCAD_CONIC_OCS", "LibreCAD_POLYLINE_OCS"};
    static constexpr std::array<std::string_view, 5> polylineMarkers{
        "LibreCAD_POLYLINE_MESH", "LibreCAD_POLYLINE_PFACE",
        "LibreCAD_MLINE", "LibreCAD_UNDERLAY", "LibreCAD_POLYLINE_3D"};
    return hasProjectionMarker(entity, markers) ||
           (entity.rtti() == RS2::EntityPolyline && hasProjectionMarker(entity, polylineMarkers));
}

bool hasUnsupportedPolylineProjectionProvenance(const RS_Polyline& polyline) noexcept {
    if (hasUnsupportedProjectionProvenance(polyline)) return true;
    // Capturing or reorienting a child copies only its geometry, losing its XData.
    for (const auto* child : polyline) {
        if (!child || hasUnsupportedProjectionProvenance(*child)) return true;
    }
    return false;
}

bool hasNoNonAdjacentSegmentIntersections(const LC_OffsetPolylineData& data) noexcept {
    constexpr std::size_t MaximumCandidatePairsPerSegment = 64;
    try {
        SegmentIndex index;
        std::vector<IndexValue> candidates;
        std::size_t candidateCount = 0;
        const std::size_t candidateLimit = MaximumCandidatePairsPerSegment * data.segments.size();
        for (std::size_t current = 0; current < data.segments.size(); ++current) {
            const IndexBox bounds = segmentBounds(data.segments[current]);
            if (!std::isfinite(bg::get<bg::min_corner, 0>(bounds)) ||
                !std::isfinite(bg::get<bg::min_corner, 1>(bounds)) ||
                !std::isfinite(bg::get<bg::max_corner, 0>(bounds)) ||
                !std::isfinite(bg::get<bg::max_corner, 1>(bounds))) return false;
            candidates.clear();
            index.query(bgi::intersects(bounds), std::back_inserter(candidates));
            for (const auto& candidate : candidates) {
                if (++candidateCount > candidateLimit ||
                    !segmentsIntersectOnlyAtJoin(data, candidate.second, current)) return false;
            }
            index.insert({bounds, current});
        }
    } catch (...) {
        return false;
    }
    return true;
}
}

LC_OffsetSourceGeometry::Kind LC_OffsetSourceGeometry::kind() const noexcept {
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

bool LC_OffsetSourceGeometry::supportsArea() const noexcept {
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

std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::capture(const RS_Entity& entity) {
    return captureImpl(entity, false);
}

std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::captureForGeneration(
    const RS_Entity& entity) {
    return captureImpl(entity, true);
}

std::optional<LC_OffsetSourceGeometry> LC_OffsetSourceGeometry::captureImpl(
    const RS_Entity& entity, const bool allowSelfIntersectingPolyline) {
    if (entity.rtti() != RS2::EntityPolyline && LC_OffsetSourceDetail::hasUnsupportedProjectionProvenance(entity))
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

std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeEntity(RS_EntityContainer* parent) const {
    if (!isWellFormed()) return nullptr;
    return makeEntityImpl(parent);
}

std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeGenerationEntity(
    RS_EntityContainer* parent) const {
    if (!isWellFormedForGeneration()) return nullptr;
    return makeEntityImpl(parent);
}

std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeEntityImpl(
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

bool LC_OffsetSourceGeometry::isWellFormed() const noexcept {
    return isWellFormedImpl(false);
}

bool LC_OffsetSourceGeometry::isWellFormedForGeneration() const noexcept {
    return isWellFormedImpl(true);
}

bool LC_OffsetSourceGeometry::isWellFormedImpl(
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

bool LC_OffsetSourceGeometry::isWellFormedOutput() const noexcept {
    using namespace LC_OffsetSourceDetail;
    if (value.valueless_by_exception()) return false;
    return std::visit([](const auto& data) noexcept {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, RS_ArcData>) {
            return validOutputArc(data);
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
                        return validOutputArc(value);
                }, segment);
            });
        } else {
            return false;
        }
    }, value);
}

std::unique_ptr<RS_Entity> LC_OffsetSourceGeometry::makeOutputEntity(RS_EntityContainer* parent) const {
    if (!isWellFormedOutput()) return nullptr;
    return makeEntityImpl(parent);
}
