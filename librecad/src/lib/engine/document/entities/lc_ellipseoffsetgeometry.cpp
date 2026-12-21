/*******************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 * Copyright (C) 2026 LibreCAD.org
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later version.
 * This program is distributed WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details. You should have received a copy along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 ******************************************************************************/

#include "lc_ellipseoffsetgeometry.h"
#include "lc_ellipseoffsetgeometrydetail.h"
#include "lc_offsetcachecontacts.h"
#include "lc_offsetcontactmatching.h"
#include "lc_offsetpathsearch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include <boost/math/tools/toms748_solve.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include "rs_math.h"
#include "rs_spline.h"

using namespace LC_EllipseOffsetGeometry::detail;

namespace {

double wrapped(const double angle) {
    if (angle >= 0.0 && angle < turn) {
        return angle;
    }
    // fmod by the rounded double 2*pi disagrees with libm's reduction at large arguments.
    double result = std::atan2(std::sin(angle), std::cos(angle));
    if (result < 0.0) {
        result += turn;
    }
    return result < turn ? result : 0.0;
}

double invalidNumber() {
    return std::numeric_limits<double>::quiet_NaN();
}


RS_Vector checked(const RS_Vector& point) {
    return LC_EllipseOffsetGeometry::isFinite2D(point) ? point : RS_Vector{false};
}


RS_Vector farEllipseFoot(const RS_Vector& query, const double ratio, const double axisScale) {
    const double absoluteX = std::abs(query.x);
    const double weightedY = std::abs(ratio * query.y);
    if (axisScale > 0.0 && absoluteX >= axisScale && weightedY == 0.0) {
        return RS_Vector{std::copysign(1.0, query.x), 0.0};
    }
    auto tolerance = boost::math::tools::eps_tolerance<double>(48);
    if (absoluteX < axisScale && weightedY < axisScale * 1e-8) {
        const double unitX = absoluteX / axisScale;
        const double unitY = weightedY / axisScale;
        // On an extremely thin ellipse the multiplier can underflow; the angular root is well scaled instead.
        if (unitX <= 64.0 * std::numeric_limits<double>::epsilon()) {
            return RS_Vector{0.0, std::copysign(ratio, query.y)};
        }
        const auto residual = [&](const double angle) {
            const double c = std::cos(angle);
            return std::sin(angle) * ((1.0 - ratio * ratio) * c - unitX) + unitY * c;
        };
        boost::uintmax_t iterations = 100;
        const auto bracket = boost::math::tools::toms748_solve(residual, 0.0, M_PI_2, tolerance, iterations);
        if (!tolerance(bracket.first, bracket.second)) {
            return RS_Vector{false};
        }
        const double angle = bracket.first + (bracket.second - bracket.first) * 0.5;
        return RS_Vector{std::copysign(std::cos(angle), query.x),
                         std::copysign(ratio * std::sin(angle), query.y)};
    }
    const double scale = std::hypot(query.x, ratio * query.y);
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return RS_Vector{false};
    }
    const double x = query.x / scale;
    const double y = (ratio * query.y) / scale;
    const double majorTerm = axisScale / scale;
    const double minorTerm = ratio * (ratio * majorTerm);
    const auto quotient = [](const double numerator, const double denominator) {
        if (numerator == 0.0) {
            return 0.0;
        }
        const double cap = std::numeric_limits<double>::max() / 4.0;
        return std::clamp(numerator / denominator, -cap, cap);
    };
    // The exterior closest-point multiplier is nonnegative. Scale it so its root stays in [0, 2].
    const auto residual = [&](const double u) {
        return std::hypot(quotient(x, majorTerm + u), quotient(y, minorTerm + u)) - 1.0;
    };
    const double low = residual(0.0);
    const double high = residual(2.0);
    if (!(low > 0.0) || !(high < 0.0)) {
        return RS_Vector{false};
    }
    boost::uintmax_t iterations = 100;
    const auto bracket = boost::math::tools::toms748_solve(residual, 0.0, 2.0, low, high,
        tolerance, iterations);
    if (!tolerance(bracket.first, bracket.second)) {
        return RS_Vector{false};
    }
    const double u = bracket.first + (bracket.second - bracket.first) * 0.5;
    const double px = quotient(x, majorTerm + u);
    const double py = quotient(y, minorTerm + u);
    if (std::abs(std::hypot(px, py) - 1.0) > 256.0 * std::numeric_limits<double>::epsilon()) {
        return RS_Vector{false};
    }
    const double parameter = std::atan2(py, px);
    return RS_Vector{std::cos(parameter), ratio * std::sin(parameter)};
}
} // namespace

