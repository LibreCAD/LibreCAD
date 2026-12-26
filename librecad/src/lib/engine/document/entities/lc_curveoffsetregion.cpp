/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Region offsets: convex polylines, winding, restricted sources and the region boundary.

#include "lc_curveoffsetengine.h"
#include "lc_curveoffsetinternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>
#include "lc_curvejet.h"
#include "lc_offsetsource.h"
#include "rs_line.h"

namespace LC_CurveOffsetInternal {

/** Circles, one closed branch each on [0, 2 pi]. */
class CircleCurves final : public LC_ParametricCurves {
public:
    CircleCurves(std::vector<RS_Vector> centres, const double radius)
        : m_centres{std::move(centres)},
          m_radius{radius} {
        for (size_t b = 0; b < m_centres.size(); ++b) {
            m_segments.push_back({b, 0.0, 2.0 * M_PI});
        }
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_centres.size();
    }

    std::ptrdiff_t next(const std::size_t branch) const override {
        return static_cast<std::ptrdiff_t>(branch);
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        point = m_centres[segment] + RS_Vector{std::cos(t), std::sin(t)} * m_radius;
        derivative = RS_Vector{-std::sin(t), std::cos(t)} * m_radius;
        return true;
    }

    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        const LC_Interval r = LC_Interval::point(m_radius);
        const LC_Interval c = boundCos(a, b);
        const LC_Interval s = boundCos(a - 0.5 * M_PI, b - 0.5 * M_PI); // sin t = cos(t - pi/2)
        const LC_Interval pad = LC_Interval::hull(-8.0 * g_eps, 8.0 * g_eps);
        x = LC_Interval::point(m_centres[segment].x) + r * (c + pad);
        y = LC_Interval::point(m_centres[segment].y) + r * (s + pad);
        dx = -(r * (s + pad));
        dy = r * (c + pad);
        return true;
    }

private:
    std::vector<RS_Vector> m_centres;
    double m_radius;
    std::vector<LC_ParametricSegment> m_segments;
};


// A convex polygon's erosion is the intersection of its inward-shifted edge
// half-planes. Build the miter cycle directly and certify its ordered convex
// boundary; each cycle edge lies on its corresponding shifted support line.
std::optional<LC_CurveOffsetStatus> erodeStrictlyConvexPolyline(
    const std::vector<RS_Vector>& vertices, const std::vector<double>& breaks, const double magnitude,
    const LC_CurveOffsetOptions& options, const LC_OffsetSourceBudget& budget,
    std::vector<LC_OffsetBranch>& cycles) {
    const std::size_t count = vertices.size();
    if (count < 3 || breaks.size() != count + 1) return std::nullopt;

    long double twiceArea = 0.0L;
    for (std::size_t i = 0; i < count; ++i) {
        const RS_Vector a = vertices[i] - vertices.front();
        const RS_Vector b = vertices[(i + 1) % count] - vertices.front();
        twiceArea += static_cast<long double>(a.x) * b.y - static_cast<long double>(a.y) * b.x;
    }
    if (!std::isfinite(static_cast<double>(twiceArea)) || twiceArea == 0.0L) return std::nullopt;
    const double orientation = twiceArea > 0.0L ? 1.0 : -1.0;

    std::vector<RS_Vector> directions(count);
    std::vector<RS_Vector> inwardNormals(count);
    std::vector<double> lengths(count);
    for (std::size_t i = 0; i < count; ++i) {
        directions[i] = vertices[(i + 1) % count] - vertices[i];
        lengths[i] = directions[i].magnitude();
        if (!(lengths[i] > options.tolerance.classification) || !std::isfinite(lengths[i])) {
            return LC_CurveOffsetStatus::AmbiguousTopology;
        }
        inwardNormals[i] = orientation > 0.0
                               ? RS_Vector{-directions[i].y, directions[i].x} / lengths[i]
                               : RS_Vector{directions[i].y, -directions[i].x} / lengths[i];
    }
    int turnSign = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const RS_Vector next = directions[(i + 1) % count];
        const long double turn = static_cast<long double>(directions[i].x) * next.y -
                                 static_cast<long double>(directions[i].y) * next.x;
        const long double threshold = 128.0L * std::numeric_limits<double>::epsilon() *
                                      static_cast<long double>(lengths[i]) * lengths[(i + 1) % count];
        if (std::abs(turn) <= threshold) return std::nullopt;
        const int sign = turn > 0.0L ? 1 : -1;
        if (turnSign != 0 && sign != turnSign) return std::nullopt;
        turnSign = sign;
    }
    if (turnSign != (orientation > 0.0 ? 1 : -1)) return std::nullopt;

    const double residualTolerance = options.tolerance.requestedGeometry + options.tolerance.classification;
    std::vector<RS_Vector> miters(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t previous = (i + count - 1) % count;
        const RS_Vector previousShift = vertices[i] + inwardNormals[previous] * magnitude;
        const RS_Vector nextShift = vertices[i] + inwardNormals[i] * magnitude;
        const long double denominator = static_cast<long double>(directions[previous].x) * directions[i].y -
                                        static_cast<long double>(directions[previous].y) * directions[i].x;
        if (denominator == 0.0L) return LC_CurveOffsetStatus::AmbiguousTopology;
        const RS_Vector delta = nextShift - previousShift;
        const long double parameter = (static_cast<long double>(delta.x) * directions[i].y -
                                       static_cast<long double>(delta.y) * directions[i].x) /
                                      denominator;
        miters[i] = previousShift + directions[previous] * static_cast<double>(parameter);
        if (!isFinite(miters[i])) return LC_CurveOffsetStatus::AmbiguousTopology;

        const double previousProjection =
            dot(miters[i] - vertices[previous], directions[previous]) / dot(directions[previous], directions[previous]);
        const double nextProjection = dot(miters[i] - vertices[i], directions[i]) / dot(directions[i], directions[i]);
        const double previousSlack = residualTolerance / lengths[previous];
        const double nextSlack = residualTolerance / lengths[i];
        if (previousProjection < -previousSlack || previousProjection > 1.0 + previousSlack ||
            nextProjection < -nextSlack || nextProjection > 1.0 + nextSlack ||
            std::abs(dot(miters[i] - previousShift, inwardNormals[previous])) > residualTolerance ||
            std::abs(dot(miters[i] - nextShift, inwardNormals[i])) > residualTolerance) {
            return LC_CurveOffsetStatus::SingularOffset;
        }
    }

    LC_OffsetPolylineData miterPolygon;
    miterPolygon.startpoint = miters.front();
    miterPolygon.endpoint = miters.front();
    miterPolygon.closed = true;
    miterPolygon.segments.reserve(count);
    int miterTurnSign = 0;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const RS_Vector direction = miters[(edge + 1) % count] - miters[edge];
        const RS_Vector next = miters[(edge + 2) % count] - miters[(edge + 1) % count];
        const double directionLength = direction.magnitude();
        const double nextLength = next.magnitude();
        if (!(directionLength > residualTolerance) || !(nextLength > residualTolerance) ||
            !std::isfinite(directionLength) || !std::isfinite(nextLength)) {
            return LC_CurveOffsetStatus::SingularOffset;
        }
        const long double turn = static_cast<long double>(direction.x) * next.y -
                                 static_cast<long double>(direction.y) * next.x;
        const long double threshold = 128.0L * std::numeric_limits<double>::epsilon() *
                                      static_cast<long double>(directionLength) * nextLength;
        if (std::abs(turn) <= threshold) return LC_CurveOffsetStatus::SingularOffset;
        const int sign = turn > 0.0L ? 1 : -1;
        if (sign != (orientation > 0.0 ? 1 : -1) ||
            (miterTurnSign != 0 && sign != miterTurnSign)) {
            return LC_CurveOffsetStatus::SingularOffset;
        }
        miterTurnSign = sign;
        miterPolygon.segments.emplace_back(RS_LineData{miters[edge], miters[(edge + 1) % count]});
    }
    if (!LC_OffsetSourceDetail::hasNoNonAdjacentSegmentIntersections(miterPolygon)) {
        return LC_CurveOffsetStatus::AmbiguousTopology;
    }
    for (std::size_t edge = 0; edge < count; ++edge) {
        const double lengthSquared = dot(directions[edge], directions[edge]);
        const double start = dot(miters[edge] - vertices[edge], directions[edge]) / lengthSquared;
        const double end = dot(miters[(edge + 1) % count] - vertices[edge], directions[edge]) / lengthSquared;
        if (!(end > start + residualTolerance / lengths[edge])) {
            return LC_CurveOffsetStatus::SingularOffset;
        }
    }

    long double erodedArea = 0.0L;
    for (std::size_t i = 0; i < count; ++i) {
        const RS_Vector a = miters[i] - miters.front();
        const RS_Vector b = miters[(i + 1) % count] - miters.front();
        erodedArea += static_cast<long double>(a.x) * b.y - static_cast<long double>(a.y) * b.x;
    }
    if (!std::isfinite(static_cast<double>(erodedArea)) || orientation * erodedArea <= 0.0L) {
        return LC_CurveOffsetStatus::SingularOffset;
    }

    if (count > budget.maxCubicPieces || options.maxOutputBranches == 0)
        return LC_CurveOffsetStatus::LimitExceeded;
    LC_OffsetBranch cycle;
    cycle.closed = true;
    cycle.cubicPieces.reserve(count);
    const double signedDistance = orientation > 0.0 ? magnitude : -magnitude;
    for (std::size_t i = 0; i < count; ++i) {
        const RS_Vector start = miters[i];
        const RS_Vector end = miters[(i + 1) % count];
        if (start.distanceTo(end) <= options.tolerance.classification) {
            return LC_CurveOffsetStatus::SingularOffset;
        }
        const double lengthSquared = dot(directions[i], directions[i]);
        const double startProjection = dot(start - vertices[i], directions[i]) / lengthSquared;
        const double endProjection = dot(end - vertices[i], directions[i]) / lengthSquared;
        const double parameterSpan = breaks[i + 1] - breaks[i];
        LC_OffsetCubicPiece piece;
        piece.provenance = {i, breaks[i] + parameterSpan * startProjection,
                            breaks[i] + parameterSpan * endProjection, signedDistance, true};
        const RS_Vector delta = end - start;
        piece.bezier = {start, start + delta / 3.0, start + delta * (2.0 / 3.0), end};
        cycle.cubicPieces.push_back(piece);
    }
    if (orientation < 0.0) {
        std::reverse(cycle.cubicPieces.begin(), cycle.cubicPieces.end());
        for (LC_OffsetCubicPiece& piece : cycle.cubicPieces) {
            std::reverse(piece.bezier.begin(), piece.bezier.end());
            std::swap(piece.provenance.sourceT0, piece.provenance.sourceT1);
            piece.provenance.forward = false;
        }
    }
    cycles.clear();
    cycles.push_back(std::move(cycle));
    return LC_CurveOffsetStatus::Ok;
}

