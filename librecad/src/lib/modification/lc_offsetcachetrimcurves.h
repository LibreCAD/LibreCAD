/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCACHETRIMCURVES_H
#define LC_OFFSETCACHETRIMCURVES_H

// Private interval bounds and curve providers for the certified Trim queries.
#include "lc_offsetcachetrim.h"
#include "lc_ellipseoffsetgeometry.h"

#include <boost/multiprecision/cpp_int.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace LC_OffsetCacheTrim::detail {
namespace Geo = LC_EllipseOffsetGeometry;
using I = LC_Interval;
using Q = boost::multiprecision::cpp_rational;
using Net = std::array<Geo::CacheBezierPoint, 4>;
using Spans = std::vector<Geo::CacheSpan>;

struct Failure { Refusal reason; };
[[noreturn]] inline void fail(Refusal reason) { throw Failure{reason}; }
inline bool finite(const I& a) { return a.isValid() && std::isfinite(a.lo()) && std::isfinite(a.hi()); }
inline double mid(const I& a) {
    // Halving a positive subnormal singleton can round both terms to zero.
    return a.lo() == a.hi() ? a.lo() : a.lo() * .5 + a.hi() * .5;
}
inline bool same(const RS_Vector& a, const RS_Vector& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
inline bool singleton(const I& a) { return finite(a) && a.lo() == a.hi(); }
inline bool overlaps(const I& a, const I& b) {
    return finite(a) && finite(b) && std::max(a.lo(), b.lo()) <= std::min(a.hi(), b.hi());
}
inline I intersect(const I& a, const I& b) {
    return overlaps(a, b)
        ? I::hull(std::max(a.lo(), b.lo()), std::min(a.hi(), b.hi())) : I{};
}
inline I enclose(const Q& q) {
    const double v = q.convert_to<double>();
    if (!std::isfinite(v)) { return {}; }
    const Q rounded{v};
    return I::hull(rounded > q ? std::nextafter(v, -INFINITY) : v,
                   rounded < q ? std::nextafter(v, INFINITY) : v);
}

inline void cancelled(const Cancellation& c) {
    if (c.requested && c.requested->load(std::memory_order_relaxed)) { fail(Refusal::Cancelled); }
}

inline I hullNet(const Net& net, std::size_t degree, bool x) {
    I value = x ? net[0].x : net[0].y;
    for (std::size_t i = 1; i <= degree; ++i) { value = I::hull(value, x ? net[i].x : net[i].y); }
    return value;
}

inline bool rawBound(const Geo::CacheSpan& span, const Geo::ReferenceFrame& frame,
                     double a, double b, I& x, I& y, I& dx, I& dy) {
    Geo::CurveChordBounds chord;
    Net net; std::size_t degree = 0;
    if (!Geo::boundCacheChord(span, frame, a, b, chord) ||
        !Geo::boundCacheDerivativeControls(span, frame, a, b, net, degree)) { return false; }
    x = chord.x; y = chord.y; dx = hullNet(net, degree, true); dy = hullNet(net, degree, false);
    return finite(x) && finite(y) && finite(dx) && finite(dy);
}

using Axis = std::array<double, 2>;
inline I project(const Geo::CacheBezierPoint& p, const Axis& a) {
    if (singleton(p.x) && p.x.lo() == 0 && singleton(p.y) && p.y.lo() == 0) { return I::point(0); }
    if (a[0] == 0) { return I::point(a[1]) * p.y; }
    if (a[1] == 0) { return I::point(a[0]) * p.x; }
    return I::point(a[0]) * p.x + I::point(a[1]) * p.y;
}
inline bool forward(const Net& net, std::size_t degree, const Axis& a) {
    if (!std::isfinite(a[0]) || !std::isfinite(a[1]) || (a[0] == 0 && a[1] == 0)) { return false; }
    bool positive = false;
    for (std::size_t i = 0; i <= degree; ++i) {
        const auto v = project(net[i], a);
        if (!finite(v) || v.lo() < 0) { return false; }
        positive = positive || v.lo() > 0;
    }
    return positive;
}
inline Axis direction(const Geo::CacheBezierPoint& p) {
    const double x = mid(p.x), y = mid(p.y), d = std::hypot(x, y);
    return d > 0 && std::isfinite(d) ? Axis{x / d, y / d} : Axis{};
}
inline bool commonProjection(const Net& a, std::size_t da, const Net& b, std::size_t db) {
    const auto end = direction(a[da]), start = direction(b[0]);
    const std::array<Axis, 11> axes{{{1, 0}, {-1, 0}, {0, 1}, {0, -1},
        {1, 1}, {-1, -1}, {1, -1}, {-1, 1}, end, start, {end[0] + start[0], end[1] + start[1]}}};
    for (const auto& axis : axes) {
        if (forward(a, da, axis) && forward(b, db, axis)) { return true; }
    }
    return false;
}

struct Conic {
    RS_EllipseData data;
    Geo::ReferenceFrame unit;
};

inline bool conicPositionBounds(const Conic& conic, const Geo::ReferenceFrame& frame,
                                double a, double b, I& x, I& y) {
    x = {};
    y = {};
    const I scale = I::point(frame.scale());
    const I ax = I::point(conic.data.majorP.x) / scale;
    const I ay = I::point(conic.data.majorP.y) / scale;
    const I bx = -ay * I::point(conic.data.ratio);
    const I by = ax * I::point(conic.data.ratio);
    return conic.unit.boundSourceProjectedPosition(a, b, ax, bx, x) &&
           conic.unit.boundSourceProjectedPosition(a, b, ay, by, y);
}

inline bool conicJet(const Conic& conic, const Geo::ReferenceFrame& frame,
                     double a, double b, LC_CurveJetBounds& out) {
    LC_CurveJetBounds unit;
    I cx, cy, projectedX, projectedY;
    if (!conic.unit.boundSourceJet(a, b, unit) ||
        !conicPositionBounds(conic, frame, a, b, projectedX, projectedY) ||
        !frame.pointToFrame(conic.data.center, cx, cy)) return false;
    const I scale = I::point(frame.scale());
    const I ax = I::point(conic.data.majorP.x) / scale;
    const I ay = I::point(conic.data.majorP.y) / scale;
    const I bx = -ay * I::point(conic.data.ratio);
    const I by = ax * I::point(conic.data.ratio);
    out.x = cx + projectedX;
    out.y = cy + projectedY;
    out.dx = ax * unit.dx + bx * unit.dy; out.dy = ay * unit.dx + by * unit.dy;
    out.ddx = ax * unit.ddx + bx * unit.ddy; out.ddy = ay * unit.ddx + by * unit.ddy;
    return finite(out.x) && finite(out.y) && finite(out.dx) && finite(out.dy) && finite(out.ddx) && finite(out.ddy);
}

// Project the pick P by intersecting the stationary equation (u,(B-P).B')
// with (u,0). The first coordinate proves injectivity on either branch.
// Cache spans and conics require distinct bounds and exact endpoint proofs.
template <typename Shape>
class Stationary final : public LC_ParametricCurves {
public:
    Stationary(Shape shape, Geo::ReferenceFrame frame, RS_Vector pick, Cancellation cancel)
        : m_shape(std::move(shape)), m_frame(std::move(frame)), m_pick(pick), m_cancel(std::move(cancel)),
          m_segments{{0, 0, parameterEnd(m_shape)}, {1, 0, parameterEnd(m_shape)}} {}
    const std::vector<LC_ParametricSegment>& segments() const override { return m_segments; }
    std::size_t branchCount() const override { return 2; }
    std::ptrdiff_t next(std::size_t) const override { return -1; }
    bool bound(std::size_t s, double a, double b, I& x, I& y, I& dx, I& dy) const override {
        cancelled(m_cancel);
        if (s > 1 || !(0 <= a && a <= b && b <= parameterEnd(m_shape))) return false;
        x = I::hull(a, b); dx = I::point(1);
        if (s == 1) { y = dy = I::point(0); return true; }
        return boundStationary(m_shape, a, b, y, dy);
    }
    bool evaluate(std::size_t s, double t, RS_Vector& p, RS_Vector& d) const override {
        I x, y, dx, dy;
        if (!bound(s, t, t, x, y, dx, dy)) return false;
        p = {mid(x), mid(y)}; d = {mid(dx), mid(dy)};
        return Geo::isFinite2D(p) && Geo::isFinite2D(d);
    }
    LC_AnalyticLeafCertificate certifyInjective(std::size_t s, const I& t) const override {
        cancelled(m_cancel);
        return s < 2 && finite(t) && 0 <= t.lo() && t.hi() <= parameterEnd(m_shape)
            ? LC_AnalyticLeafCertificate{true, s, t} : LC_AnalyticLeafCertificate{};
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        cancelled(m_cancel);
        if (box.segmentA == box.segmentB) {
            if (!certifyInjective(box.segmentA, I::hull(box.parameterA, box.parameterB)).available) return {};
            LC_AnalyticIntersectionCertificate result;
            result.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            result.proof = LC_IntersectionProof::AnalyticExclusion; result.proofDomain = box;
            return result;
        }
        if (box.segmentA != 0 || box.segmentB != 1) return {};
        I x, y, dx, dy;
        if (!bound(0, box.parameterA.lo(), box.parameterA.hi(), x, y, dx, dy) || !dy.excludesZero()) return {};
        for (const double t : {0., parameterEnd(m_shape)}) {
            if (!box.parameterA.contains(t) || !box.parameterB.contains(t)) continue;
            if (!stationaryEndpoint(m_shape, t)) continue;
            LC_AnalyticIntersectionCertificate result;
            result.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            result.proof = LC_IntersectionProof::AnalyticEndpoint; result.proofDomain = box;
            result.isolationA = result.isolationB = I::point(t);
            result.kind = LC_ParametricIntersection::Kind::Endpoint;
            return result;
        }
        return {};
    }
private:
    static double parameterEnd(const Conic& conic) { return conic.unit.parameterEnd(); }
    static double parameterEnd(const Geo::CacheSpan&) { return 1.; }

    bool boundStationary(const Conic& conic, double a, double b, I& y, I& dy) const {
        LC_CurveJetBounds jet; I px, py;
        if (!conicJet(conic, m_frame, a, b, jet) || !m_frame.pointToFrame(m_pick, px, py)) return false;
        y = (jet.x - px) * jet.dx + (jet.y - py) * jet.dy;
        dy = sqr(jet.dx) + sqr(jet.dy) + (jet.x - px) * jet.ddx + (jet.y - py) * jet.ddy;
        return finite(y) && finite(dy);
    }
    bool boundStationary(const Geo::CacheSpan& span, double a, double b, I& y, I& dy) const {
        I px, py, bx, by, vx, vy;
        if (!m_frame.pointToFrame(m_pick, px, py) || !rawBound(span, m_frame, a, b, bx, by, vx, vy)) { return false; }
        Net net; std::size_t degree = 0;
        if (!Geo::boundCacheDerivativeControls(span, m_frame, 0, 1, net, degree)) { return false; }
        Net second;
        if (degree == 0) { second[0] = {I::point(0), I::point(0)}; }
        else {
            for (std::size_t i = 0; i < degree; ++i) {
                second[i] = {I::point(double(degree)) * (net[i + 1].x - net[i].x),
                             I::point(double(degree)) * (net[i + 1].y - net[i].y)};
            }
            // Restrict the SECOND-derivative net with interval de Casteljau.
            const auto split = [](Net input, std::size_t d, I t, Net& left, Net& right) {
                left[0] = input[0]; right[d] = input[d];
                for (std::size_t level = 1; level <= d; ++level) {
                    for (std::size_t i = 0; i <= d - level; ++i) {
                        input[i] = {(I::point(1) - t) * input[i].x + t * input[i + 1].x,
                                    (I::point(1) - t) * input[i].y + t * input[i + 1].y};
                    }
                    left[level] = input[0]; right[d - level] = input[d - level];
                }
            };
            Net left, right;
            if (b < 1) { split(second, degree - 1, I::point(b), left, right); second = left; }
            if (a > 0) {
                split(second, degree - 1, I::point(a) / I::point(b), left, right); second = right;
            }
        }
        const auto dd = degree == 0 ? 0 : degree - 1;
        y = (bx - px) * vx + (by - py) * vy;
        dy = sqr(vx) + sqr(vy) + (bx - px) * hullNet(second, dd, true) + (by - py) * hullNet(second, dd, false);
        return finite(y) && finite(dy);
    }

    bool stationaryEndpoint(const Conic& conic, double t) const {
        // A whole reference chart starts at pi/4. The rational proof applies
        // only when the actual chart endpoint is at angle zero.
        const double theta = t == 0 || conic.unit.sourceSweep().whole
            ? conic.unit.sourceSweep().start : conic.data.angle2;
        if (theta != 0) return false;
        const auto& d = conic.data;
        const Q ex = Q(d.center.x) + Q(d.majorP.x) - Q(m_pick.x);
        const Q ey = Q(d.center.y) + Q(d.majorP.y) - Q(m_pick.y);
        return ex * -Q(d.majorP.y) + ey * Q(d.majorP.x) == 0;
    }
    bool stationaryEndpoint(const Geo::CacheSpan& span, double t) const {
        const auto end = t == 0 ? 0 : span.degree;
        const auto neighbor = t == 0 ? 1 : span.degree - 1;
        const Q vx = Q(span.controls[neighbor].x) - Q(span.controls[end].x);
        const Q vy = Q(span.controls[neighbor].y) - Q(span.controls[end].y);
        return (Q(span.controls[end].x) - Q(m_pick.x)) * vx +
               (Q(span.controls[end].y) - Q(m_pick.y)) * vy == 0;
    }

    Shape m_shape;
    Geo::ReferenceFrame m_frame;
    RS_Vector m_pick;
    Cancellation m_cancel;
    std::vector<LC_ParametricSegment> m_segments;
};

class Curves final : public LC_ParametricCurves {
public:
    Curves(Geo::ReferenceFrame frame, std::shared_ptr<const Spans> source,
           std::shared_ptr<const Spans> cutter, std::optional<Conic> conic,
           bool closed, bool cutterClosed, bool finiteLineCutter, Cancellation cancel)
        : m_frame(std::move(frame)), m_source(std::move(source)), m_cutter(std::move(cutter)),
          m_conic(std::move(conic)), m_closed(closed), m_cutterClosed(cutterClosed),
          m_finiteLineCutter(finiteLineCutter), m_cancel(std::move(cancel)) {
        m_segments.reserve(m_source->size() + (m_conic ? 8 : m_cutter->size()));
        for (std::size_t k = 0; k < m_source->size(); ++k) {
            m_segments.push_back({0, double(k), double(k + 1)});
        }
        if (m_conic) {
            const double end = m_conic->unit.parameterEnd();
            for (std::size_t k = 0; k < 8; ++k) {
                // Avoid octant-aligned internal cuts without changing the
                // eight-patch bound. Cuts themselves carry no root proof.
                m_segments.push_back({1, end * double(k * (24 + k)) / 256,
                    end * double((k + 1) * (25 + k)) / 256});
            }
        } else {
            for (std::size_t k = 0; k < m_cutter->size(); ++k) {
                m_segments.push_back({1, double(k), double(k + 1)});
            }
        }
    }
    const std::vector<LC_ParametricSegment>& segments() const override { return m_segments; }
    std::size_t branchCount() const override { return 2; }
    std::ptrdiff_t next(std::size_t branch) const override {
        return branch == 0 ? (m_closed ? 0 : -1) : (branch == 1 && m_cutterClosed ? 1 : -1);
    }
    bool contains(std::size_t s, const I& t) const {
        return s < m_segments.size() && finite(t) && m_segments[s].t0 <= t.lo() && t.hi() <= m_segments[s].t1;
    }
    const Geo::CacheSpan* raw(std::size_t s) const {
        if (s < m_source->size()) { return &(*m_source)[s]; }
        return !m_conic && s < m_segments.size() ? &(*m_cutter)[s - m_source->size()] : nullptr;
    }
    bool derivative(std::size_t s, double a, double b, Net& net, std::size_t& degree) const {
        const auto* span = raw(s);
        return span && contains(s, I::hull(a, b)) &&
            Geo::boundCacheDerivativeControls(*span, m_frame, a - m_segments[s].t0,
                b - m_segments[s].t0, net, degree);
    }
    bool bound(std::size_t s, double a, double b, I& x, I& y, I& dx, I& dy) const override {
        cancelled(m_cancel);
        if (a > b || !contains(s, I::hull(a, b))) { return false; }
        if (const auto* span = raw(s)) {
            return rawBound(*span, m_frame, a - m_segments[s].t0, b - m_segments[s].t0, x, y, dx, dy);
        }
        LC_CurveJetBounds j;
        if (!m_conic || !m_conic->unit.boundSourceJet(a, b, j)) { return false; }
        const auto& d = m_conic->data;
        I cx, cy;
        if (!m_frame.pointToFrame(d.center, cx, cy)) { return false; }
        const I scale = I::point(m_frame.scale());
        const I ax = I::point(d.majorP.x) / scale, ay = I::point(d.majorP.y) / scale;
        const I bx = -ay * I::point(d.ratio), by = ax * I::point(d.ratio);
        x = cx + ax * j.x + bx * j.y; y = cy + ay * j.x + by * j.y;
        dx = ax * j.dx + bx * j.dy; dy = ay * j.dx + by * j.dy;
        return finite(x) && finite(y) && finite(dx) && finite(dy);
    }
    bool evaluate(std::size_t s, double t, RS_Vector& p, RS_Vector& d) const override {
        I x, y, dx, dy;
        if (!bound(s, t, t, x, y, dx, dy)) { return false; }
        p = RS_Vector{mid(x), mid(y)}; d = RS_Vector{mid(dx), mid(dy)};
        return Geo::isFinite2D(p) && Geo::isFinite2D(d);
    }
    LC_AnalyticLeafCertificate certifyInjective(std::size_t s, const I& t) const override {
        cancelled(m_cancel);
        Net net; std::size_t degree = 0;
        if (!contains(s, t) || !derivative(s, t.lo(), t.hi(), net, degree) ||
            !commonProjection(net, degree, net, degree)) { return {}; }
        return {true, s, t};
    }
    bool join(std::size_t first, double from, std::size_t last, double to) const {
        const auto* a = raw(first); const auto* b = raw(last);
        Net left, right; std::size_t da = 0, db = 0;
        return a && b && same(a->controls[a->degree], b->controls[0]) &&
            derivative(first, from, m_segments[first].t1, left, da) &&
            derivative(last, m_segments[last].t0, to, right, db) && commonProjection(left, da, right, db);
    }
    bool freeEnd(std::size_t s, const I& t) const {
        if (!singleton(t)) { return false; }
        const bool source = s < m_source->size();
        if (source ? m_closed : m_cutterClosed) { return false; }
        const auto first = source ? 0 : m_source->size();
        const auto last = source ? m_source->size() - 1 : m_segments.size() - 1;
        return t.lo() == m_segments[first].t0 || t.lo() == m_segments[last].t1;
    }
    bool incidentDirections(std::size_t s, const I& t,
                            std::array<Geo::CacheBezierPoint, 2>& directions, std::size_t& count) const {
        count = 0;
        if (!contains(s, t)) { return false; }
        const auto add = [&](std::size_t segment, const I& parameter) {
            I x, y, dx, dy;
            if (!bound(segment, parameter.lo(), parameter.hi(), x, y, dx, dy)) { return false; }
            directions[count++] = {dx, dy}; return true;
        };
        if (!add(s, t) || !singleton(t)) { return count == 1; }
        const bool source = s < m_source->size(), closed = source ? m_closed : m_cutterClosed;
        const auto first = source ? 0 : m_source->size();
        const auto last = source ? m_source->size() - 1 : m_segments.size() - 1;
        if (t.lo() == m_segments[s].t0 && (s > first || closed)) {
            const auto previous = s > first ? s - 1 : last;
            return add(previous, I::point(m_segments[previous].t1));
        }
        if (t.lo() == m_segments[s].t1 && (s < last || closed)) {
            const auto next = s < last ? s + 1 : first;
            return add(next, I::point(m_segments[next].t0));
        }
        return true;
    }

    // Exact stored endpoint on an exact stored line, plus whole-box strict
    // monotonicity of its signed distance, proves ONE boundary contact.
    LC_AnalyticIntersectionCertificate endpoint(const LC_IntersectionDomain& box,
                                                std::array<Q, 2>* exactParameters = nullptr) const {
        if (!contains(box.segmentA, box.parameterA) || !contains(box.segmentB, box.parameterB)) { return {}; }
        for (bool swapped : {false, true}) {
            const auto s = swapped ? box.segmentB : box.segmentA, l = swapped ? box.segmentA : box.segmentB;
            const auto a = swapped ? box.parameterB : box.parameterA, b = swapped ? box.parameterA : box.parameterB;
            const auto* span = raw(s); const auto* line = raw(l);
            if (!span || !line || line->degree != 1) { continue; }
            const Q vx = Q(line->controls[1].x) - Q(line->controls[0].x);
            const Q vy = Q(line->controls[1].y) - Q(line->controls[0].y);
            if (vx == 0 && vy == 0) { continue; }
            for (std::size_t end : {std::size_t{0}, span->degree}) {
                const double t = end == 0 ? m_segments[s].t0 : m_segments[s].t1;
                if (!a.contains(t)) { continue; }
                const Q px = Q(span->controls[end].x) - Q(line->controls[0].x);
                const Q py = Q(span->controls[end].y) - Q(line->controls[0].y);
                if (px * vy - py * vx != 0) { continue; }
                const Q u = vx != 0 ? px / vx : py / vy;
                if (u < 0 || u > 1) { continue; }
                const Q lineParameter = u + Q(m_segments[l].t0);
                const auto lineT = enclose(lineParameter);
                if (!finite(lineT) || lineT.lo() < b.lo() || lineT.hi() > b.hi()) { continue; }
                I x, y, dx, dy, lx, ly, ldx, ldy;
                if (!bound(s, a.lo(), a.hi(), x, y, dx, dy) ||
                    !bound(l, b.lo(), b.hi(), lx, ly, ldx, ldy) || !(dx * ldy - dy * ldx).excludesZero()) { continue; }
                LC_AnalyticIntersectionCertificate out;
                out.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
                out.proof = LC_IntersectionProof::AnalyticEndpoint; out.proofDomain = box;
                out.isolationA = swapped ? lineT : I::point(t);
                out.isolationB = swapped ? I::point(t) : lineT;
                if (exactParameters) {
                    (*exactParameters)[swapped ? 1 : 0] = Q(t);
                    (*exactParameters)[swapped ? 0 : 1] = lineParameter;
                }
                out.kind = freeEnd(s, I::point(t)) || freeEnd(l, lineT)
                    ? LC_ParametricIntersection::Kind::Endpoint : LC_ParametricIntersection::Kind::Transverse;
                return out;
            }
        }
        return {};
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        cancelled(m_cancel);
        if (!contains(box.segmentA, box.parameterA) || !contains(box.segmentB, box.parameterB)) { return {}; }
        auto first = box.segmentA, last = box.segmentB;
        auto a = box.parameterA, b = box.parameterB;
        if (first > last || (first == last && a.lo() > b.lo())) { std::swap(first, last); std::swap(a, b); }
        bool excluded = false;
        if (m_segments[first].branch == m_segments[last].branch) {
            if (first == last && a.hi() <= b.lo()) {
                excluded = certifyInjective(first, I::hull(a.lo(), b.hi())).available;
            } else if (last == first + 1) { excluded = join(first, a.lo(), last, b.hi()); }
            if (!excluded && m_closed && first == 0 && last == m_source->size() - 1) {
                excluded = join(last, b.lo(), first, a.hi());
            }
        }
        if (!excluded) {
            const auto endpointProof = endpoint(box);
            if (endpointProof.outcome == LC_AnalyticIntersectionCertificate::Outcome::Unique) return endpointProof;
            const auto lineProof = monotoneLine(box);
            if (lineProof.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unavailable) return lineProof;
            return endpointProof;
        }
        LC_AnalyticIntersectionCertificate out;
        out.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
        out.proof = LC_IntersectionProof::AnalyticExclusion; out.proofDomain = box;
        return out;
    }
    LC_AnalyticOccurrenceIdentityCertificate certifyOccurrenceIdentity(
            const LC_ParametricIntersection& a, bool sideA,
            const LC_ParametricIntersection& b, bool sideB) const override {
        cancelled(m_cancel);
        std::array<Q, 2> exactA, exactB;
        const auto ca = endpoint(a.proofDomain, &exactA), cb = endpoint(b.proofDomain, &exactB);
        if (ca.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique ||
            cb.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique) { return {}; }
        // Exact stored endpoints can meet a finite line at a non-dyadic
        // parameter. Compare the proved rational occurrences, never equal or
        // overlapping floating enclosures (which can contain distinct roots).
        const Q& pa = exactA[sideA ? 0 : 1]; const Q& pb = exactB[sideB ? 0 : 1];
        if (pa != pb) { return {}; }
        const auto parameter = enclose(pa);
        if (!finite(parameter)) { return {}; }
        return {true, a.proofDomain, b.proofDomain, parameter};
    }

private:
    LC_AnalyticIntersectionCertificate monotoneLine(const LC_IntersectionDomain& box) const {
        using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
        if (!m_finiteLineCutter || box.segmentA >= m_source->size() ||
            box.segmentB < m_source->size() || m_conic) return {};
        const auto* curve = raw(box.segmentA);
        const auto* line = raw(box.segmentB);
        if (!curve || !line || line->degree != 1) return {};
        std::vector<RS_Vector> controls;
        controls.reserve(curve->degree + 1);
        for (std::size_t i = 0; i <= curve->degree; ++i) controls.emplace_back(curve->controls[i].x, curve->controls[i].y);
        const RS_Vector lineStart{line->controls[0].x, line->controls[0].y};
        const RS_Vector lineEnd{line->controls[1].x, line->controls[1].y};

        LC_AnalyticIntersectionCertificate out;
        out.proofDomain = box;
        if (strictlySeparatedBezierFromLine(controls, lineStart, lineEnd)) {
            out.outcome = Outcome::Excluded;
            out.proof = LC_IntersectionProof::AnalyticExclusion;
            return out;
        }
        const auto certificate = certifyMonotoneLineRoot(controls, lineStart, lineEnd);
        if (!certificate) return {};
        const auto& certifiedParameter = certificate->bezierParameter;
        const bool exactSpanEndpoint =
            (certifiedParameter.lo() == 0 && certifiedParameter.hi() == 0) ||
            (certifiedParameter.lo() == 1 && certifiedParameter.hi() == 1);
        if (exactSpanEndpoint) return {};

        const I sourceDomain = I::hull(m_segments[box.segmentA].t0, m_segments[box.segmentA].t1);
        const I lineDomain = I::hull(m_segments[box.segmentB].t0, m_segments[box.segmentB].t1);
        const I sourceParameter = intersect(certificate->bezierParameter + I::point(m_segments[box.segmentA].t0), sourceDomain);
        const I lineParameter = intersect(certificate->lineParameter + I::point(m_segments[box.segmentB].t0), lineDomain);
        if (!overlaps(sourceParameter, box.parameterA) || !overlaps(lineParameter, box.parameterB)) {
            out.outcome = Outcome::Excluded;
            out.proof = LC_IntersectionProof::AnalyticExclusion;
            return out;
        }
        if (!contains(box.segmentA, sourceParameter) || !contains(box.segmentB, lineParameter) ||
            sourceParameter.lo() < box.parameterA.lo() || sourceParameter.hi() > box.parameterA.hi() ||
            lineParameter.lo() < box.parameterB.lo() || lineParameter.hi() > box.parameterB.hi()) return {};
        out.outcome = Outcome::Unique;
        out.proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
        out.isolationA = sourceParameter;
        out.isolationB = lineParameter;
        out.kind = LC_ParametricIntersection::Kind::Transverse;
        return out;
    }

    Geo::ReferenceFrame m_frame;
    std::shared_ptr<const Spans> m_source, m_cutter;
    std::optional<Conic> m_conic;
    bool m_closed, m_cutterClosed, m_finiteLineCutter;
    Cancellation m_cancel;
    std::vector<LC_ParametricSegment> m_segments;
};

} // namespace LC_OffsetCacheTrim::detail
#endif