namespace LC_EllipseOffsetGeometry {

WorkBudget::WorkBudget(const LC_OffsetCheckLimits& limits) : m_limits{limits} {
    if (limits.maxCacheSpans == 0 || limits.maxVertices == 0 || limits.maxDistancePairs == 0 ||
        limits.maxDepth == 0 || limits.maxOrderingComparisons == 0) {
        latchInvalidInput();
    }
}

BudgetStatus WorkBudget::status() const {
    return m_status;
}

const CheckWork& WorkBudget::consumed() const {
    return m_work;
}

const LC_OffsetCheckLimits& WorkBudget::limits() const {
    return m_limits;
}

std::size_t WorkBudget::remainingPieces() const {
    return m_status == BudgetStatus::Ok ? m_limits.maxCacheSpans - m_work.cacheSpans : 0;
}

std::size_t WorkBudget::remainingVertices() const {
    return m_status == BudgetStatus::Ok ? m_limits.maxVertices - m_work.vertices : 0;
}

std::size_t WorkBudget::remainingPairs() const {
    return m_status == BudgetStatus::Ok ? m_limits.maxDistancePairs - m_work.distancePairs : 0;
}

std::size_t WorkBudget::remainingOrderingComparisons() const {
    return m_status == BudgetStatus::Ok ? m_limits.maxOrderingComparisons - m_work.orderingComparisons : 0;
}

bool WorkBudget::consume(const std::size_t count, const std::size_t limit, std::size_t& used) {
    if (m_status != BudgetStatus::Ok) {
        return false;
    }
    if (count > limit - used) {
        m_status = BudgetStatus::LimitExceeded;
        return false;
    }
    used += count;
    return true;
}

bool WorkBudget::consumePieces(const std::size_t count) {
    return consume(count, m_limits.maxCacheSpans, m_work.cacheSpans);
}

bool WorkBudget::consumeVertices(const std::size_t count) {
    return consume(count, m_limits.maxVertices, m_work.vertices);
}

bool WorkBudget::consumePairs(const std::size_t count) {
    return consume(count, m_limits.maxDistancePairs, m_work.distancePairs);
}

bool WorkBudget::consumeOrderingComparisons(const std::size_t count) {
    return consume(count, m_limits.maxOrderingComparisons, m_work.orderingComparisons);
}

bool WorkBudget::adoptCoreWork(const LC_IntersectionWorkStats& before, const LC_IntersectionWorkStats& after) {
    if (after.generatedItems < before.generatedItems || after.totalBoxPairs < before.totalBoxPairs ||
        after.orderingComparisons < before.orderingComparisons || after.deepest() < before.deepest()) {
        latchInvalidInput();
        return false;
    }
    return adoptWork({0, after.generatedItems - before.generatedItems,
        after.totalBoxPairs - before.totalBoxPairs, after.deepest(),
        after.orderingComparisons - before.orderingComparisons});
}

bool WorkBudget::adoptWork(const CheckWork& delta) {
    if (m_status != BudgetStatus::Ok) {
        return false;
    }
    // Subtract before adding to reject both capacity excess and arithmetic overflow.
    if (delta.cacheSpans > m_limits.maxCacheSpans - m_work.cacheSpans ||
        delta.vertices > m_limits.maxVertices - m_work.vertices ||
        delta.distancePairs > m_limits.maxDistancePairs - m_work.distancePairs ||
        delta.orderingComparisons > m_limits.maxOrderingComparisons - m_work.orderingComparisons ||
        delta.deepest > m_limits.maxDepth) {
        latchLimitExceeded();
        return false;
    }
    const CheckWork next{m_work.cacheSpans + delta.cacheSpans,
                         m_work.vertices + delta.vertices,
                         m_work.distancePairs + delta.distancePairs,
                         std::max(m_work.deepest, delta.deepest),
                         m_work.orderingComparisons + delta.orderingComparisons};
    m_work = next;
    return true;
}

bool WorkBudget::admitSubdivision(const SubdivisionKind kind) {
    switch (kind) {
    case SubdivisionKind::Candidate: return adoptWork({2, 2});
    case SubdivisionKind::Proof: return adoptWork({0, 2});
    }
    latchInvalidInput();
    return false;
}

bool WorkBudget::checkDepth(const unsigned cacheDepth, const unsigned referenceDepth) {
    if (cacheDepth > m_limits.maxDepth || referenceDepth > m_limits.maxDepth - cacheDepth) {
        latchLimitExceeded();
        return false;
    }
    return checkDepth(cacheDepth + referenceDepth);
}

bool WorkBudget::checkDepth(const unsigned depth) {
    if (m_status != BudgetStatus::Ok) {
        return false;
    }
    if (depth > m_limits.maxDepth) {
        m_status = BudgetStatus::LimitExceeded;
        return false;
    }
    m_work.deepest = std::max(m_work.deepest, depth);
    return true;
}

unsigned WorkBudget::depthLimit() const {
    return m_limits.maxDepth;
}

void WorkBudget::latchLimitExceeded() {
    if (m_status == BudgetStatus::Ok) {
        m_status = BudgetStatus::LimitExceeded;
    }
}

void WorkBudget::latchInvalidInput() {
    if (m_status == BudgetStatus::Ok) {
        m_status = BudgetStatus::InvalidInput;
    }
}


std::optional<CacheLayoutCounts> cacheLayoutCounts(const std::size_t degree, const std::size_t spans) noexcept {
    if ((degree != 1 && degree != 3) || spans == 0 ||
        spans > (std::numeric_limits<std::size_t>::max() - degree - 2) / degree) { return {}; }
    return CacheLayoutCounts{spans, degree * spans + 1, degree * spans + degree + 2};
}

std::optional<CacheLayoutCounts> cacheLayoutCountsFromControls(const std::size_t degree,
                                                            const std::size_t controls) noexcept {
    if ((degree != 1 && degree != 3) || controls < degree + 1 || (controls - 1) % degree != 0) { return {}; }
    return cacheLayoutCounts(degree, (controls - 1) / degree);
}

CacheLayoutResult inspectCacheLayout(const RS_SplineData& cache, WorkBudget& budget) {
    CacheLayoutResult result;
    const auto finish = [&]() { result.work = budget.consumed(); return std::move(result); };
    if (budget.status() != BudgetStatus::Ok) {
        if (budget.status() == BudgetStatus::LimitExceeded) { result.status = CacheLayoutStatus::LimitExceeded; }
        return finish();
    }
    result.status = CacheLayoutStatus::InvalidLayout;
    const std::size_t degree = cache.degree;
    const std::size_t controls = cache.controlPoints.size();
    if ((degree != 1 && degree != 3) || controls < degree + 1 ||
        cache.knotslist.size() != controls + degree + 1 || cache.weights.size() != controls ||
        cache.type != RS_SplineData::SplineType::ClampedOpen || !cache.fitPoints.empty() ||
        cache.savedOpenType != RS_SplineData::SplineType::ClampedOpen || !cache.savedOpenKnots.empty())
        return finish();
    if (controls > budget.limits().maxVertices) {
        budget.latchLimitExceeded(); result.status = CacheLayoutStatus::LimitExceeded;
        return finish();
    }

    std::size_t groupCount = 1;
    bool hasDiscontinuousJoin = false;
    for (std::size_t begin = 0; begin < cache.knotslist.size();) {
        std::size_t end = begin + 1;
        while (end < cache.knotslist.size() && cache.knotslist[end] == cache.knotslist[begin]) ++end;
        if (begin != 0 && end != cache.knotslist.size() && end - begin == degree + 1)
            hasDiscontinuousJoin = true;
        if (end < cache.knotslist.size()) ++groupCount;
        begin = end;
    }
    if (groupCount < 2) return finish();
    const auto standardCounts = cacheLayoutCountsFromControls(degree, controls);
    const std::size_t spanCount = standardCounts && !hasDiscontinuousJoin
        ? standardCounts->spans : groupCount - 1;
    if (spanCount > budget.limits().maxCacheSpans || spanCount > result.spans.max_size() ||
        controls > budget.limits().maxVertices) {
        budget.latchLimitExceeded(); result.status = CacheLayoutStatus::LimitExceeded;
        return finish();
    }
    if (!budget.adoptWork({spanCount, controls})) {
        result.status = CacheLayoutStatus::LimitExceeded;
        return finish();
    }

    struct KnotGroup { std::size_t begin; std::size_t end; double value; };
    std::vector<KnotGroup> groups;
    groups.reserve(std::min(cache.knotslist.size(), budget.limits().maxCacheSpans + 1));
    for (std::size_t begin = 0; begin < cache.knotslist.size();) {
        const double value = cache.knotslist[begin];
        if (!std::isfinite(value) || (!groups.empty() && !(groups.back().value < value))) return finish();
        std::size_t end = begin + 1;
        while (end < cache.knotslist.size() && cache.knotslist[end] == value) ++end;
        const std::size_t multiplicity = end - begin;
        const bool endpoint = groups.empty() || end == cache.knotslist.size();
        if ((endpoint && multiplicity != degree + 1) ||
            (!endpoint && multiplicity != degree && multiplicity != degree + 1)) return finish();
        groups.push_back({begin, end, value});
        begin = end;
    }
    if (groups.size() < 2 || groups.size() - 1 != spanCount) return finish();

    std::size_t controlOffset = 0;
    for (std::size_t group = 1; group + 1 < groups.size(); ++group) {
        const std::size_t multiplicity = groups[group].end - groups[group].begin;
        if (controlOffset > controls - (degree + 1) || multiplicity > controls) return finish();
        controlOffset += multiplicity;
    }
    if (controlOffset + degree + 1 != controls) return finish();
    for (std::size_t i = 0; i < controls; ++i) {
        if (!isFinite2D(cache.controlPoints[i]) || !std::isfinite(cache.weights[i]) || cache.weights[i] != 1.0)
            return finish();
    }

    result.spans.reserve(groups.size() - 1);
    controlOffset = 0;
    for (std::size_t group = 0; group + 1 < groups.size(); ++group) {
        CacheSpan span;
        span.degree = degree;
        span.controlOffset = controlOffset;
        for (std::size_t i = 0; i <= degree; ++i)
            span.controls[i] = cache.controlPoints[controlOffset + i];
        span.parameter = LC_Interval::hull(groups[group].value, groups[group + 1].value);
        result.spans.push_back(std::move(span));
        if (group + 1 < groups.size() - 1)
            controlOffset += groups[group + 1].end - groups[group + 1].begin;
    }
    result.status = CacheLayoutStatus::Ok;
    return finish();
}

bool isFinite2D(const RS_Vector& point) {
    return point.valid && std::isfinite(point.x) && std::isfinite(point.y) && point.z == 0.0;
}

namespace {
bool cacheControlsInFrame(const CacheSpan& span, const ReferenceFrame& frame, const double a, const double b,
                          std::array<CacheBezierPoint, 4>& net) {
    net = {};
    if ((span.degree != 1 && span.degree != 3) || !std::isfinite(a) || !std::isfinite(b) ||
        !(0.0 <= a && a <= b && b <= 1.0)) { return false; }
    for (std::size_t i = 0; i <= span.degree; ++i) {
        if (!frame.pointToFrame(span.controls[i], net[i].x, net[i].y)) { return false; }
    }
    if (a == b) {
        auto work = net;
        const auto t = LC_Interval::point(a), oneMinus = LC_Interval::point(1) - t;
        for (std::size_t level = span.degree; level > 0; --level) {
            for (std::size_t i = 0; i < level; ++i) {
                work[i] = {oneMinus * work[i].x + t * work[i + 1].x,
                           oneMinus * work[i].y + t * work[i + 1].y};
            }
        }
        net.fill(work[0]);
        return finiteInterval(work[0].x) && finiteInterval(work[0].y);
    }
    const auto split = [&](const std::array<CacheBezierPoint, 4>& input, const LC_Interval& t,
                           std::array<CacheBezierPoint, 4>& left, std::array<CacheBezierPoint, 4>& right) {
        auto work = input;
        const auto oneMinus = LC_Interval::point(1) - t;
        left[0] = work[0]; right[span.degree] = work[span.degree];
        for (std::size_t level = 1; level <= span.degree; ++level) {
            for (std::size_t i = 0; i <= span.degree - level; ++i) {
                work[i] = {oneMinus * work[i].x + t * work[i + 1].x,
                           oneMinus * work[i].y + t * work[i + 1].y};
            }
            left[level] = work[0]; right[span.degree - level] = work[span.degree - level];
        }
    };
    if (b < 1.0) {
        std::array<CacheBezierPoint, 4> left, right;
        split(net, LC_Interval::point(b), left, right); net = std::move(left);
    }
    if (a == b) {
        const auto point = net[span.degree];
        net.fill(point);
    } else if (a > 0.0) {
        const auto ratio = LC_Interval::point(a) / LC_Interval::point(b);
        if (!finiteInterval(ratio)) { return false; }
        const double low = std::max(0.0, ratio.lo()), high = std::min(1.0, ratio.hi());
        if (low > high) { return false; }
        std::array<CacheBezierPoint, 4> left, right;
        split(net, LC_Interval::hull(low, high), left, right); net = std::move(right);
    }
    for (std::size_t i = 0; i <= span.degree; ++i) {
        if (!finiteInterval(net[i].x) || !finiteInterval(net[i].y)) { return false; }
    }
    return true;
}

} // namespace

bool boundCacheDerivativeControls(const CacheSpan& span, const ReferenceFrame& frame, const double a, const double b,
                                 std::array<CacheBezierPoint, 4>& net, std::size_t& degree) {
    return cacheDerivativeControlsInFrame(span, frame, a, b, net, degree);
}

bool boundCacheChord(const CacheSpan& span, const ReferenceFrame& frame, const double a, const double b,
                     CurveChordBounds& out) {
    out = {};
    std::array<CacheBezierPoint, 4> net;
    if (!cacheControlsInFrame(span, frame, a, b, net)) { return false; }
    CurveChordBounds result;
    result.startX = result.x = net[0].x; result.startY = result.y = net[0].y;
    result.endX = net[span.degree].x; result.endY = net[span.degree].y;
    for (std::size_t i = 0; i <= span.degree; ++i) {
        result.x = LC_Interval::hull(result.x, net[i].x);
        result.y = LC_Interval::hull(result.y, net[i].y);
    }
    // Exact equality of the original ordinates proves a constant Bezier coordinate.
    const auto constantCoordinate = [&](const bool x, LC_Interval& value) {
        const double first = x ? span.controls[0].x : span.controls[0].y;
        for (std::size_t i = 1; i <= span.degree; ++i) {
            if ((x ? span.controls[i].x : span.controls[i].y) != first) { return false; }
        }
        LC_Interval ignored;
        return frame.pointToFrame(span.controls[0], x ? value : ignored, x ? ignored : value);
    };
    LC_Interval constant;
    if (constantCoordinate(true, constant)) { result.startX = result.endX = result.x = constant; }
    if (constantCoordinate(false, constant)) { result.startY = result.endY = result.y = constant; }
    double error = 0.0;
    if (span.degree == 3 && a != b) {
        const auto two = LC_Interval::point(2), three = LC_Interval::point(3);
        for (std::size_t i = 1; i <= 2; ++i) {
            const auto x = net[i].x - (i == 1 ? two * net[0].x + net[3].x : net[0].x + two * net[3].x) / three;
            const auto y = net[i].y - (i == 1 ? two * net[0].y + net[3].y : net[0].y + two * net[3].y) / three;
            const auto norm = sqrt(sqr(x) + sqr(y));
            if (!finiteInterval(norm)) { return false; }
            error = std::max(error, norm.hi());
        }
    }
    result.deviation = LC_Interval::hull(0.0, error);
    out = std::move(result);
    return true;
}

bool boundReferenceChord(const ReferenceFrame& frame, const double a, const double b, CurveChordBounds& out) {
    out = {};
    LC_CurveJetBounds whole, first, last;
    if (!frame.boundOffsetJet(a, b, whole) || !frame.boundOffsetJet(a, a, first) ||
        !frame.boundOffsetJet(b, b, last)) { return false; }
    const auto width = LC_Interval::point(b) - LC_Interval::point(a);
    const auto second = sqrt(sqr(whole.ddx) + sqr(whole.ddy));
    const auto error = second * sqr(width) / LC_Interval::point(8);
    if (!finiteInterval(error) || !finiteInterval(whole.x) || !finiteInterval(whole.y) ||
        !finiteInterval(first.x) || !finiteInterval(first.y) ||
        !finiteInterval(last.x) || !finiteInterval(last.y)) { return false; }
    out = {first.x, first.y, last.x, last.y, whole.x, whole.y,
           LC_Interval::hull(0.0, std::max(0.0, error.hi()))};
    return true;
}

std::optional<Sweep> sweep(const RS_EllipseData& basis) {
    if (!std::isfinite(basis.angle1) || !std::isfinite(basis.angle2)) {
        return std::nullopt;
    }
    const double delta = basis.angle2 - basis.angle1;
    if (!std::isfinite(delta) || std::abs(delta) > turn + fullTurnAllowance) {
        return std::nullopt;
    }
    const bool whole = (basis.angle1 == 0.0 && basis.angle2 == 0.0) ||
                       std::abs(std::abs(delta) - turn) <= fullTurnAllowance;
    if (whole) {
        return Sweep{M_PI_4, basis.reversed ? -turn : turn, true};
    }
    if (delta == 0.0) {
        return std::nullopt;
    }
    double directed = delta;
    if (basis.reversed && directed > 0.0) {
        directed -= turn;
    } else if (!basis.reversed && directed < 0.0) {
        directed += turn;
    }
    if (!(std::abs(directed) > RS_TOLERANCE_ANGLE)) {
        return std::nullopt;
    }
    return Sweep{wrapped(basis.angle1), directed, false};
}

bool Sweep::contains(const double parameter, const double angularAllowance) const {
    if (!std::isfinite(parameter) || !std::isfinite(start) || !std::isfinite(signedSweep) ||
        !std::isfinite(angularAllowance) || angularAllowance < 0.0 || signedSweep == 0.0) {
        return false;
    }
    if (whole) {
        return true;
    }
    const double delta = (wrapped(parameter) - wrapped(start)) * (signedSweep < 0.0 ? -1.0 : 1.0);
    if (!std::isfinite(delta)) {
        return false;
    }
    const double along = wrapped(delta);
    return along <= std::abs(signedSweep) + angularAllowance || turn - along <= angularAllowance;
}

bool normaliseBasis(RS_EllipseData& basis) {
    if (!frame(basis, false)) {
        return false;
    }
    const auto interval = sweep(basis);
    if (!interval) {
        return false;
    }
    RS_EllipseData candidate = basis;
    candidate.center = RS_Vector{0.0, 0.0};
    candidate.setAngle1(interval->whole ? 0.0 : wrapped(basis.angle1));
    candidate.setAngle2(interval->whole ? 0.0 : wrapped(basis.angle2));
    if (!interval->whole && std::abs(candidate.angle1) < RS_TOLERANCE_ANGLE &&
        std::abs(candidate.angle2) < RS_TOLERANCE_ANGLE) {
        return false; // the native ellipse API cannot keep this near-full arc distinct from whole
    }
    // Axis switching re-derives arc angles from endpoints. Do that about zero, not a large world centre.
    RS_Ellipse ellipse{nullptr, candidate};
    if (ellipse.getRatio() > 1.0 && !ellipse.switchMajorMinor()) {
        return false;
    }
    ellipse.setAngle1(interval->whole ? 0.0 : wrapped(ellipse.getAngle1()));
    ellipse.setAngle2(interval->whole ? 0.0 : wrapped(ellipse.getAngle2()));
    ellipse.setCenter(basis.center);
    candidate = ellipse.getData();
    const auto normalizedFrame = frame(candidate);
    const auto normalizedSweep = sweep(candidate);
    if (!normalizedFrame || !normalizedSweep || normalizedSweep->whole != interval->whole ||
        !isFinite2D(ellipse.getMin()) || !isFinite2D(ellipse.getMax())) {
        return false;
    }
    const double diagonal = std::hypot(ellipse.getMax().x - ellipse.getMin().x,
                                       ellipse.getMax().y - ellipse.getMin().y);
    if (!std::isfinite(diagonal) || !(diagonal > 0.0)) {
        return false;
    }
    for (const RS_Vector& axis : {normalizedFrame->major, normalizedFrame->minor}) {
        const RS_Vector positive = candidate.center + axis;
        const RS_Vector negative = candidate.center - axis;
        if (!isFinite2D(positive) || !isFinite2D(negative) ||
            (positive.x == negative.x && positive.y == negative.y)) {
            return false;
        }
    }
    basis = candidate;
    return true;
}

std::optional<ReferenceFrame> ReferenceFrame::create(const RS_EllipseData& basis, const double signedDistance) {
    const auto axes = frame(basis);
    const auto domain = sweep(basis);
    if (!axes || !domain || !std::isfinite(signedDistance) ||
        (!domain->whole && (!(basis.angle1 >= 0.0 && basis.angle1 < turn) ||
                            !(basis.angle2 >= 0.0 && basis.angle2 < turn)))) {
        return std::nullopt;
    }
    ReferenceFrame candidate;
    candidate.m_centre = basis.center;
    candidate.m_sweep = *domain;
    candidate.m_endAngle = domain->whole ? domain->start : basis.angle2;
    candidate.m_signedDistance = signedDistance;
    const LC_Interval realTurn = scaled(realPi(), 1);
    LC_Interval extent = realTurn;
    if (!domain->whole) {
        // Subtract exact endpoint doubles before adding a REAL-period winding.
        LC_Interval directed = LC_Interval::point(basis.angle2) - LC_Interval::point(basis.angle1);
        if (!basis.reversed && basis.angle2 < basis.angle1) {
            directed = directed + realTurn;
        } else if (basis.reversed && basis.angle2 > basis.angle1) {
            directed = directed - realTurn;
        }
        extent = basis.reversed ? -directed : directed;
    }
    candidate.m_rate = extent / LC_Interval::point(candidate.parameterEnd());
    candidate.m_rateSquared = sqr(candidate.m_rate);
    candidate.m_rateCubed = candidate.m_rateSquared * candidate.m_rate;
    if (!finiteInterval(candidate.m_rate) || !candidate.m_rate.isPositive() ||
        !finiteInterval(candidate.m_rateSquared) || !candidate.m_rateSquared.isPositive() ||
        !finiteInterval(candidate.m_rateCubed) || !candidate.m_rateCubed.isPositive()) {
        return std::nullopt;
    }
    int exponent = 0;
    std::frexp(std::max(axes->a, std::abs(signedDistance)), &exponent);
    candidate.m_scaleExponent = exponent - 1;
    candidate.m_scale = std::scalbn(1.0, candidate.m_scaleExponent);
    candidate.m_majorX = scaled(LC_Interval::point(basis.majorP.x), -candidate.m_scaleExponent);
    candidate.m_majorY = scaled(LC_Interval::point(basis.majorP.y), -candidate.m_scaleExponent);
    candidate.m_distance = scaled(LC_Interval::point(signedDistance), -candidate.m_scaleExponent);
    candidate.m_ratio = LC_Interval::point(basis.ratio);
    candidate.m_axisSquared = sqr(candidate.m_majorX) + sqr(candidate.m_majorY);
    candidate.m_axis = sqrt(candidate.m_axisSquared);
    if (!(candidate.m_scale > 0.0) || !std::isfinite(candidate.m_scale) ||
        !finiteInterval(candidate.m_majorX) || !finiteInterval(candidate.m_majorY) ||
        !finiteInterval(candidate.m_distance) || !finiteInterval(candidate.m_axisSquared) ||
        !candidate.m_axisSquared.isPositive() || !finiteInterval(candidate.m_axis) || !candidate.m_axis.isPositive()) {
        return std::nullopt;
    }
    return candidate;
}

std::optional<ReferenceFrame> ReferenceFrame::withWholeStart(const double canonicalAngle) const {
    if (!m_sweep.whole || !std::isfinite(canonicalAngle) ||
        !(canonicalAngle >= 0.0 && canonicalAngle < turn)) {
        return std::nullopt;
    }
    ReferenceFrame candidate = *this;
    candidate.m_sweep.start = canonicalAngle;
    candidate.m_endAngle = canonicalAngle;
    return candidate;
}

double ReferenceFrame::scale() const {
    return m_scale;
}

double ReferenceFrame::parameterEnd() const {
    return std::abs(m_sweep.signedSweep);
}

const Sweep& ReferenceFrame::sourceSweep() const {
    return m_sweep;
}

const LC_Interval& ReferenceFrame::traversalRate() const {
    return m_rate;
}

bool ReferenceFrame::boundUnwrappedAngle(const double t0, const double t1, LC_Interval& out) const {
    out = {};
    if (!std::isfinite(t0) || !std::isfinite(t1) || !(0.0 <= t0 && t0 <= t1 && t1 <= parameterEnd())) {
        return false;
    }
    const LC_Interval start = LC_Interval::point(m_sweep.start);
    const LC_Interval direction = LC_Interval::point(m_sweep.signedSweep < 0.0 ? -1.0 : 1.0);
    const LC_Interval angle = t1 == 0.0 ? start :
        start + direction * m_rate * LC_Interval::hull(t0, t1);
    if (!finiteInterval(angle)) {
        return false;
    }
    out = angle;
    return true;
}

double ReferenceFrame::engineSignedDistance() const {
    return m_sweep.signedSweep < 0.0 ? m_signedDistance : -m_signedDistance;
}

bool ReferenceFrame::trig(const double t0, const double t1, LC_Interval& cosine, LC_Interval& sine) const {
    cosine = {};
    sine = {};
    LC_Interval angle;
    if (!boundUnwrappedAngle(t0, t1, angle)) {
        return false;
    }
    if (t0 == t1 && t1 == parameterEnd()) {
        // gamma*T is the exact directed endpoint difference plus integer REAL turns.
        // This is periodic evaluation of the same continuous curve, not an endpoint patch.
        angle = LC_Interval::point(m_endAngle);
    }
    return referenceTrig(angle, cosine, sine);
}

bool ReferenceFrame::boundSourceJet(const double t0, const double t1, LC_CurveJetBounds& out) const {
    out = {};
    LC_Interval cosine;
    LC_Interval sine;
    if (!trig(t0, t1, cosine, sine)) {
        return false;
    }
    const LC_Interval direction = LC_Interval::point(m_sweep.signedSweep < 0.0 ? -1.0 : 1.0);
    const LC_Interval signedRate = direction * m_rate;
    const LC_Interval minorX = -m_majorY * m_ratio;
    const LC_Interval minorY = m_majorX * m_ratio;
    LC_CurveJetBounds candidate;
    candidate.x = m_majorX * cosine + minorX * sine;
    candidate.y = m_majorY * cosine + minorY * sine;
    candidate.dx = signedRate * (-m_majorX * sine + minorX * cosine);
    candidate.dy = signedRate * (-m_majorY * sine + minorY * cosine);
    candidate.ddx = -m_rateSquared * candidate.x;
    candidate.ddy = -m_rateSquared * candidate.y;
    const LC_Interval ratioSquared = sqr(m_ratio);
    const LC_Interval speedFactor = m_ratio.lo() == 1.0 ? LC_Interval::point(1.0) :
        ratioSquared + (LC_Interval::point(1.0) - ratioSquared) * sqr(sine);
    candidate.speedSquaredProduct = m_axisSquared * speedFactor * m_rateSquared;
    candidate.crossProduct = direction * m_axisSquared * m_ratio * m_rateCubed;
    if (!finiteBounds(candidate) || !finiteInterval(candidate.speedSquaredProduct) ||
        !finiteInterval(candidate.crossProduct)) {
        return false;
    }
    out = candidate;
    return true;
}

bool ReferenceFrame::boundSourceProjectedPosition(const double t0, const double t1,
    const LC_Interval& axisX, const LC_Interval& axisY, LC_Interval& out) const {
    out = {};
    if (!finiteInterval(axisX) || !finiteInterval(axisY)) { return false; }
    LC_Interval cosine, sine;
    if (!trig(t0, t1, cosine, sine)) { return false; }
    const auto c = m_majorX * axisX + m_majorY * axisY;
    const auto d = m_ratio * (-m_majorY * axisX + m_majorX * axisY);
    if (!finiteInterval(c) || !finiteInterval(d)) { return false; }
    auto value = c * cosine + d * sine;
    if (!finiteInterval(value)) { return false; }
    const auto derivative = -c * sine + d * cosine;
    if (t0 != t1 && finiteInterval(derivative) && derivative.excludesZero()) {
        LC_Interval firstCosine, firstSine, lastCosine, lastSine;
        if (!trig(t0, t0, firstCosine, firstSine) || !trig(t1, t1, lastCosine, lastSine)) { return false; }
        const auto first = c * firstCosine + d * firstSine;
        const auto last = c * lastCosine + d * lastSine;
        if (!finiteInterval(first) || !finiteInterval(last)) { return false; }
        const auto endpoints = LC_Interval::hull(std::min(first.lo(), last.lo()),
                                                 std::max(first.hi(), last.hi()));
        const double low = std::max(value.lo(), endpoints.lo());
        const double high = std::min(value.hi(), endpoints.hi());
        if (!(low <= high)) { return false; }
        value = LC_Interval::hull(low, high);
    }
    out = value;
    return true;
}

bool ReferenceFrame::boundSourceProjectedDerivative(const double t0, const double t1,
    const LC_Interval& axisX, const LC_Interval& axisY, LC_Interval& out) const {
    out = {};
    if (!finiteInterval(axisX) || !finiteInterval(axisY)) { return false; }
    LC_Interval cosine, sine;
    if (!trig(t0,t1,cosine,sine)) { return false; }
    // Major coordinates are RAW major / positive frame scale, not unit axes.
    // Combine the fixed projection coefficients BEFORE bounding trig terms.
    const auto c = m_majorX*axisX+m_majorY*axisY;
    const auto d = m_ratio*(-m_majorY*axisX+m_majorX*axisY);
    if (!finiteInterval(c) || !finiteInterval(d)) { return false; }
    auto value = -c*sine+d*cosine;
    if (!finiteInterval(value)) { return false; }
    const auto angularDerivative = -c*cosine-d*sine;
    if (t0 != t1 && finiteInterval(angularDerivative) &&
        (angularDerivative.lo() >= 0 || angularDerivative.hi() <= 0)) {
        // The sign holds for EVERY fixed coefficient choice enclosed by c,d.
        // Hence its continuous sinusoid has no interior extremum. Endpoint
        // ranges bound it even for reversed traversal or interval-valued axes.
        LC_Interval firstCosine, firstSine, lastCosine, lastSine;
        if (!trig(t0,t0,firstCosine,firstSine) || !trig(t1,t1,lastCosine,lastSine)) { return false; }
        const auto first = -c*firstSine+d*firstCosine;
        const auto last = -c*lastSine+d*lastCosine;
        if (!finiteInterval(first) || !finiteInterval(last)) { return false; }
        const auto endpoints = LC_Interval::hull(std::min(first.lo(),last.lo()),std::max(first.hi(),last.hi()));
        const double low = std::max(value.lo(),endpoints.lo());
        const double high = std::min(value.hi(),endpoints.hi());
        if (!(low <= high)) { return false; }
        value = LC_Interval::hull(low,high);
    }
    const auto direction = LC_Interval::point(m_sweep.signedSweep < 0 ? -1 : 1);
    const auto result = direction*m_rate*value;
    if (!finiteInterval(result)) { return false; }
    out = result;
    return true;
}

bool ReferenceFrame::boundOffsetJet(const double t0, const double t1, LC_CurveJetBounds& out) const {
    out = {};
    LC_CurveJetBounds source;
    LC_Interval cosine;
    LC_Interval sine;
    if (!boundSourceJet(t0, t1, source)) {
        return false;
    }
    if (m_signedDistance == 0.0) {
        out = source;
        return true;
    }
    if (!trig(t0, t1, cosine, sine)) {
        return false;
    }
    const LC_Interval direction = LC_Interval::point(m_sweep.signedSweep < 0.0 ? -1.0 : 1.0);
    const LC_Interval signedRate = direction * m_rate;
    LC_CurveJetBounds candidate;
    if (m_ratio.lo() == 1.0) {
        // Keep the shared circle radius, rather than independently bounding E + delta*N.
        const LC_Interval radius = m_axis + m_distance;
        LC_Interval factor;
        LC_Interval derivative;
        LC_Interval speed;
        if (!offsetFactor(cosine, sine, factor, derivative, speed)) {
            return false;
        }
        candidate.x = factor * source.x;
        candidate.y = factor * source.y;
        candidate.dx = -signedRate * candidate.y;
        candidate.dy = signedRate * candidate.x;
        candidate.ddx = -m_rateSquared * candidate.x;
        candidate.ddy = -m_rateSquared * candidate.y;
        candidate.speedSquaredProduct = sqr(radius) * m_rateSquared;
        candidate.crossProduct = direction * sqr(radius) * m_rateCubed;
    } else {
        LC_Interval factor;
        LC_Interval factorDerivative;
        LC_Interval speed;
        if (!offsetFactor(cosine, sine, factor, factorDerivative, speed)) {
            return false;
        }
        const LC_Interval normalX = (m_ratio * cosine * m_majorX - sine * m_majorY) / speed;
        const LC_Interval normalY = (m_ratio * cosine * m_majorY + sine * m_majorX) / speed;
        candidate.x = source.x + m_distance * normalX;
        candidate.y = source.y + m_distance * normalY;
        candidate.dx = factor * source.dx;
        candidate.dy = factor * source.dy;
        candidate.ddx = factor * source.ddx + factorDerivative * source.dx;
        candidate.ddy = factor * source.ddy + factorDerivative * source.dy;
        const LC_Interval speedSquared = sqr(factor) * source.speedSquaredProduct;
        const LC_Interval cross = sqr(factor) * source.crossProduct;
        if (finiteInterval(speedSquared)) {
            candidate.speedSquaredProduct = speedSquared;
        }
        if (finiteInterval(cross)) {
            candidate.crossProduct = cross;
        }
    }
    if (!finiteBounds(candidate)) {
        return false;
    }
    out = candidate;
    return true;
}

bool ReferenceFrame::offsetFactor(const LC_Interval& cosine, const LC_Interval& sine,
                                  LC_Interval& factor, LC_Interval& derivative, LC_Interval& speed) const {
    factor = derivative = speed = {};
    if (m_signedDistance == 0.0) {
        factor = LC_Interval::point(1.0);
        derivative = LC_Interval::point(0.0);
        return true;
    }
    if (m_ratio.lo() == 1.0) {
        const LC_Interval value = (m_axis + m_distance) / m_axis;
        if (!finiteInterval(value)) {
            return false;
        }
        factor = value;
        derivative = LC_Interval::point(0.0);
        speed = m_axis;
        return true;
    }
    const LC_Interval ratioSquared = sqr(m_ratio);
    const LC_Interval difference = LC_Interval::point(1.0) - ratioSquared;
    const LC_Interval h2 = ratioSquared + difference * sqr(sine);
    if (!finiteInterval(h2) || !h2.isPositive()) {
        return false;
    }
    // Physical angular speed, not the rate-scaled adapter speed.
    const LC_Interval physicalSpeed = m_axis * sqrt(h2);
    const LC_Interval denominator = physicalSpeed * h2;
    const LC_Interval derivativeDenominator = denominator * h2;
    if (!finiteInterval(physicalSpeed) || !physicalSpeed.isPositive() || !finiteInterval(denominator) ||
        !denominator.isPositive() || !finiteInterval(derivativeDenominator) || !derivativeDenominator.isPositive()) {
        return false;
    }
    const LC_Interval direction = LC_Interval::point(m_sweep.signedSweep < 0.0 ? -1.0 : 1.0);
    const LC_Interval value = LC_Interval::point(1.0) + m_distance * m_ratio / denominator;
    const LC_Interval slope = LC_Interval::point(-3.0) * direction * m_rate * m_distance * m_ratio *
        difference * sine * cosine / derivativeDenominator;
    if (!finiteInterval(value) || !finiteInterval(slope)) {
        return false;
    }
    factor = value;
    derivative = slope;
    speed = physicalSpeed;
    return true;
}

bool ReferenceFrame::boundOffsetFactor(const double t0, const double t1,
                                      LC_Interval& factor, LC_Interval& derivative) const {
    factor = derivative = {};
    LC_Interval cosine;
    LC_Interval sine;
    LC_Interval speed;
    return trig(t0, t1, cosine, sine) && offsetFactor(cosine, sine, factor, derivative, speed);
}

bool ReferenceFrame::sourceJet(const double t, LC_CurveJet& out) const {
    out = {};
    LC_CurveJetBounds bounds;
    return boundSourceJet(t, t, bounds) && jetFromBounds(bounds, out);
}

bool ReferenceFrame::offsetJet(const double t, LC_CurveJet& out) const {
    out = {};
    LC_CurveJetBounds bounds;
    return boundOffsetJet(t, t, bounds) && jetFromBounds(bounds, out);
}

bool ReferenceFrame::pointToFrame(const RS_Vector& world, LC_Interval& x, LC_Interval& y) const {
    x = {};
    y = {};
    if (!isFinite2D(world)) {
        return false;
    }
    const auto coordinate = [this](const double value, const double centre) {
        const double difference = value - centre;
        if (std::isfinite(difference) && (difference != 0.0 || value == centre)) {
            // TwoDiff recovers the exact subtraction residual so exact local
            // coordinates do not acquire an unnecessary outward ulp.
            const double bVirtual = value - difference;
            const double aVirtual = difference + bVirtual;
            const double bRound = bVirtual - centre;
            const double aRound = value - aVirtual;
            const double error = aRound + bRound;
            const double local = std::scalbn(difference, -m_scaleExponent);
            if (std::isfinite(error) && std::isfinite(local) &&
                std::scalbn(local, m_scaleExponent) == difference) {
                if (error == 0.0) { return LC_Interval::point(local); }
                return error > 0.0
                    ? LC_Interval::hull(local, std::nextafter(local, std::numeric_limits<double>::infinity()))
                    : LC_Interval::hull(std::nextafter(local, -std::numeric_limits<double>::infinity()), local);
            }
        }
        const LC_Interval delta = LC_Interval::point(value) - LC_Interval::point(centre);
        return finiteInterval(delta) ? scaled(delta, -m_scaleExponent) :
            scaled(LC_Interval::point(value), -m_scaleExponent) -
            scaled(LC_Interval::point(centre), -m_scaleExponent);
    };
    const LC_Interval localX = coordinate(world.x, m_centre.x);
    const LC_Interval localY = coordinate(world.y, m_centre.y);
    if (!finiteInterval(localX) || !finiteInterval(localY)) {
        return false;
    }
    x = localX;
    y = localY;
    return true;
}

bool ReferenceFrame::pointToWorld(const RS_Vector& local, LC_Interval& x, LC_Interval& y) const {
    x = {};
    y = {};
    if (!isFinite2D(local)) {
        return false;
    }
    const LC_Interval worldX = LC_Interval::point(m_centre.x) + scaled(LC_Interval::point(local.x), m_scaleExponent);
    const LC_Interval worldY = LC_Interval::point(m_centre.y) + scaled(LC_Interval::point(local.y), m_scaleExponent);
    if (!finiteInterval(worldX) || !finiteInterval(worldY)) {
        return false;
    }
    x = worldX;
    y = worldY;
    return true;
}

CriticalAdapter::CriticalAdapter(const ReferenceFrame& frame, const CriticalRegime regime)
    : m_frame{frame}, m_regime{regime} {}

const ReferenceFrame& CriticalAdapter::frame() const { return m_frame; }
CriticalRegime CriticalAdapter::regime() const { return m_regime; }
const std::vector<CriticalOccurrence>& CriticalAdapter::criticalOccurrences() const { return m_occurrences; }
const std::vector<CriticalRegion>& CriticalAdapter::regions() const { return m_regions; }
const std::vector<LC_ParametricSegment>& CriticalAdapter::segments() const { return m_segments; }
std::size_t CriticalAdapter::branchCount() const { return 1; }
std::ptrdiff_t CriticalAdapter::next(const std::size_t branch) const {
    return branch == 0 && m_frame.sourceSweep().whole ? 0 : -1;
}

bool CriticalAdapter::contains(const std::size_t segment, const LC_Interval& parameter) const {
    return segment < m_segments.size() && finiteInterval(parameter) &&
        m_segments[segment].t0 <= parameter.lo() && parameter.hi() <= m_segments[segment].t1;
}

bool CriticalAdapter::evaluate(const std::size_t segment, const double t,
                               RS_Vector& point, RS_Vector& derivative) const {
    point = derivative = RS_Vector{false};
    LC_CurveJet jet;
    if (!contains(segment, LC_Interval::point(t)) || !m_frame.offsetJet(t, jet)) {
        return false;
    }
    point = jet.point;
    derivative = jet.first;
    return true;
}

bool CriticalAdapter::bound(const std::size_t segment, const double a, const double b,
                            LC_Interval& x, LC_Interval& y, LC_Interval& dx, LC_Interval& dy) const {
    x = y = dx = dy = {};
    LC_CurveJetBounds bounds;
    if (!(a <= b) || !contains(segment, LC_Interval::hull(a, b)) || !m_frame.boundOffsetJet(a, b, bounds)) {
        return false;
    }
    x = bounds.x;
    y = bounds.y;
    dx = bounds.dx;
    dy = bounds.dy;
    return true;
}

LC_AnalyticLeafCertificate CriticalAdapter::certifyInjective(
    const std::size_t segment, const LC_Interval& parameter) const {
    return contains(segment, parameter) ? LC_AnalyticLeafCertificate{true, segment, parameter} :
        LC_AnalyticLeafCertificate{};
}

LC_AnalyticIntersectionCertificate CriticalAdapter::certifyIntersection(const LC_IntersectionDomain& box) const {
    if (!contains(box.segmentA, box.parameterA) || !contains(box.segmentB, box.parameterB)) {
        return {};
    }
    std::size_t first = box.segmentA;
    std::size_t last = box.segmentB;
    LC_Interval a = box.parameterA;
    LC_Interval b = box.parameterB;
    if (first > last || (first == last && a.lo() > b.lo())) {
        std::swap(first, last);
        std::swap(a, b);
    }
    bool excluded = false;
    if (first == last) {
        // A positive-width overlap is a diagonal continuum, not an isolated construction join.
        excluded = a.hi() <= b.lo();
    } else if (last - first == 1) {
        const auto& proof = m_joins[first];
        excluded = proof.from <= a.lo() && b.hi() <= proof.to;
    }
    if (!excluded && a.hi() <= b.lo() && m_regime != CriticalRegime::IntermediateThresholds) {
        // Constant-sign offset factor (isolated stationary zeros allowed): over less
        // than half a turn a fixed tangent projection is strictly monotone. This
        // also covers nonadjacent pieces separated only by a stationary root band.
        LC_Interval angle;
        if (m_frame.boundUnwrappedAngle(a.lo(), b.hi(), angle)) {
            const auto width = LC_Interval::point(angle.hi()) - LC_Interval::point(angle.lo());
            excluded = finiteInterval(width) && width.hi() < realPi().lo();
        }
    }
    if (!excluded && m_seam && first == 0 && last == m_segments.size() - 1) {
        excluded = a.hi() <= m_seam->to && m_seam->from <= b.lo();
    }
    if (!excluded) {
        return {};
    }
    LC_AnalyticIntersectionCertificate certificate;
    certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
    certificate.proof = LC_IntersectionProof::AnalyticExclusion;
    certificate.proofDomain = box; // Never publish the lifted or cross-segment proof interval as a solver domain.
    return certificate;
}

RS_Vector ellipsePoint(const RS_EllipseData& basis, const double parameter) {
    const auto f = frame(basis);
    if (!f || !std::isfinite(parameter)) {
        return RS_Vector{false};
    }
    return checked(basis.center + f->major * std::cos(parameter) + f->minor * std::sin(parameter));
}

RS_Vector ellipseDerivative(const RS_EllipseData& basis, const double parameter) {
    const auto f = frame(basis);
    if (!f || !std::isfinite(parameter)) {
        return RS_Vector{false};
    }
    return checked(f->minor * std::cos(parameter) - f->major * std::sin(parameter));
}

RS_Vector outwardNormal(const RS_EllipseData& basis, const double parameter) {
    const auto f = frame(basis);
    if (!f || !std::isfinite(parameter)) {
        return RS_Vector{false};
    }
    const double x = basis.ratio * std::cos(parameter);
    const double y = std::sin(parameter);
    const double length = std::hypot(x, y);
    if (!(length > 0.0) || !std::isfinite(length)) {
        return RS_Vector{false};
    }
    return checked(f->unitMajor * (x / length) + f->unitMinor * (y / length));
}

RS_Vector exactOffsetPoint(const RS_EllipseData& basis, const double parameter, const double signedDistance) {
    const RS_Vector point = ellipsePoint(basis, parameter);
    const RS_Vector normal = outwardNormal(basis, parameter);
    if (!point.valid || !normal.valid || !std::isfinite(signedDistance)) {
        return RS_Vector{false};
    }
    return checked(point + normal * signedDistance);
}

double radiusOfCurvature(const RS_EllipseData& basis, const double parameter) {
    const auto f = frame(basis);
    if (!f || !std::isfinite(parameter)) {
        return invalidNumber();
    }
    const double q = std::hypot(std::sin(parameter), basis.ratio * std::cos(parameter));
    int axisExponent = 0;
    int speedExponent = 0;
    int ratioExponent = 0;
    const double axisMantissa = std::frexp(f->a, &axisExponent);
    const double speedMantissa = std::frexp(q, &speedExponent);
    const double ratioMantissa = std::frexp(basis.ratio, &ratioExponent);
    const double radius = std::scalbn(axisMantissa * speedMantissa * speedMantissa * speedMantissa / ratioMantissa,
                                      axisExponent + 3 * speedExponent - ratioExponent);
    return std::isfinite(radius) && radius > 0.0 ? radius : invalidNumber();
}

double minRadiusOfCurvature(const RS_EllipseData& basis) {
    const auto f = frame(basis);
    const auto interval = sweep(basis);
    if (!f || !interval) {
        return invalidNumber();
    }
    if (interval->whole || interval->contains(0.0) || interval->contains(M_PI)) {
        const double radius = f->b * basis.ratio;
        return radius > 0.0 && std::isfinite(radius) ? radius : invalidNumber();
    }
    return std::min(radiusOfCurvature(basis, interval->start),
                    radiusOfCurvature(basis, interval->start + interval->signedSweep));
}

bool isInside(const RS_EllipseData& basis, const RS_Vector& point) {
    const auto f = frame(basis);
    if (!f || !isFinite2D(point)) {
        return false;
    }
    const RS_Vector delta = point - basis.center;
    const double x = std::fma(delta.x, f->unitMajor.x, delta.y * f->unitMajor.y) / f->a;
    const double y = std::fma(delta.x, f->unitMinor.x, delta.y * f->unitMinor.y) / f->b;
    return std::isfinite(x) && std::isfinite(y) && std::hypot(x, y) <= 1.0;
}

std::optional<double> lensTrimAngle(const RS_EllipseData& basis, const double distance) {
    const auto f = frame(basis);
    if (!f || basis.ratio == 1.0 || !std::isfinite(distance) || !(distance > 0.0) ||
        distance < f->b * basis.ratio || !(distance < f->b)) {
        return std::nullopt;
    }
    const double ratio = basis.ratio;
    const double scaledDistance = distance / f->b;
    const double sineSquared = ((scaledDistance - ratio) * (scaledDistance + ratio)) /
                               ((1.0 - ratio) * (1.0 + ratio));
    return std::asin(std::sqrt(std::clamp(sineSquared, 0.0, 1.0)));
}

std::vector<RS_Vector> lensCorners(const RS_EllipseData& basis, const double distance) {
    const auto angle = lensTrimAngle(basis, distance);
    const auto f = frame(basis);
    if (!angle || !f) {
        return {};
    }
    const double extent = f->a * ((1.0 - basis.ratio) * (1.0 + basis.ratio)) * std::cos(*angle);
    const RS_Vector first = checked(basis.center + f->unitMajor * extent);
    const RS_Vector second = checked(basis.center - f->unitMajor * extent);
    return first.valid && second.valid ? std::vector<RS_Vector>{first, second} : std::vector<RS_Vector>{};
}

double distanceToOriginal(const RS_EllipseData& basis, const RS_Vector& point, double* parameter) {
    if (parameter != nullptr) {
        *parameter = invalidNumber();
    }
    const auto f = frame(basis);
    if (!f || !isFinite2D(point)) {
        return std::numeric_limits<double>::infinity();
    }
    const double dx = point.x - basis.center.x;
    const double dy = point.y - basis.center.y;
    const bool finiteDelta = std::isfinite(dx) && std::isfinite(dy);
    const double scale = finiteDelta ? std::max({f->a, std::abs(dx), std::abs(dy)})
        : std::max({f->a, std::abs(point.x), std::abs(point.y), std::abs(basis.center.x), std::abs(basis.center.y)});
    const double scaledX = std::isfinite(dx) ? dx / scale : point.x / scale - basis.center.x / scale;
    const double scaledY = std::isfinite(dy) ? dy / scale : point.y / scale - basis.center.y / scale;
    const RS_Vector local{std::fma(scaledX, f->unitMajor.x, scaledY * f->unitMajor.y),
                          std::fma(scaledX, f->unitMinor.x, scaledY * f->unitMinor.y)};
    if (!isFinite2D(local)) {
        return std::numeric_limits<double>::infinity();
    }
    const double axisScale = f->a / scale;
    RS_Vector nearest{false};
    bool thinProjection = false;
    if (std::hypot(local.x, local.y) > axisScale * 1e8) {
        nearest = farEllipseFoot(local, basis.ratio, axisScale);
    } else {
        const RS_Vector unitQuery{local.x / axisScale, local.y / axisScale};
        const bool thin = basis.ratio <= std::numeric_limits<double>::epsilon();
        if (thin && std::abs(unitQuery.x) < 1.0) {
            const double sine = std::sqrt((1.0 - std::abs(unitQuery.x)) * (1.0 + std::abs(unitQuery.x)));
            if (basis.ratio * std::abs(unitQuery.y) <= std::numeric_limits<double>::epsilon() * sine) {
                // Here the x correction is below an ulp; preserve tiny vertical distances without squaring.
                nearest = RS_Vector{unitQuery.x, std::copysign(basis.ratio * sine, unitQuery.y)};
                thinProjection = true;
            } else {
                nearest = farEllipseFoot(local, basis.ratio, axisScale);
            }
        } else if (thin && unitQuery.y != 0.0) {
            nearest = farEllipseFoot(local, basis.ratio, axisScale);
        } else {
            const RS_Ellipse unit{nullptr, RS_EllipseData{RS_Vector{0.0, 0.0}, RS_Vector{1.0, 0.0}, basis.ratio}};
            // Squared distances can tie by underflow; symmetry fixes the correct quadrant before comparison.
            nearest = unit.getNearestPointOnEntity(RS_Vector{std::abs(unitQuery.x), std::abs(unitQuery.y)}, true);
            if (nearest.valid) {
                nearest.x = std::copysign(nearest.x, unitQuery.x);
                nearest.y = std::copysign(nearest.y, unitQuery.y);
            }
        }
    }
    if (!isFinite2D(nearest) ||
        std::abs(std::hypot(nearest.x, nearest.y / basis.ratio) - 1.0) >
            256.0 * std::numeric_limits<double>::epsilon()) {
        return std::numeric_limits<double>::infinity();
    }
    double distance = std::hypot(local.x - axisScale * nearest.x, local.y - axisScale * nearest.y) * scale;
    if (thinProjection && finiteDelta) {
        const double physicalY = std::fma(dx, f->unitMinor.x, dy * f->unitMinor.y);
        if (std::isfinite(physicalY)) {
            distance = std::abs(physicalY - f->a * nearest.y);
        }
    }
    if (std::isfinite(distance) && parameter != nullptr) {
        *parameter = wrapped(std::atan2(nearest.y / basis.ratio, nearest.x));
    }
    return distance;
}

} // namespace LC_EllipseOffsetGeometry