// A convex polygon's Direct outward offset consists of parallel edge spans
// joined by exact circular arcs at its vertices. Building these primitives
// directly avoids repeatedly solving the same line/vertex distance problem
// for very dense polylines; Materializer still independently validates every
// emitted line and arc against its source.
std::optional<LC_CurveOffsetStatus> roundOffsetStrictlyConvexPolyline(
    const std::vector<RS_Vector>& vertices, const std::vector<double>& breaks, const double signedDistance,
    const LC_CurveOffsetOptions& options, const LC_OffsetSourceBudget& budget,
    std::vector<LC_OffsetBranch>& branches) {
    const std::size_t count = vertices.size();
    if (count < 3 || breaks.size() != count + 1 || !std::isfinite(signedDistance) || signedDistance == 0.0) {
        return std::nullopt;
    }

    long double twiceArea = 0.0L;
    for (std::size_t i = 0; i < count; ++i) {
        const RS_Vector a = vertices[i] - vertices.front();
        const RS_Vector b = vertices[(i + 1) % count] - vertices.front();
        twiceArea += static_cast<long double>(a.x) * b.y - static_cast<long double>(a.y) * b.x;
    }
    if (!std::isfinite(static_cast<double>(twiceArea)) || twiceArea == 0.0L) return std::nullopt;
    const double orientation = twiceArea > 0.0L ? 1.0 : -1.0;
    if (signedDistance * orientation >= 0.0) return std::nullopt;

    const double radius = std::abs(signedDistance);
    const double pi = std::acos(-1.0);
    std::vector<RS_Vector> directions(count);
    std::vector<RS_Vector> outwardNormals(count);
    std::vector<double> lengths(count);
    std::vector<double> turns(count);
    double totalTurn = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        directions[i] = vertices[(i + 1) % count] - vertices[i];
        lengths[i] = directions[i].magnitude();
        if (!(lengths[i] > options.tolerance.classification) || !std::isfinite(lengths[i])) {
            return std::nullopt;
        }
        outwardNormals[i] = orientation > 0.0
            ? RS_Vector{directions[i].y, -directions[i].x} / lengths[i]
            : RS_Vector{-directions[i].y, directions[i].x} / lengths[i];
        const std::size_t next = (i + 1) % count;
        const long double cross = static_cast<long double>(directions[i].x) * directions[next].y -
                                  static_cast<long double>(directions[i].y) * directions[next].x;
        const long double dotValue = static_cast<long double>(directions[i].x) * directions[next].x +
                                     static_cast<long double>(directions[i].y) * directions[next].y;
        const double turn = std::atan2(static_cast<double>(cross), static_cast<double>(dotValue));
        const double turnSlack = 128.0 * std::numeric_limits<double>::epsilon();
        if (!std::isfinite(turn) || orientation * turn <= turnSlack || std::abs(turn) >= pi - turnSlack) {
            return std::nullopt;
        }
        turns[i] = turn;
        totalTurn += turn;
    }
    if (std::abs(orientation * totalTurn - 2.0 * pi) >
        1024.0 * std::numeric_limits<double>::epsilon() * static_cast<double>(count)) {
        return std::nullopt;
    }

    LC_OffsetBranch cycle;
    cycle.closed = true;
    std::size_t pieceCount = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (++pieceCount > budget.maxCubicPieces) return LC_CurveOffsetStatus::LimitExceeded;
        const RS_Vector edgeStart = vertices[i] + outwardNormals[i] * radius;
        const RS_Vector edgeEnd = vertices[(i + 1) % count] + outwardNormals[i] * radius;
        LC_OffsetCubicPiece linePiece;
        linePiece.provenance = {i, breaks[i], breaks[i + 1], signedDistance, true};
        const RS_Vector lineDelta = edgeEnd - edgeStart;
        linePiece.bezier = {edgeStart, edgeStart + lineDelta / 3.0,
                            edgeStart + lineDelta * (2.0 / 3.0), edgeEnd};
        cycle.cubicPieces.push_back(linePiece);

        const std::size_t next = (i + 1) % count;
        const double angleStart = std::atan2(outwardNormals[i].y, outwardNormals[i].x);
        const double arcCountValue = std::ceil(std::abs(turns[i]) / (0.5 * pi));
        if (!std::isfinite(arcCountValue) || arcCountValue < 1.0 ||
            arcCountValue > static_cast<double>(budget.maxCubicPieces)) {
            return LC_CurveOffsetStatus::LimitExceeded;
        }
        const std::size_t arcCount = static_cast<std::size_t>(arcCountValue);
        if (arcCount > budget.maxCubicPieces - std::min(budget.maxCubicPieces, pieceCount)) {
            return LC_CurveOffsetStatus::LimitExceeded;
        }
        for (std::size_t arc = 0; arc < arcCount; ++arc) {
            const double a0 = angleStart + turns[i] * static_cast<double>(arc) / arcCount;
            const double a1 = angleStart + turns[i] * static_cast<double>(arc + 1) / arcCount;
            LC_OffsetCubicPiece arcPieceValue;
            arcPieceValue.provenance = {i, a0, a1, signedDistance, true};
            arcPieceValue.provenance.arcCentre = vertices[next];
            arcPieceValue.bezier = arcPiece(vertices[next], radius, a0, a1);
            if (arc == 0) arcPieceValue.bezier[0] = edgeEnd;
            if (arc + 1 == arcCount) {
                arcPieceValue.bezier[3] = vertices[next] + outwardNormals[next] * radius;
            }
            cycle.cubicPieces.push_back(std::move(arcPieceValue));
            ++pieceCount;
        }
    }
    if (cycle.cubicPieces.empty() || cycle.cubicPieces.size() > budget.maxCubicPieces ||
        options.maxOutputBranches == 0) {
        return LC_CurveOffsetStatus::LimitExceeded;
    }
    branches = {std::move(cycle)};
    return LC_CurveOffsetStatus::Ok;
}

/**
 * How many times the closed source winds around @p p, counter-clockwise
 * positive. Each straight segment subtends at most half a turn. Subdivide
 * curved spans until each piece is farther from p than it is wide.
 * Only a point witnessed within the pick clearance permits a second pick.
 * Failure to separate a box from p is not evidence of boundary contact.
 */
LC_CurveOffsetStatus windingNumber(const OffsetSource& source, const RS_Vector& p, int& winding,
                                   std::size_t& boxes, const std::size_t maxBoxes, const double clearance) {
    const std::vector<double>& breaks = source.breaks();
    const auto* polyline = clearance > 0.0 ? asPolylineSource(source) : nullptr;
    std::vector<std::pair<double, double>> stack;
    double turn = 0.0;
    for (size_t span = 0; span + 1 < breaks.size(); ++span) {
        const bool line = polyline && polyline->straightSpan(span);
        stack.emplace_back(breaks[span], breaks[span + 1]);
        while (!stack.empty()) {
            const auto [a, b] = stack.back();
            stack.pop_back();
            LC_CurveJetBounds c;
            if (boxes >= maxBoxes) return LC_CurveOffsetStatus::LimitExceeded;
            ++boxes;
            if (!source.boundJet(a, b, c)) return LC_CurveOffsetStatus::AmbiguousTopology;
            const double gx = std::max({0.0, c.x.lo() - p.x, p.x - c.x.hi()});
            const double gy = std::max({0.0, c.y.lo() - p.y, p.y - c.y.hi()});
            const double gap = std::hypot(gx, gy);
            if (line || (gap > clearance && std::hypot(c.x.width(), c.y.width()) < gap)) {
                LC_CurveJet ja;
                LC_CurveJet jb;
                if (!source.jet(a, LC_CurveEvaluationSide::Right, ja) ||
                    !source.jet(b, LC_CurveEvaluationSide::Left, jb)) {
                    return LC_CurveOffsetStatus::AmbiguousTopology;
                }
                if (gap <= clearance && pointSegmentDistance(p, {false, ja.point, jb.point}) <= clearance)
                    return LC_CurveOffsetStatus::AmbiguousSide;
                const RS_Vector u = ja.point - p;
                const RS_Vector v = jb.point - p;
                // A distant pick can overflow the cross and dot products.
                const double x = dot(u, v), y = cross(u, v);
                turn += std::isfinite(x) && std::isfinite(y) ? std::atan2(y, x)
                    : std::remainder(std::atan2(v.y, v.x) - std::atan2(u.y, u.x), 2.0 * M_PI);
                continue;
            }
            const double mid = a + 0.5 * (b - a);
            if (clearance > 0.0 && gap <= clearance) {
                LC_OffsetSegment arc;
                if (polyline && polyline->circularOffsetSpan(a, b, 0.0, arc)) {
                    if (pointSegmentDistance(p, arc) <= clearance) return LC_CurveOffsetStatus::AmbiguousSide;
                } else {
                    LC_CurveJet sample;
                    if (!source.jet(mid, LC_CurveEvaluationSide::Interior, sample))
                        return LC_CurveOffsetStatus::AmbiguousTopology;
                    if (std::hypot(sample.point.x - p.x, sample.point.y - p.y) <= clearance)
                        return LC_CurveOffsetStatus::AmbiguousSide;
                }
            }
            if (!(mid > a && mid < b)) return LC_CurveOffsetStatus::AmbiguousTopology;
            stack.emplace_back(mid, b);
            stack.emplace_back(a, mid);
        }
    }
    const double turns = turn / (2.0 * M_PI);
    if (!std::isfinite(turns) || std::abs(turns) > std::numeric_limits<int>::max())
        return LC_CurveOffsetStatus::AmbiguousTopology;
    winding = static_cast<int>(std::lround(turns));
    return std::abs(turns - winding) < 0.25 ? LC_CurveOffsetStatus::Ok : LC_CurveOffsetStatus::AmbiguousTopology;
}

/**
 * A part of a source as a source of its own, with the same parameter. For a
 * part across a closed source's seam (t0 > t1) the parameter runs on past the
 * domain end by the domain's length, so the part is one continuous stretch;
 * sourceParameter() maps it back. The whole domain of a closed source stays
 * closed.
 */
class RestrictedSource final : public OffsetSource {
public:
    RestrictedSource(const OffsetSource& base, const double t0, const double t1)
        : m_base{base}, m_start{base.breaks().front()}, m_end{base.breaks().back()},
          m_partEnd{t1}, m_closed{base.closed() && t0 == m_start && t1 == m_end}, m_wraps{t1 < t0} {
        // Every interior source break is already a cut. Only a smooth seam
        // can lie inside a fragment, so avoid rescanning all breaks per part.
        if (m_wraps) m_breaks = {t0, m_end, t1 + (m_end - m_start)};
        else m_breaks = {t0, t1};
    }

    /**
     * The source's parameter for one of this part. Past the seam the part's
     * parameter is shifted by the domain's length, which rounding can move off
     * a knot: breaks map to the source's exact values, and parameters between
     * them stay within their source span.
     */
    double sourceParameter(const double t) const {
        if (!m_wraps || t <= m_end) {
            return t;
        }
        if (t == m_breaks.back()) return m_partEnd;
        return std::clamp(t - (m_end - m_start), m_start, m_partEnd);
    }

    /** The source's parameters for the ends of a piece or box of this part: the seam starts one past it. */
    std::pair<double, double> sourceInterval(const double a, const double b) const {
        const bool past = std::max(a, b) > m_end;
        const auto map = [&](const double t) { return (past && t == m_end) ? m_start : sourceParameter(t); };
        return {map(a), map(b)};
    }

    bool closed() const override {
        return m_closed;
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(const double t, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        if (m_wraps && t == m_end && side == LC_CurveEvaluationSide::Right) {
            return m_base.jet(m_start, side, out); // just past the seam
        }
        return m_base.jet(sourceParameter(t), side, out);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        const auto [from, to] = sourceInterval(a, b);
        return m_base.boundJet(from, to, out);
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_base.hull();
    }

    bool straightSegment(RS_Vector&, RS_Vector&) const override {
        return false;
    }

    bool cubicSpans() const override {
        return m_base.cubicSpans(); // its spans are parts of the base's, at the same speed
    }

private:
    const OffsetSource& m_base;
    std::vector<double> m_breaks;
    double m_start;
    double m_end;
    double m_partEnd;
    bool m_closed;
    bool m_wraps;
};

class LocalFrameOffsetSource final : public OffsetSource, public PolylineOffsetSource {
public:
    LocalFrameOffsetSource(const OffsetSource& source, const RS_Vector& origin, const double angle)
        : m_source{source}, m_polyline{dynamic_cast<const PolylineOffsetSource*>(&source)},
          m_origin{origin}, m_cos{std::cos(angle)}, m_sin{std::sin(angle)}, m_angle{angle} {
        const double rotationLength = std::hypot(m_cos, m_sin);
        m_cos /= rotationLength;
        m_sin /= rotationLength;
        m_rotationNorm = m_cos * m_cos + m_sin * m_sin;
        m_hull.reserve(source.hull().size());
        for (const RS_Vector& point : source.hull()) m_hull.push_back(toLocalPoint(point));
    }

    bool closed() const override { return m_source.closed(); }
    const std::vector<double>& breaks() const override { return m_source.breaks(); }
    bool jet(const double t, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        if (!m_source.jet(t, side, out)) return false;
        out.point = toLocalPoint(out.point);
        out.first = toLocalVector(out.first);
        out.second = toLocalVector(out.second);
        out.third = toLocalVector(out.third);
        return isFinite(out.point) && isFinite(out.first) && isFinite(out.second);
    }
    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        if (!m_source.boundJet(a, b, out)) return false;
        transform(out);
        return out.isValid();
    }
    bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const override {
        if (!m_source.boundJetWithProducts(a, b, out)) return false;
        transform(out);
        return out.isValid();
    }
    bool boundJetForCusp(const double a, const double b, const double signedDistance,
                         LC_CurveJetBounds& out) const override {
        if (!m_source.boundJetForCusp(a, b, signedDistance, out)) return false;
        transform(out);
        return out.isValid();
    }
    const std::vector<RS_Vector>& hull() const override { return m_hull; }
    bool straightSegment(RS_Vector& start, RS_Vector& end) const override {
        if (!m_source.straightSegment(start, end)) return false;
        start = toLocalPoint(start);
        end = toLocalPoint(end);
        return isFinite(start) && isFinite(end);
    }
    bool straightSpan(const std::size_t span) const override {
        return m_polyline != nullptr && m_polyline->straightSpan(span);
    }
    bool straightVertices(std::vector<RS_Vector>& vertices) const override {
        if (m_polyline == nullptr || !m_polyline->straightVertices(vertices)) return false;
        for (RS_Vector& point : vertices) point = toLocalPoint(point);
        const bool finite = std::all_of(vertices.begin(), vertices.end(),
                                        [](const RS_Vector& point) { return isFinite(point); });
        if (!finite) vertices.clear();
        return finite;
    }
    bool circularOffsetSpan(const double a, const double b, const double signedDistance,
                            LC_OffsetSegment& segment) const override {
        if (m_polyline == nullptr || !m_polyline->circularOffsetSpan(a, b, signedDistance, segment))
            return false;
        segment.a = toLocalPoint(segment.a);
        segment.b = toLocalPoint(segment.b);
        segment.centre = toLocalPoint(segment.centre);
        segment.startAngle -= m_angle;
        return isFinite(segment.a) && isFinite(segment.b) && isFinite(segment.centre) &&
               std::isfinite(segment.startAngle);
    }
    bool hasCircularSegment() const override {
        return m_polyline != nullptr && m_polyline->hasCircularSegment();
    }
    RS_Vector toWorldPoint(const RS_Vector& point) const {
        return {(m_cos * point.x - m_sin * point.y) / m_rotationNorm + m_origin.x,
                (m_sin * point.x + m_cos * point.y) / m_rotationNorm + m_origin.y};
    }
    bool cubicSpans() const override { return m_source.cubicSpans(); }
    bool rationalCuspRootBounds() const override { return m_source.rationalCuspRootBounds(); }
    bool smoothCuspKnot(const double knot) const override { return m_source.smoothCuspKnot(knot); }
    bool shrinksAway(const double signedDistance, const double band) const override {
        return m_source.shrinksAway(signedDistance, band);
    }

private:
    RS_Vector toLocalVector(const RS_Vector& vector) const {
        return {m_cos * vector.x + m_sin * vector.y,
                -m_sin * vector.x + m_cos * vector.y};
    }
    RS_Vector toLocalPoint(const RS_Vector& point) const {
        return toLocalVector(point - m_origin);
    }
    void transform(LC_Interval& x, LC_Interval& y, const bool translate) const {
        if (translate) {
            x = x - LC_Interval::point(m_origin.x);
            y = y - LC_Interval::point(m_origin.y);
        }
        const LC_Interval oldX = x;
        const LC_Interval oldY = y;
        x = LC_Interval::point(m_cos) * oldX + LC_Interval::point(m_sin) * oldY;
        y = LC_Interval::point(-m_sin) * oldX + LC_Interval::point(m_cos) * oldY;
    }
    void transform(LC_CurveJetBounds& bounds) const {
        transform(bounds.x, bounds.y, true);
        transform(bounds.dx, bounds.dy, false);
        transform(bounds.ddx, bounds.ddy, false);
        transform(bounds.dddx, bounds.dddy, false);
    }

    const OffsetSource& m_source;
    const PolylineOffsetSource* m_polyline;
    RS_Vector m_origin;
    double m_cos;
    double m_sin;
    double m_angle;
    double m_rotationNorm{1.0};
    std::vector<RS_Vector> m_hull;
};

bool included(const int winding, const LC_CurveFillRule rule) {
    return rule == LC_CurveFillRule::EvenOdd ? (winding % 2 != 0) : (winding != 0);
}

/**
 * The boundary of the region the closed source encloses under the fill rule,
 * grown (dilate) or shrunk by the disk of radius @p magnitude, as closed
 * cycles with the result on their left. The source is noded at its crossings;
 * a fragment between them is on the region's boundary when the faces on its
 * two sides differ under the fill rule, which a winding number either side
 * decides. The candidates are those fragments' offsets towards the outside
 * (dilate) or inside, and circles of radius |d| about the source's nodes, all
 * noded together. A candidate fragment is kept when an interior point lies
 * outside the source region (dilate) or inside it, and provably no nearer to
 * the region's boundary than |d|; what is kept is chained into cycles.
 */
// frameError bounds coordinate uncertainty before a large-origin local-frame transform.
LC_CurveOffsetStatus regionBoundary(const OffsetSource& source, const SourceScale& scale, const double magnitude,
                                    const bool dilate, const LC_CurveOffsetOptions& requestedOptions,
                                    const LC_OffsetSourceBudget& budget, std::vector<LC_OffsetBranch>& cycles,
                                    LC_CurveOffsetGeometryResult& result, const bool normalized,
                                    const double frameError) {
    using FailureSite = LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite;
    LC_CurveOffsetOptions options = requestedOptions;
    // Keep adaptive cubic fitting within the same precision envelope across frames.
    const double regionFitCap = options.tolerance.requestedGeometry / 8.0;
    if (std::isfinite(regionFitCap) && regionFitCap > 0.0) {
        options.tolerance.fit = std::min(options.tolerance.fit, regionFitCap);
    }
    if (!source.closed()) {
        return LC_CurveOffsetStatus::InvalidSource; // a region needs a closed boundary
    }
    const auto limitExceeded = [&](FailureSite site) {
        result.intersectionDiagnostics.stage =
            LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::RegionBoundary;
        result.intersectionDiagnostics.status = LC_IntersectionStatus::LimitExceeded;
        result.intersectionDiagnostics.failureSite = site;
        return LC_CurveOffsetStatus::LimitExceeded;
    };
    // Check the unsplit spans before allocating even the convex erosion fast path.
    const std::vector<double>& breaks = source.breaks();
    if (breaks.size() < 2) return LC_CurveOffsetStatus::InvalidSource;
    const size_t edgeLimit = options.maxArrangementEdges;
    const size_t spans = breaks.size() - 1;
    if (spans > edgeLimit) return limitExceeded(FailureSite::SourceSideClassification);
    const auto* polylineSource = asPolylineSource(source);
    if (!normalized && polylineSource != nullptr &&
        (polylineSource->hasCircularSegment() || scale.coordinate > 16.0 * scale.feature)) {
        LC_CurveJet startJet;
        if (!source.jet(breaks.front(), LC_CurveEvaluationSide::Interior, startJet)) {
            return LC_CurveOffsetStatus::InvalidSource;
        }
        double angle = std::numeric_limits<double>::quiet_NaN();
        const double tangentFloor = 64.0 * g_eps *
            std::max(scale.feature, std::numeric_limits<double>::min());
        for (std::size_t i = 0; i < spans; ++i) {
            const double middle = breaks[i] + (breaks[i + 1] - breaks[i]) * 0.5;
            LC_CurveJet jet;
            if (source.jet(middle, LC_CurveEvaluationSide::Interior, jet) &&
                std::hypot(jet.first.x, jet.first.y) > tangentFloor) {
                const double tangentAngle = std::atan2(jet.first.y, jet.first.x);
                // Remove only the rotation from the nearest cardinal frame.
                const double axisAngle = std::round(tangentAngle / M_PI_2) * M_PI_2;
                angle = tangentAngle - axisAngle;
                break;
            }
        }
        if (!std::isfinite(angle) || !isFinite(startJet.point)) {
            return LC_CurveOffsetStatus::InvalidSource;
        }
        const bool translateToLocal = scale.coordinate > 16.0 * scale.feature;
        const RS_Vector origin = translateToLocal ? startJet.point : RS_Vector{0.0, 0.0};
        if (translateToLocal) {
            LocalFrameOffsetSource localSource{source, origin, angle};
            SourceScale localScale;
            if (!computeScale(localSource, magnitude, localScale)) return LC_CurveOffsetStatus::InvalidSource;
            LC_CurveOffsetOptions localOptions = options;
            if (translateToLocal) {
                LC_CurveOffsetTolerances& tolerance = localOptions.tolerance;
                tolerance.evaluation = std::max(8.0 * g_eps * localScale.coordinate,
                    std::min(tolerance.requestedGeometry / 8.0, tolerance.requestedGeometry * 0.05));
                tolerance.nodeMerge = std::min(tolerance.requestedGeometry * 0.10,
                                               tolerance.requestedGeometry - tolerance.evaluation);
                tolerance.fit = std::min(options.tolerance.fit,
                    tolerance.requestedGeometry - tolerance.evaluation - tolerance.nodeMerge);
                tolerance.classification = std::max(tolerance.evaluation + tolerance.nodeMerge,
                                                    tolerance.requestedGeometry * 0.25);
                tolerance.rootResidual = tolerance.evaluation;
            }
            const LC_CurveOffsetStatus status = regionBoundary(localSource, localScale, magnitude, dilate,
                                                               localOptions, budget, cycles, result, true,
                                                               8.0 * g_eps * scale.coordinate);
            for (LC_OffsetBranch& branch : cycles) {
                for (LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                    for (RS_Vector& point : piece.bezier) point = localSource.toWorldPoint(point);
                    if (piece.provenance.arcCentre.valid) {
                        piece.provenance.arcCentre = localSource.toWorldPoint(piece.provenance.arcCentre);
                        piece.provenance.sourceT0 += angle;
                        piece.provenance.sourceT1 += angle;
                    }
                }
            }
            for (LC_ParametricIntersection& intersection : result.intersections) {
                intersection.point = localSource.toWorldPoint(intersection.point);
            }
            if (result.intersectionDiagnostics.failureSite ==
                    LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::CycleAssembly &&
                result.intersectionDiagnostics.cycleAssemblyFailure ==
                    LC_CurveOffsetGeometryResult::IntersectionDiagnostics::CycleAssemblyFailure::OpenBoundary) {
                result.intersectionDiagnostics.cycleAssemblyOpenEnd =
                    localSource.toWorldPoint(result.intersectionDiagnostics.cycleAssemblyOpenEnd);
                result.intersectionDiagnostics.cycleAssemblyNearestStart =
                    localSource.toWorldPoint(result.intersectionDiagnostics.cycleAssemblyNearestStart);
            }
            return status;
        }
    }
    const double t0 = breaks.front();
    const double t1 = breaks.back();
    const double speedFloor = scale.numericFloor / (t1 - t0);

    // The exact polygon erosion path is independently guarded by a bounded
    // non-adjacent segment test; do not make its eligibility depend on the
    // general curve intersection solver's endpoint noding behavior.
    if (!dilate) {
        if (const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&source)) {
            std::vector<RS_Vector> vertices;
            if (polyline->straightVertices(vertices)) {
                LC_OffsetPolylineData polygon;
                polygon.startpoint = vertices.front();
                polygon.endpoint = vertices.front();
                polygon.closed = true;
                polygon.segments.reserve(vertices.size());
                for (std::size_t i = 0; i < vertices.size(); ++i) {
                    polygon.segments.emplace_back(
                        RS_LineData{vertices[i], vertices[(i + 1) % vertices.size()]});
                }
                if (LC_OffsetSourceDetail::hasNoNonAdjacentSegmentIntersections(polygon)) {
                    const std::optional<LC_CurveOffsetStatus> eroded =
                        erodeStrictlyConvexPolyline(vertices, breaks, magnitude, options, budget, cycles);
                    if (eroded == LC_CurveOffsetStatus::LimitExceeded) return limitExceeded(FailureSite::CycleAssembly);
                    if (eroded) return *eroded;
                }
            }
        }
    }

    LC_IntersectionOptions query;
    query.tolerance = options.tolerance.nodeMerge;
    query.maxBoxPairs = options.maxIntersectionPairs;
    std::size_t boxes = 0;

    // 1. the source's nodes
    LC_OffsetBranch whole;
    whole.closed = true;
    for (size_t span = 0; span + 1 < breaks.size(); ++span) {
        LC_OffsetCubicPiece piece;
        piece.provenance = {span, breaks[span], breaks[span + 1], 0.0, true};
        whole.cubicPieces.push_back(piece);
    }
    LC_IntersectionResult crossings = findIntersections(OffsetCurves{source, 0.0, speedFloor, {whole}}, query);
    if (crossings.status == LC_IntersectionStatus::LimitExceeded) {
        if (const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&source)) {
            LC_IntersectionResult exact;
            if (exactPolylineSelfNoding(source, *polyline, query, options.tolerance.evaluation,
                                        crossings.work, exact)) {
                crossings = std::move(exact);
            }
        }
    }
    recordIntersectionDiagnostics(result.intersectionDiagnostics, crossings,
                                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::RegionBoundary);
    if (crossings.status != LC_IntersectionStatus::Ok) {
        return fromIntersectionStatus(crossings.status);
    }
    result.sourceIntersections = crossings.intersections.size();
    // Each crossing adds two cuts. Count the seam too, before coalescing any cuts.
    if (crossings.intersections.size() > (edgeLimit - spans) / 2) {
        return limitExceeded(FailureSite::SourceSideClassification);
    }
    std::vector<double> cuts;
    for (const LC_ParametricIntersection& x : crossings.intersections) {
        cuts.push_back(x.parameterA);
        cuts.push_back(x.parameterB);
    }
    // Source joins are region nodes too, even when the source has no
    // self-intersections to contribute crossing parameters.
    cuts.insert(cuts.end(), breaks.begin() + 1, breaks.end() - 1);
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    // 2. source fragments between nodes, as parameter intervals (two when one wraps the seam)
    struct SourceFragment {
        std::vector<std::pair<double, double>> intervals;
        bool regionOnLeft{false};
        bool boundary{false};
    };
    std::vector<SourceFragment> fragments;
    if (cuts.empty()) {
        fragments.push_back({{{t0, t1}}});
    }
    else {
        for (size_t i = 0; i + 1 < cuts.size(); ++i) {
            if (cuts[i] < cuts[i + 1]) {
                fragments.push_back({{{cuts[i], cuts[i + 1]}}});
            }
        }
        SourceFragment wrap;
        if (cuts.back() < t1) {
            wrap.intervals.emplace_back(cuts.back(), t1);
        }
        if (t0 < cuts.front()) {
            wrap.intervals.emplace_back(t0, cuts.front());
        }
        if (!wrap.intervals.empty()) {
            fragments.push_back(std::move(wrap));
        }
    }

    // 3. which side of each fragment is in the region
    std::vector<std::pair<double, double>> boundaryIntervals;
    for (SourceFragment& fragment : fragments) {
        const auto& [a, b] = *std::max_element(
            fragment.intervals.begin(), fragment.intervals.end(),
            [](const auto& l, const auto& r) { return l.second - l.first < r.second - r.first; });
        LC_CurveJet c;
        if (!source.jet(a + 0.5 * (b - a), LC_CurveEvaluationSide::Interior, c)) {
            return LC_CurveOffsetStatus::InvalidSource;
        }
        const RS_Vector normal = RS_Vector{-c.first.y, c.first.x} / c.first.magnitude();
        bool decided = false;
        for (double step = std::max(1e-3 * scale.feature, 128.0 * options.tolerance.classification);
             step >= 16.0 * options.tolerance.classification; step /= 8.0) {
            int left = 0;
            int right = 0;
            auto status = windingNumber(source, c.point + normal * step, left, boxes, options.maxDistanceMapBoxes);
            if (status == LC_CurveOffsetStatus::Ok)
                status = windingNumber(source, c.point - normal * step, right, boxes, options.maxDistanceMapBoxes);
            if (status == LC_CurveOffsetStatus::LimitExceeded)
                return limitExceeded(FailureSite::SourceSideClassification);
            if (status != LC_CurveOffsetStatus::Ok) continue;
            if (std::abs(left - right) == 1) { // one crossing, in either source orientation
                fragment.regionOnLeft = included(left, options.fillRule);
                fragment.boundary = included(left, options.fillRule) != included(right, options.fillRule);
                decided = true;
                break;
            }
        }
        if (!decided) {
            result.intersectionDiagnostics.failureSite = FailureSite::SourceSideClassification;
            return LC_CurveOffsetStatus::AmbiguousTopology;
        }
        if (fragment.boundary) {
            boundaryIntervals.insert(boundaryIntervals.end(), fragment.intervals.begin(), fragment.intervals.end());
        }
    }
    cycles.clear();
    if (boundaryIntervals.empty()) {
        return LC_CurveOffsetStatus::Ok; // no region: nothing to grow or shrink
    }
    const auto chargeComparison = [&]() {
        const size_t usedPairs = result.intersectionDiagnostics.work.totalBoxPairs;
        auto& comparisons = result.intersectionDiagnostics.nodeMatchComparisons;
        if (usedPairs >= query.maxBoxPairs || comparisons >= query.maxBoxPairs - usedPairs) return false;
        ++comparisons;
        return true;
    };
    // Corners of the region are nodes a boundary fragment ends at; a node with
    // every sector on one side is inside or outside the region and needs no arc.
    // Fragment ends are the crossing parameters themselves, compared exactly.
    std::vector<RS_Vector> nodes;
    const auto addNode = [&](const RS_Vector& point) {
        for (const auto& node : nodes) {
            if (!chargeComparison()) return false;
            if (node.distanceTo(point) <= options.tolerance.nodeMerge) return true;
        }
        if (nodes.size() >= edgeLimit) return false;
        nodes.push_back(point);
        return true;
    };
    for (const auto& x : crossings.intersections) {
        for (const auto& [start, end] : boundaryIntervals) {
            if (!chargeComparison()) return limitExceeded(FailureSite::SourceSideClassification);
            if (start == x.parameterA || end == x.parameterA || start == x.parameterB || end == x.parameterB) {
                if (!addNode(x.point)) return limitExceeded(FailureSite::SourceSideClassification);
                break;
            }
        }
    }
    std::vector<bool> joinCusps;
    std::vector<SourceJoin> joins;
    const LC_CurveOffsetStatus joinsStatus =
        checkJoins(source, magnitude, options, KinkPolicy::Round, joinCusps, joins);
    if (joinsStatus != LC_CurveOffsetStatus::Ok) {
        return joinsStatus;
    }
    for (const SourceJoin& join : joins) {
        if (join.kind == SourceJoin::Kind::Kink && !addNode(join.point))
            return limitExceeded(FailureSite::SourceSideClassification);
    }

    // 4. candidates: the boundary fragments' offsets outwards or inwards, and circles about the nodes
    struct Candidate {
        std::unique_ptr<RestrictedSource> part;
        double sourceStart{0.0};
        double sourceEnd{0.0};
        double signedDistance;
        bool reverse; // runs with the region on its right
        std::vector<LC_OffsetBranch> branches;
    };
    std::vector<Candidate> candidates;
    std::vector<size_t> firstBranch;
    size_t branchCount = 0;
    // Each node contributes one circle in addition to the fitted offset branches.
    const size_t branchLimit = edgeLimit - nodes.size();
    double maxObservedFitError = 0.0;
    for (SourceFragment& fragment : fragments) {
        if (!fragment.boundary) {
            continue;
        }
        // Only the fragment across the seam has two intervals.
        auto& stretches = fragment.intervals;
        if (stretches.size() == 2 && joins[0].kind == SourceJoin::Kind::Smooth) {
            stretches.front().second = stretches.back().second;
            stretches.pop_back();
        }
        for (const auto& [a, b] : stretches) {
            if (branchCount >= branchLimit || result.exactSamples >= options.maxSamples)
                return limitExceeded(FailureSite::CandidateOffsetGeneration);
            Candidate candidate;
            candidate.part = std::make_unique<RestrictedSource>(source, a, b);
            candidate.sourceStart = a;
            candidate.sourceEnd = b;
            // outward is right of a boundary with the region on its left
            candidate.signedDistance = (dilate == fragment.regionOnLeft) ? -magnitude : magnitude;
            candidate.reverse = !fragment.regionOnLeft;
            double ignoredError = 0.0;
            std::size_t candidateSamples = 0;
            auto remainingOptions = options;
            remainingOptions.maxSamples -= result.exactSamples;
            remainingOptions.maxArrangementEdges = branchLimit - branchCount;
            // the region's corners come from its circles, and a kink is refused
            const LC_CurveOffsetStatus status = directBranches(*candidate.part, scale, candidate.signedDistance,
                                                               remainingOptions, budget, KinkPolicy::Refuse,
                                                               candidate.branches, ignoredError, candidateSamples);
            if (candidateSamples > std::numeric_limits<std::size_t>::max() - result.exactSamples) {
                result.exactSamples = std::numeric_limits<std::size_t>::max();
                return limitExceeded(FailureSite::CandidateOffsetGeneration);
            }
            result.exactSamples += candidateSamples;
            if (status == LC_CurveOffsetStatus::LimitExceeded)
                return limitExceeded(FailureSite::CandidateOffsetGeneration);
            if (status != LC_CurveOffsetStatus::Ok) {
                result.intersectionDiagnostics.failureSite = FailureSite::CandidateOffsetGeneration;
                return status;
            }
            if (candidate.branches.size() > branchLimit - branchCount) {
                return limitExceeded(FailureSite::CandidateOffsetGeneration);
            }
            firstBranch.push_back(branchCount);
            branchCount += candidate.branches.size();
            maxObservedFitError = std::max(maxObservedFitError, ignoredError);
            candidates.push_back(std::move(candidate));
        }
    }
    std::vector<std::unique_ptr<OffsetCurves>> offsetCurves;
    std::vector<const LC_ParametricCurves*> parts;
    for (const Candidate& candidate : candidates) {
        offsetCurves.push_back(std::make_unique<OffsetCurves>(*candidate.part, candidate.signedDistance, speedFloor,
                                                              candidate.branches));
        parts.push_back(offsetCurves.back().get());
    }
    const CircleCurves circles{nodes, magnitude};
    parts.push_back(&circles);
    const size_t firstCircle = branchCount;

    // 5. node all candidates together, and split them there
    LC_IntersectionResult found;
    bool usedExactArrangement = false;
    bool nearUnresolvedPrimitivePair = false;
    if (dynamic_cast<const PolylineOffsetSource*>(&source) != nullptr) {
        struct Primitive {
            LC_OffsetSegment segment;
            std::size_t branch;
            double parameter0;
            double parameter1;
            bool circle;
        };
        std::vector<Primitive> primitives;
        bool eligible = !normalized || frameError <= options.tolerance.nodeMerge;
        const auto* polyline = dynamic_cast<const PolylineOffsetSource*>(&source);
        const std::vector<double>& sourceBreaks = source.breaks();
        for (std::size_t c = 0; c < candidates.size() && eligible; ++c) {
            if (candidates[c].branches.size() != 1 || candidates[c].branches.front().closed ||
                candidates[c].branches.front().cubicPieces.empty() || polyline == nullptr) {
                eligible = false;
                break;
            }
            const LC_OffsetBranch& branch = candidates[c].branches.front();
            const auto& segments = offsetCurves[c]->segments();
            if (segments.empty() || std::any_of(segments.begin(), segments.end(), [](const auto& segment) {
                    return segment.branch != 0;
                })) {
                eligible = false;
                break;
            }
            LC_OffsetSegment circular;
            const auto& candidateBreaks = candidates[c].part->breaks();
            if (candidateBreaks.size() == 2 &&
                polyline->circularOffsetSpan(candidateBreaks.front(), candidateBreaks.back(),
                                            candidates[c].signedDistance, circular)) {
                const RS_Vector start = branch.cubicPieces.front().bezier[0];
                const RS_Vector end = branch.cubicPieces.back().bezier[3];
                if (start.distanceTo(circular.a) > options.tolerance.nodeMerge ||
                    end.distanceTo(circular.b) > options.tolerance.nodeMerge) {
                    eligible = false;
                    break;
                }
                primitives.push_back({circular, firstBranch[c], segments.front().t0,
                                      segments.back().t1, false});
                continue;
            }
            bool knownStraightSourceSpan = false;
            if (candidateBreaks.size() == 2 && sourceBreaks.size() >= 2) {
                const double middle = candidateBreaks.front() +
                                      (candidateBreaks.back() - candidateBreaks.front()) * 0.5;
                const auto upper = std::upper_bound(sourceBreaks.begin(), sourceBreaks.end(), middle);
                if (upper != sourceBreaks.begin() && upper != sourceBreaks.end()) {
                    const std::size_t span = static_cast<std::size_t>(upper - sourceBreaks.begin() - 1);
                    knownStraightSourceSpan = candidateBreaks.front() >= sourceBreaks[span] &&
                        candidateBreaks.back() <= sourceBreaks[span + 1] && polyline->straightSpan(span);
                }
            }
            const RS_Vector a = branch.cubicPieces.front().bezier[0];
            const RS_Vector b = branch.cubicPieces.back().bezier[3];
            const RS_Vector axis = b - a;
            const double length = axis.magnitude();
            if (!(length > scale.numericFloor) || !std::isfinite(length)) {
                eligible = false;
                break;
            }
            const double straightSlack = std::max(
                64.0 * std::numeric_limits<double>::epsilon() *
                    std::max({1.0, length, std::abs(a.x), std::abs(a.y), std::abs(b.x), std::abs(b.y)}),
                knownStraightSourceSpan ? options.tolerance.evaluation : frameError);
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                for (const RS_Vector& control : piece.bezier) {
                    if (std::abs(cross(axis, control - a)) > straightSlack * length) {
                        eligible = false;
                        break;
                    }
                }
                if (!eligible) break;
            }
            if (!eligible) break;
            if ((!knownStraightSourceSpan && segments.size() != 1) || segments.front().branch != 0) {
                eligible = false;
                break;
            }
            primitives.push_back({LC_OffsetSegment{false, a, b}, firstBranch[c],
                                  segments.front().t0, segments.back().t1, false});
        }
        if (eligible) {
            for (std::size_t n = 0; n < nodes.size(); ++n) {
                LC_OffsetSegment circle;
                circle.arc = true;
                circle.a = nodes[n] + RS_Vector{magnitude, 0.0};
                circle.b = circle.a;
                circle.centre = nodes[n];
                circle.radius = magnitude;
                circle.startAngle = 0.0;
                circle.sweep = 2.0 * M_PI;
                primitives.push_back({circle, firstCircle + n, 0.0, 2.0 * M_PI, true});
            }
            const auto parameterAt = [&options](const Primitive& primitive, const RS_Vector& point,
                                        double& parameter, double& fraction) {
                if (primitive.circle) {
                    double angle = std::atan2(point.y - primitive.segment.centre.y,
                                              point.x - primitive.segment.centre.x);
                    if (angle < 0.0) angle += 2.0 * M_PI;
                    const double endpointSlack = 128.0 * std::numeric_limits<double>::epsilon() * 2.0 * M_PI;
                    if (angle >= 2.0 * M_PI - endpointSlack) angle = 0.0;
                    parameter = angle;
                    fraction = angle / (2.0 * M_PI);
                    return std::isfinite(angle);
                }
                if (primitive.segment.arc) {
                    double along = std::remainder(
                        std::atan2(point.y - primitive.segment.centre.y,
                                   point.x - primitive.segment.centre.x) - primitive.segment.startAngle,
                        2.0 * M_PI);
                    if (primitive.segment.sweep > 0.0 && along < 0.0) along += 2.0 * M_PI;
                    if (primitive.segment.sweep < 0.0 && along > 0.0) along -= 2.0 * M_PI;
                    fraction = along / primitive.segment.sweep;
                    const double slack = 128.0 * std::numeric_limits<double>::epsilon() *
                                         std::max(1.0, std::abs(primitive.segment.sweep));
                    if (!std::isfinite(fraction)) return false;
                    if (fraction < -slack || fraction > 1.0 + slack) {
                        if (point.distanceTo(primitive.segment.a) <= options.tolerance.evaluation) {
                            fraction = 0.0;
                        } else if (point.distanceTo(primitive.segment.b) <= options.tolerance.evaluation) {
                            fraction = 1.0;
                        } else {
                            return false;
                        }
                    }
                    fraction = std::clamp(fraction, 0.0, 1.0);
                    parameter = primitive.parameter0 + (primitive.parameter1 - primitive.parameter0) * fraction;
                    return std::isfinite(parameter);
                }
                const RS_Vector axis = primitive.segment.b - primitive.segment.a;
                const double lengthSquared = dot(axis, axis);
                if (!(lengthSquared > 0.0)) return false;
                fraction = dot(point - primitive.segment.a, axis) / lengthSquared;
                const double parameterSlack = 128.0 * std::numeric_limits<double>::epsilon();
                if (!std::isfinite(fraction)) return false;
                if (fraction < -parameterSlack || fraction > 1.0 + parameterSlack) {
                    if (point.distanceTo(primitive.segment.a) <= options.tolerance.evaluation) {
                        fraction = 0.0;
                    } else if (point.distanceTo(primitive.segment.b) <= options.tolerance.evaluation) {
                        fraction = 1.0;
                    } else {
                        return false;
                    }
                }
                fraction = std::clamp(fraction, 0.0, 1.0);
                parameter = primitive.parameter0 + (primitive.parameter1 - primitive.parameter0) * fraction;
                return std::isfinite(parameter);
            };
            found.status = LC_IntersectionStatus::Ok;
            for (std::size_t i = 0; i < primitives.size() && found.status == LC_IntersectionStatus::Ok; ++i) {
                for (std::size_t j = i + 1; j < primitives.size(); ++j) {
                    if (found.work.totalBoxPairs >= query.maxBoxPairs) {
                        found.status = LC_IntersectionStatus::LimitExceeded;
                        break;
                    }
                    ++found.work.totalBoxPairs;
                    ++found.work.candidateBoxPairs;
                    const LC_OffsetSegment& first = primitives[i].segment;
                    const LC_OffsetSegment& second = primitives[j].segment;
                    auto roots = segmentIntersections(first, second, 0.0);
                    if (roots.empty()) {
                        const double separation = segmentDistance(first, second);
                        if (separation <= options.tolerance.nodeMerge) {
                            if (normalized && frameError > 0.0 &&
                                separation <= std::min({frameError, options.tolerance.nodeMerge,
                                                        options.tolerance.evaluation})) {
                                roots = segmentIntersections(first, second,
                                    std::min(options.tolerance.evaluation, options.tolerance.nodeMerge));
                            }
                            nearUnresolvedPrimitivePair = nearUnresolvedPrimitivePair || roots.empty();
                        }
                    }
                    if (roots.size() > 1 && !first.arc && !second.arc) {
                        found.status = LC_IntersectionStatus::AmbiguousTopology;
                        found.hasFailureDomain = true;
                        found.failureDomain = {i, j,
                            LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                            LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                        break;
                    }
                    if (roots.size() > 1 && first.arc && second.arc && first.centre == second.centre &&
                        first.radius == second.radius) {
                        found.status = LC_IntersectionStatus::AmbiguousTopology;
                        found.hasFailureDomain = true;
                        found.failureDomain = {i, j, LC_Interval::hull(0.0, 2.0 * M_PI),
                                               LC_Interval::hull(0.0, 2.0 * M_PI)};
                        break;
                    }
                    if (roots.size() > query.maxGeneratedItems - found.work.generatedItems ||
                        roots.size() > edgeLimit / 2 - found.intersections.size()) {
                        found.status = LC_IntersectionStatus::LimitExceeded;
                        break;
                    }
                    for (const RS_Vector& point : roots) {
                        double parameterA = 0.0;
                        double parameterB = 0.0;
                        double fractionA = 0.0;
                        double fractionB = 0.0;
                        if (!parameterAt(primitives[i], point, parameterA, fractionA) ||
                            !parameterAt(primitives[j], point, parameterB, fractionB)) {
                            found.status = LC_IntersectionStatus::AmbiguousTopology;
                            found.hasFailureDomain = true;
                            found.failureDomain = {i, j,
                                LC_Interval::hull(primitives[i].parameter0, primitives[i].parameter1),
                                LC_Interval::hull(primitives[j].parameter0, primitives[j].parameter1)};
                            break;
                        }
                        LC_ParametricIntersection::Kind kind = LC_ParametricIntersection::Kind::Transverse;
                        const RS_Vector tangentA = first.arc
                            ? RS_Vector{-(point.y - first.centre.y), point.x - first.centre.x} *
                                  std::copysign(1.0, first.sweep)
                            : first.b - first.a;
                        const RS_Vector tangentB = second.arc
                            ? RS_Vector{-(point.y - second.centre.y), point.x - second.centre.x} *
                                  std::copysign(1.0, second.sweep)
                            : second.b - second.a;
                        const double tangentScale = tangentA.magnitude() * tangentB.magnitude();
                        if ((fractionA == 0.0 || fractionA == 1.0 || fractionB == 0.0 || fractionB == 1.0)) {
                            kind = LC_ParametricIntersection::Kind::Endpoint;
                        } else if (tangentScale > 0.0 &&
                                   std::abs(cross(tangentA, tangentB)) <=
                                       256.0 * std::numeric_limits<double>::epsilon() * tangentScale) {
                            kind = LC_ParametricIntersection::Kind::Tangent;
                        }
                        LC_ParametricIntersection event;
                        event.branchA = primitives[i].branch;
                        event.parameterA = parameterA;
                        event.branchB = primitives[j].branch;
                        event.parameterB = parameterB;
                        event.point = point;
                        event.point.z = 0.0;
                        event.kind = kind;
                        found.intersections.push_back(event);
                        ++found.work.generatedItems;
                    }
                    if (found.status != LC_IntersectionStatus::Ok) break;
                }
            }
            usedExactArrangement = true;
        }
    }
    // Exact primitive noding can miss a near-contact after a rigid-frame
    // transform. Let the bounded interval solver certify it or refuse.
    if (usedExactArrangement) {
        result.intersectionDiagnostics.regionArrangementWork.exactPrimitiveNoding = true;
        result.intersectionDiagnostics.regionArrangementWork.exact = found.work;
    }
    if (!usedExactArrangement || found.status == LC_IntersectionStatus::AmbiguousTopology ||
        (found.status == LC_IntersectionStatus::Ok && nearUnresolvedPrimitivePair)) {
        const LC_IntersectionWorkStats exactWork = found.work;
        LC_IntersectionOptions remaining = query;
        if (usedExactArrangement) {
            if (exactWork.totalBoxPairs >= query.maxBoxPairs ||
                exactWork.generatedItems >= query.maxGeneratedItems) {
                found.status = LC_IntersectionStatus::LimitExceeded;
                found.intersections.clear();
            } else {
                remaining.maxBoxPairs -= exactWork.totalBoxPairs;
                remaining.maxGeneratedItems -= exactWork.generatedItems;
                found = findIntersections(CompositeCurves{parts}, remaining);
                result.intersectionDiagnostics.regionArrangementWork.intervalFallback = true;
                result.intersectionDiagnostics.regionArrangementWork.intervalSolver = found.work;
                found.work.totalBoxPairs += exactWork.totalBoxPairs;
                found.work.candidateBoxPairs += exactWork.candidateBoxPairs;
                found.work.generatedItems += exactWork.generatedItems;
            }
        } else {
            found = findIntersections(CompositeCurves{parts}, remaining);
            result.intersectionDiagnostics.regionArrangementWork.intervalSolver = found.work;
        }
    }
    result.intersectionDiagnostics.nodeMatchComparisons = 0;
    result.intersectionDiagnostics.regionArrangementWork.evaluated = true;
    recordIntersectionDiagnostics(result.intersectionDiagnostics, found,
                                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::RegionBoundary);
    if (found.status != LC_IntersectionStatus::Ok) {
        result.intersectionDiagnostics.failureSite = FailureSite::CandidateArrangement;
        return fromIntersectionStatus(found.status);
    }
    // Both occurrences consume a cut, including cuts on node circles.
    if (found.intersections.size() > edgeLimit / 2) return limitExceeded(FailureSite::CandidateArrangement);
    size_t cutCount = 2 * found.intersections.size();
    std::vector<std::vector<Occurrence>> offsetCuts(candidates.size());
    std::vector<std::vector<std::pair<double, RS_Vector>>> arcCuts(nodes.size());
    std::vector<RS_Vector> boundaries;
    auto place = [&](const size_t branch, const double t, const RS_Vector& point) {
        if (branch >= firstCircle) {
            arcCuts[branch - firstCircle].emplace_back(t, point);
            return;
        }
        const auto next = std::upper_bound(firstBranch.begin(), firstBranch.end(), branch);
        const auto c = static_cast<size_t>(next - firstBranch.begin() - 1);
        offsetCuts[c].push_back({branch - firstBranch[c], t, point});
    };
    for (const LC_ParametricIntersection& x : found.intersections) {
        place(x.branchA, x.parameterA, x.point);
        place(x.branchB, x.parameterB, x.point);
        boundaries.push_back(x.point);
    }
    // A boundary offset ends on the radius-|d| circle at a source node by
    // construction. Preserve that endpoint as a circle cut even when exact
    // primitive noding loses a near-tangent contact to round-off.
    for (const Candidate& candidate : candidates) {
        for (const LC_OffsetBranch& branch : candidate.branches) {
            if (branch.cubicPieces.empty()) continue;
            const std::array<std::pair<double, RS_Vector>, 2> endpoints{{
                {candidate.sourceStart, branch.cubicPieces.front().bezier[0]},
                {candidate.sourceEnd, branch.cubicPieces.back().bezier[3]}}};
            for (const auto& [parameter, point] : endpoints) {
                LC_CurveJet sourceJet;
                if (!source.jet(parameter, LC_CurveEvaluationSide::Interior, sourceJet)) continue;
                for (std::size_t n = 0; n < nodes.size(); ++n) {
                    if (!chargeComparison()) return limitExceeded(FailureSite::CandidateArrangement);
                    if (sourceJet.point.distanceTo(nodes[n]) > options.tolerance.nodeMerge ||
                        std::abs(point.distanceTo(nodes[n]) - magnitude) > options.tolerance.nodeMerge) {
                        continue;
                    }
                    double angle = std::atan2(point.y - nodes[n].y, point.x - nodes[n].x);
                    if (angle < 0.0) angle += 2.0 * M_PI;
                    const double endpointSlack = 128.0 * std::numeric_limits<double>::epsilon() * 2.0 * M_PI;
                    if (angle >= 2.0 * M_PI - endpointSlack) angle = 0.0;
                    auto& cuts = arcCuts[n];
                    auto nearest = cuts.end();
                    double nearestDistance = options.tolerance.nodeMerge;
                    for (auto at = cuts.begin(); at != cuts.end(); ++at) {
                        if (!chargeComparison()) return limitExceeded(FailureSite::CandidateArrangement);
                        const double gap = at->second.distanceTo(point);
                        if (gap <= nearestDistance) {
                            nearestDistance = gap;
                            nearest = at;
                        }
                    }
                    if (nearest == cuts.end()) {
                        if (cutCount >= edgeLimit) return limitExceeded(FailureSite::CandidateArrangement);
                        ++cutCount;
                        cuts.emplace_back(angle, point);
                    } else if (nearestDistance > options.tolerance.evaluation) {
                        nearest->first = angle;
                        nearest->second = point;
                    }
                }
            }
        }
    }
    for (size_t c = 0; c < candidates.size(); ++c) {
        const LC_CurveOffsetStatus status = insertOccurrences(*candidates[c].part, *offsetCurves[c],
                                                              candidates[c].signedDistance, speedFloor, options,
                                                              offsetCuts[c], candidates[c].branches);
        if (status != LC_CurveOffsetStatus::Ok) {
            result.intersectionDiagnostics.failureSite = FailureSite::CandidateSplit;
            return status;
        }
    }
    // Keep the existing vector equality tolerance when identifying split points.
    std::sort(boundaries.begin(), boundaries.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
    const auto boundaryStatus = [&](const RS_Vector& v, bool& split) {
        const double slack = std::max(RS_TOLERANCE, 8.0 * g_eps * std::abs(v.x));
        auto it = std::lower_bound(boundaries.begin(), boundaries.end(), v.x - slack,
                                   [](const RS_Vector& p, double x) { return p.x < x; });
        for (; it != boundaries.end() && it->x <= v.x + slack; ++it) {
            if (!chargeComparison()) return false;
            if (*it == v) {
                split = true;
                break;
            }
        }
        return true;
    };

    // 6. candidate fragments, each with the result on its left if kept
    struct Piece {
        std::vector<LC_OffsetCubicPiece> pieces;
        RS_Vector sample;
        RS_Vector alternative[2];
    };
    std::vector<Piece> pieces;
    for (const Candidate& candidate : candidates) {
        for (const LC_OffsetBranch& branch : candidate.branches) {
            if (pieces.size() >= edgeLimit) return limitExceeded(FailureSite::CandidateSplit);
            std::vector<std::vector<LC_OffsetCubicPiece>> runs(1);
            for (size_t k = 0; k < branch.cubicPieces.size(); ++k) {
                runs.back().push_back(branch.cubicPieces[k]);
                if (k + 1 == branch.cubicPieces.size()) continue;
                bool split = false;
                if (!boundaryStatus(branch.cubicPieces[k].bezier[3], split))
                    return limitExceeded(FailureSite::CandidateSplit);
                if (split) {
                    if (runs.size() >= edgeLimit - pieces.size()) return limitExceeded(FailureSite::CandidateSplit);
                    runs.emplace_back();
                }
            }
            for (std::vector<LC_OffsetCubicPiece>& run : runs) {
                Piece piece;
                const double where[3] = {0.5, 0.25, 0.75};
                RS_Vector samples[3];
                for (int k = 0; k < 3; ++k) {
                    const LC_OffsetCubicPiece& at =
                        run[std::min(run.size() - 1, static_cast<size_t>(where[k] * static_cast<double>(run.size())))];
                    OffsetJet q;
                    if (computeOffsetJet(*candidate.part, candidate.signedDistance, speedFloor,
                                         0.5 * (at.provenance.sourceT0 + at.provenance.sourceT1),
                                         LC_CurveEvaluationSide::Interior, q) != LC_CurveOffsetStatus::Ok) {
                        return LC_CurveOffsetStatus::FitFailed;
                    }
                    samples[k] = q.point;
                }
                piece.sample = samples[0];
                piece.alternative[0] = samples[1];
                piece.alternative[1] = samples[2];
                // back to the source's own parameters and spans
                for (LC_OffsetCubicPiece& p : run) {
                    LC_OffsetBranchProvenance& v = p.provenance;
                    std::tie(v.sourceT0, v.sourceT1) = candidate.part->sourceInterval(v.sourceT0, v.sourceT1);
                    const double middle = 0.5 * (v.sourceT0 + v.sourceT1);
                    v.sourceSpan = static_cast<size_t>(std::upper_bound(breaks.begin(), breaks.end(), middle) -
                                                       breaks.begin()) - 1;
                }
                if (candidate.reverse) {
                    std::reverse(run.begin(), run.end());
                    for (LC_OffsetCubicPiece& p : run) {
                        std::reverse(p.bezier.begin(), p.bezier.end());
                        std::swap(p.provenance.sourceT0, p.provenance.sourceT1);
                        p.provenance.forward = false;
                    }
                }
                piece.pieces = std::move(run);
                pieces.push_back(std::move(piece));
            }
        }
    }
    for (size_t n = 0; n < nodes.size(); ++n) {
        std::vector<std::pair<double, RS_Vector>>& at = arcCuts[n];
        std::sort(at.begin(), at.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        if (at.empty()) {
            if (cutCount >= edgeLimit) return limitExceeded(FailureSite::CandidateSplit);
            ++cutCount;
            at.emplace_back(0.0, nodes[n] + RS_Vector{magnitude, 0.0});
        }
        for (size_t k = 0; k < at.size(); ++k) {
            const double a0 = at[k].first;
            const double a1 = (k + 1 < at.size()) ? at[k + 1].first : at.front().first + 2.0 * M_PI;
            if (!(a1 > a0)) {
                continue;
            }
            if (pieces.size() >= edgeLimit) return limitExceeded(FailureSite::CandidateSplit);
            // counter-clockwise the grown region is inside the circle, on the left
            const bool ccw = dilate;
            const double from = ccw ? a0 : a1;
            const double to = ccw ? a1 : a0;
            const int count = std::max(1, static_cast<int>(std::ceil(std::abs(to - from) / (M_PI / 8.0))));
            Piece piece;
            for (int j = 0; j < count; ++j) {
                LC_OffsetCubicPiece arc;
                const double s0 = from + (to - from) * j / count;
                const double s1 = from + (to - from) * (j + 1) / count;
                arc.provenance.sourceT0 = s0;
                arc.provenance.sourceT1 = s1;
                arc.provenance.signedDistance = magnitude;
                arc.provenance.arcCentre = nodes[n];
                arc.bezier = arcPiece(nodes[n], magnitude, s0, s1);
                piece.pieces.push_back(arc);
            }
            // its ends are the nodes it was split at, exactly
            piece.pieces.front().bezier[0] = ccw ? at[k].second : at[(k + 1) % at.size()].second;
            piece.pieces.back().bezier[3] = ccw ? at[(k + 1) % at.size()].second : at[k].second;
            for (size_t j = 1; j < piece.pieces.size(); ++j) {
                piece.pieces[j].bezier[0] = piece.pieces[j - 1].bezier[3];
            }
            const double mid = 0.5 * (a0 + a1);
            piece.sample = nodes[n] + RS_Vector{std::cos(mid), std::sin(mid)} * magnitude;
            const double q1 = a0 + 0.25 * (a1 - a0);
            const double q3 = a0 + 0.75 * (a1 - a0);
            piece.alternative[0] = nodes[n] + RS_Vector{std::cos(q1), std::sin(q1)} * magnitude;
            piece.alternative[1] = nodes[n] + RS_Vector{std::cos(q3), std::sin(q3)} * magnitude;
            pieces.push_back(std::move(piece));
        }
    }

    // 7. keep what bounds the result: outside the region (dilate) or inside, and no nearer than |d|
    // An empty interval list tells visibility to use every span directly,
    // avoiding a scan of all intervals for each span of a simple contour.
    if (crossings.intersections.empty() && boundaryIntervals.size() == spans) boundaryIntervals.clear();
    const double rho = magnitude - (options.tolerance.requestedGeometry + options.tolerance.classification);
    std::vector<size_t> kept;
    size_t removed = 0;
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece& piece = pieces[i];
        double size = 0.0;
        for (const LC_OffsetCubicPiece& p : piece.pieces) {
            for (const RS_Vector& v : p.bezier) {
                size = std::max(size, v.distanceTo(piece.pieces.front().bezier[0]));
            }
        }
        if (size <= options.tolerance.nodeMerge) {
            ++removed;
            continue;
        }
        int decision = -1;
        for (const RS_Vector& sample : {piece.sample, piece.alternative[0], piece.alternative[1]}) {
            int winding = 0;
            const auto status = windingNumber(source, sample, winding, boxes, options.maxDistanceMapBoxes);
            if (status == LC_CurveOffsetStatus::LimitExceeded)
                return limitExceeded(FailureSite::CandidateClassification);
            if (status != LC_CurveOffsetStatus::Ok) continue;
            const bool inside = included(winding, options.fillRule);
            if (inside == dilate) {
                decision = 0; // inside a grown region, or outside a shrunk one
                break;
            }
            const Visibility seen =
                visibility(source, boundaryIntervals, sample, rho, boxes, options.maxDistanceMapBoxes);
            if (seen != Visibility::Undecided) {
                decision = seen == Visibility::Visible ? 1 : 0;
                break;
            }
        }
        if (decision < 0) {
            result.intersectionDiagnostics.failureSite = FailureSite::CandidateClassification;
            return boxes > options.maxDistanceMapBoxes ? limitExceeded(FailureSite::CandidateClassification)
                                                       : LC_CurveOffsetStatus::AmbiguousTopology;
        }
        if (decision == 1) {
            const auto sameGeometry = [&](const size_t prior) {
                const std::vector<LC_OffsetCubicPiece>& priorPieces = pieces[prior].pieces;
                if (priorPieces.size() != piece.pieces.size()) {
                    return false;
                }
                for (size_t part = 0; part < priorPieces.size(); ++part) {
                    for (size_t control = 0; control < piece.pieces[part].bezier.size(); ++control) {
                        if (priorPieces[part].bezier[control].distanceTo(piece.pieces[part].bezier[control]) >
                            options.tolerance.evaluation) {
                            return false;
                        }
                    }
                }
                return true;
            };
            bool duplicate = false;
            for (const size_t prior : kept) {
                if (!chargeComparison()) return limitExceeded(FailureSite::CandidateClassification);
                if (sameGeometry(prior)) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                ++removed;
            } else {
                kept.push_back(i);
            }
        }
        else {
            ++removed;
        }
    }

    // 8. chain into cycles
    size_t remainingPieces = budget.maxCubicPieces;
    std::vector<bool> used(pieces.size(), false);
    for (const size_t first : kept) {
        if (used[first]) {
            continue;
        }
        if (cycles.size() >= options.maxOutputBranches) return limitExceeded(FailureSite::CycleAssembly);
        LC_OffsetBranch cycle;
        size_t current = first;
        while (true) {
            used[current] = true;
            const auto& run = pieces[current].pieces;
            if (run.size() > remainingPieces) return limitExceeded(FailureSite::CycleAssembly);
            remainingPieces -= run.size();
            cycle.cubicPieces.insert(cycle.cubicPieces.end(), run.begin(), run.end());
            const RS_Vector end = cycle.cubicPieces.back().bezier[3];
            size_t next = pieces.size();
            for (const size_t k : kept) {
                if (!chargeComparison()) return limitExceeded(FailureSite::CycleAssembly);
                if (used[k]) continue;
                const double gap = end.distanceTo(pieces[k].pieces.front().bezier[0]);
                if (gap <= options.tolerance.nodeMerge) {
                    if (next != pieces.size()) {
                        result.intersectionDiagnostics.failureSite = FailureSite::CycleAssembly;
                        result.intersectionDiagnostics.cycleAssemblyFailure =
                            LC_CurveOffsetGeometryResult::IntersectionDiagnostics::CycleAssemblyFailure::
                                MultipleContinuations;
                        return LC_CurveOffsetStatus::AmbiguousTopology; // cycles touching at a point
                    }
                    next = k;
                }
            }
            const double closureGap = end.distanceTo(cycle.cubicPieces.front().bezier[0]);
            const bool closes = closureGap <= options.tolerance.nodeMerge;
            if (closes && next != pieces.size()) {
                result.intersectionDiagnostics.failureSite = FailureSite::CycleAssembly;
                result.intersectionDiagnostics.cycleAssemblyFailure =
                    LC_CurveOffsetGeometryResult::IntersectionDiagnostics::CycleAssemblyFailure::TouchingCycles;
                return LC_CurveOffsetStatus::AmbiguousTopology; // another cycle touches it at its start
            }
            if (closes) {
                cycle.cubicPieces.back().bezier[3] = cycle.cubicPieces.front().bezier[0];
                break;
            }
            if (next == pieces.size()) {
                result.intersectionDiagnostics.failureSite = FailureSite::CycleAssembly;
                result.intersectionDiagnostics.cycleAssemblyFailure =
                    LC_CurveOffsetGeometryResult::IntersectionDiagnostics::CycleAssemblyFailure::OpenBoundary;
                double nearestStart = std::numeric_limits<double>::infinity();
                size_t nearestStartIndex = pieces.size();
                for (const size_t k : kept) {
                    if (!chargeComparison()) return limitExceeded(FailureSite::CycleAssembly);
                    const double gap = end.distanceTo(pieces[k].pieces.front().bezier[0]);
                    if (gap < nearestStart) {
                        nearestStart = gap;
                        nearestStartIndex = k;
                    }
                }
                if (nearestStartIndex == pieces.size()) {
                    return LC_CurveOffsetStatus::AmbiguousTopology;
                }
                result.intersectionDiagnostics.cycleAssemblyEndpointGap = nearestStart;
                result.intersectionDiagnostics.cycleAssemblyOpenEnd = end;
                result.intersectionDiagnostics.cycleAssemblyNearestStart =
                    pieces[nearestStartIndex].pieces.front().bezier[0];
                result.intersectionDiagnostics.cycleAssemblyOpenSourceSpan =
                    cycle.cubicPieces.back().provenance.sourceSpan;
                result.intersectionDiagnostics.cycleAssemblyNearestSourceSpan =
                    pieces[nearestStartIndex].pieces.front().provenance.sourceSpan;
                return LC_CurveOffsetStatus::AmbiguousTopology; // a boundary that does not close
            }
            // Candidate endpoints at a shared region node can differ by
            // floating-point construction error. Snap only a unique match
            // already certified within the configured node-merge tolerance.
            cycle.cubicPieces.back().bezier[3] = pieces[next].pieces.front().bezier[0];
            current = next;
        }
        cycle.closed = true;
        cycles.push_back(std::move(cycle));
    }
    result.intersections.clear();
    result.offsetIntersections = found.intersections.size();
    result.removedIntervals = removed;
    result.maxObservedError = maxObservedFitError;
    return LC_CurveOffsetStatus::Ok;
}


} // namespace LC_CurveOffsetInternal
