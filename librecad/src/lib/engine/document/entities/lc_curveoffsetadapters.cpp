/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Source adapters: the one interface the offset engine reads a curve through. An
// adapter lives only for one request and holds the entity by reference; no result keeps it.

#include "lc_curveoffsetadapters.h"

#include "lc_curveoffset.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>
#include "lc_curvejet.h"
#include "lc_hyperbola.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_spline.h"

using namespace LC_CurveOffsetInternal;

namespace {

class SplineSource final : public OffsetSource {
public:
    explicit SplineSource(const RS_Spline& spline)
        : m_spline{spline},
          m_breaks{spline.getBreakParameters()},
          m_hull{spline.getData().controlPoints} {
    }

    bool closed() const override {
        return m_spline.isClosed();
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(const double t, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        return m_spline.tryEvaluateJet(t, side, out);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        return m_spline.tryBoundJet(a, b, out);
    }

    bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const override {
        return m_spline.tryBoundJet(a, b, out, true);
    }

    bool boundJetForCusp(const double a, const double b, const double signedDistance,
                         LC_CurveJetBounds& out) const override {
        return m_spline.tryBoundJetForCusp(a, b, out, signedDistance);
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_hull;
    }

    bool straightSegment(RS_Vector& start, RS_Vector& end) const override {
        // equal weights: unequal ones keep the line but not its linear parameter,
        // which the exact straight branch's provenance assumes
        const RS_SplineData& data = m_spline.getData();
        if (m_spline.getDegree() != 1 || m_spline.isClosed() || data.controlPoints.size() != 2 ||
            data.weights.size() != 2 || data.weights[0] != data.weights[1]) {
            return false;
        }
        start = data.controlPoints[0];
        end = data.controlPoints[1];
        return true;
    }

    bool cubicSpans() const override {
        const std::vector<double>& weights = m_spline.getData().weights;
        return m_spline.getDegree() <= 3 &&
               std::all_of(weights.begin(), weights.end(), [&](const double w) { return w == weights.front(); });
    }

    bool rationalCuspRootBounds() const override {
        const std::vector<double>& weights = m_spline.getData().weights;
        return !weights.empty() &&
               std::any_of(weights.begin() + 1, weights.end(),
                           [&](const double w) { return w != weights.front(); });
    }

    bool smoothCuspKnot(const double knot) const override {
        const RS_SplineData& data = m_spline.getData();
        const int degree = m_spline.getDegree();
        if (degree < 2 || !std::isfinite(knot) || data.weights.empty() ||
            !std::all_of(data.weights.begin(), data.weights.end(), [](const double weight) {
                return std::isfinite(weight) && weight > 0.0;
            })) {
            return false;
        }
        const auto multiplicity = std::count(data.knotslist.begin(), data.knotslist.end(), knot);
        return multiplicity <= degree - 2;
    }

private:
    const RS_Spline& m_spline;
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

class LineSource final : public OffsetSource {
public:
    static std::unique_ptr<OffsetSource> make(const RS_Line& line) {
        const RS_Vector start = line.getStartpoint();
        const RS_Vector end = line.getEndpoint();
        const double length = start.distanceTo(end);
        if (!isFinite(start) || !isFinite(end) || !std::isfinite(length) || !(length > 0.0)) return nullptr;
        return std::make_unique<LineSource>(RS_LineData{start, end});
    }

    explicit LineSource(const RS_LineData& data)
        : m_start{data.startpoint}, m_end{data.endpoint},
          m_length{m_start.distanceTo(m_end)}, m_direction{(m_end - m_start) * (1.0 / m_length)},
          m_breaks{0.0, m_length}, m_hull{m_start, m_end} {}

    bool closed() const override { return false; }
    const std::vector<double>& breaks() const override { return m_breaks; }
    bool jet(const double t, const LC_CurveEvaluationSide, LC_CurveJet& out) const override {
        out = LC_CurveJet{};
        if (!std::isfinite(t) || t < 0.0 || t > m_length) return false;
        out.point = m_start + m_direction * t;
        out.first = m_direction;
        out.second = RS_Vector{0.0, 0.0};
        return isFinite(out.point) && isFinite(out.first);
    }
    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        out = LC_CurveJetBounds{};
        if (!std::isfinite(a) || !std::isfinite(b) || a < 0.0 || b > m_length || a > b) return false;
        const RS_Vector pa = m_start + m_direction * a;
        const RS_Vector pb = m_start + m_direction * b;
        out.x = LC_Interval::hull(pa.x, pb.x); out.y = LC_Interval::hull(pa.y, pb.y);
        out.dx = LC_Interval::point(m_direction.x); out.dy = LC_Interval::point(m_direction.y);
        out.ddx = LC_Interval::point(0.0); out.ddy = LC_Interval::point(0.0);
        return out.isValid();
    }
    const std::vector<RS_Vector>& hull() const override { return m_hull; }
    bool straightSegment(RS_Vector& start, RS_Vector& end) const override {
        start = m_start; end = m_end; return true;
    }
    bool cubicSpans() const override { return true; }

private:
    RS_Vector m_start;
    RS_Vector m_end;
    double m_length;
    RS_Vector m_direction;
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

class SplinePointsSource final : public OffsetSource {
public:
    explicit SplinePointsSource(const LC_SplinePoints& spline)
        : m_spline{spline},
          m_hull{spline.getControlPoints()} {
        const size_t count = spline.getSegmentCount();
        if (count > 0) {
            for (size_t i = 0; i <= count; ++i) {
                m_breaks.push_back(static_cast<double>(i));
            }
        }
    }

    bool closed() const override {
        return m_spline.isClosed();
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(const double t, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        return m_spline.tryEvaluateJet(t, side, out);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        return m_spline.tryBoundJet(a, b, out);
    }

    bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const override {
        return m_spline.tryBoundJet(a, b, out, true);
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_hull;
    }

    bool straightSegment(RS_Vector& start, RS_Vector& end) const override {
        LC_SplinePointsSegment segment;
        if (m_spline.getSegmentCount() != 1 || !m_spline.tryGetSegment(0, segment) ||
            segment.kind != LC_SplinePointsSegment::Kind::Line) {
            return false;
        }
        start = segment.start;
        end = segment.end;
        return true;
    }

    bool cubicSpans() const override {
        return true; // quadratic segments
    }

private:
    const LC_SplinePoints& m_spline;
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

/**
 * A bounded arc of one branch of a hyperbola, in the entity's own parameter
 * phi in [angle1, angle2]:
 *   P(phi) = centre + u (s a cosh phi) + v (b sinh phi),
 * with u the unit major axis, v the minor axis a quarter turn from it, and
 * s = -1 on the left (reversed) branch, as LC_Hyperbola::getPoint() has it.
 * Its derivatives are exact, and cosh and sinh are monotone or convex on any
 * interval, so the bounds come from the ends of the interval (and cosh's
 * minimum at 0), widened for the rounding of the library functions. An
 * unbounded hyperbola has no ends and is not a source.
 */
class HyperbolaSource final : public OffsetSource {
public:
    static std::unique_ptr<OffsetSource> make(const LC_Hyperbola& hyperbola) {
        const LC_HyperbolaData& d = hyperbola.getData();
        const double a = hyperbola.getMajorRadius();
        const double b = hyperbola.getMinorRadius();
        // grip edits, imports and reversal leave the ends either way round
        const double lo = std::min(d.angle1, d.angle2);
        const double hi = std::max(d.angle1, d.angle2);
        if (!hyperbola.isValid() || hyperbola.isInfinite() || !std::isfinite(a) || !std::isfinite(b) || !(a > 0.0) ||
            !(b > 0.0) || !std::isfinite(lo) || !std::isfinite(hi) || !(lo < hi) || !d.center.valid ||
            !std::isfinite(d.center.x) || !std::isfinite(d.center.y)) {
            return nullptr;
        }
        return std::unique_ptr<OffsetSource>(new HyperbolaSource(d, a, b, lo, hi));
    }

    bool closed() const override {
        return false;
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(const double t, const LC_CurveEvaluationSide, LC_CurveJet& out) const override {
        out = LC_CurveJet{};
        if (!(t >= m_breaks.front() && t <= m_breaks.back())) {
            return false;
        }
        const double ch = std::cosh(t);
        const double sh = std::sinh(t);
        out.point = m_centre + m_u * (m_sa * ch) + m_v * (m_b * sh);
        out.first = m_u * (m_sa * sh) + m_v * (m_b * ch);
        out.second = m_u * (m_sa * ch) + m_v * (m_b * sh);
        return std::isfinite(out.point.x) && std::isfinite(out.point.y) && std::isfinite(out.first.x) &&
               std::isfinite(out.first.y);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        out = LC_CurveJetBounds{};
        if (!(a < b) || a < m_breaks.front() || b > m_breaks.back()) {
            return false;
        }
        const LC_Interval sh = widened(std::sinh(a), std::sinh(b)); // increasing
        const double cha = std::cosh(a);
        const double chb = std::cosh(b);
        const LC_Interval ch = (a <= 0.0 && b >= 0.0) ? widened(1.0, std::max(cha, chb))
                                                     : widened(std::min(cha, chb), std::max(cha, chb));
        // along u and v: s a cosh, b sinh for the point and the second derivative,
        // s a sinh, b cosh for the first
        const LC_Interval alongU = LC_Interval::point(m_sa) * ch;
        const LC_Interval alongV = LC_Interval::point(m_b) * sh;
        const LC_Interval firstU = LC_Interval::point(m_sa) * sh;
        const LC_Interval firstV = LC_Interval::point(m_b) * ch;
        const auto x = [&](const LC_Interval& su, const LC_Interval& sv) {
            return LC_Interval::point(m_u.x) * su + LC_Interval::point(m_v.x) * sv;
        };
        const auto y = [&](const LC_Interval& su, const LC_Interval& sv) {
            return LC_Interval::point(m_u.y) * su + LC_Interval::point(m_v.y) * sv;
        };
        out.x = LC_Interval::point(m_centre.x) + x(alongU, alongV);
        out.y = LC_Interval::point(m_centre.y) + y(alongU, alongV);
        out.dx = x(firstU, firstV);
        out.dy = y(firstU, firstV);
        out.ddx = x(alongU, alongV);
        out.ddy = y(alongU, alongV);
        return out.isValid();
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_hull;
    }

    bool straightSegment(RS_Vector&, RS_Vector&) const override {
        return false;
    }

private:
    HyperbolaSource(const LC_HyperbolaData& d, const double a, const double b, const double lo, const double hi)
        : m_centre{d.center},
          m_u{d.majorP / a},
          m_v{-d.majorP.y / a, d.majorP.x / a},
          m_sa{d.reversed ? -a : a},
          m_b{b},
          m_breaks{lo, hi} {
        // the corners of the box its bounds give: a convex set holding the arc
        LC_CurveJetBounds box;
        if (boundJet(lo, hi, box)) {
            m_hull = {{box.x.lo(), box.y.lo()}, {box.x.hi(), box.y.lo()}, {box.x.hi(), box.y.hi()},
                      {box.x.lo(), box.y.hi()}};
        }
    }

    /** [lo, hi] widened a few ulps: std::cosh and std::sinh are not correctly rounded. */
    static LC_Interval widened(double lo, double hi) {
        for (int i = 0; i < 4; ++i) {
            lo = std::nextafter(lo, -std::numeric_limits<double>::infinity());
            hi = std::nextafter(hi, std::numeric_limits<double>::infinity());
        }
        return LC_Interval::hull(lo, hi);
    }

    RS_Vector m_centre;
    RS_Vector m_u;
    RS_Vector m_v;
    double m_sa{0.0};
    double m_b{0.0};
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

/**
 * An ellipse or an elliptic arc, in its own parameter eta:
 *   P(eta) = centre + M cos eta + m sin eta,
 * with M the major axis vector (majorP) and m the minor one, a quarter turn
 * from M scaled by the ratio, as RS_Ellipse::getEllipsePoint() has it.
 * Neither is assumed the longer: an import may leave a ratio above 1. The
 * adapter's parameter t >= 0 runs the way the curve does, eta = eta0 + s t,
 * with s = -1 for a reversed one; a whole ellipse runs from eta0 = pi/4 over
 * 2 pi. Its spans end at eta = pi/4 + k pi/2, between the vertices: an
 * inward offset stalls at a vertex at the distance b^2/a, and a stall there
 * must not fall on a join of spans. The derivatives are exact, and the
 * bounds come from those of cos and sin over the interval.
 */
class EllipseSource final : public OffsetSource {
public:
    static std::unique_ptr<OffsetSource> make(const RS_Ellipse& ellipse) {
        return make(ellipse.getData(), !ellipse.isEllipticArc());
    }

    static std::unique_ptr<OffsetSource> make(const RS_EllipseData& d, const bool whole) {
        const RS_Vector major{d.majorP.x, d.majorP.y};
        const RS_Vector minor = RS_Vector{-d.majorP.y, d.majorP.x} * d.ratio;
        if (!isFinite(d.center) || !isFinite(major) || !std::isfinite(d.ratio) || !(d.ratio > 0.0) ||
            !(std::hypot(major.x, major.y) > 0.0) || !(std::hypot(minor.x, minor.y) > 0.0)) {
            return nullptr;
        }
        const double s = d.reversed ? -1.0 : 1.0;
        double start = M_PI_4;
        double sweep = 2.0 * M_PI;
        const bool closed = whole;
        if (!closed) {
            // as RS_Ellipse keeps an arc: from angle1 towards angle2, the way it runs
            start = d.angle1;
            double end = d.angle2;
            if (d.reversed) {
                if (end > start) {
                    end -= 2.0 * M_PI;
                }
            }
            else if (end < start) {
                end += 2.0 * M_PI;
            }
            sweep = std::min(std::abs(end - start), 2.0 * M_PI);
            if (!std::isfinite(start) || !(sweep > RS_TOLERANCE_ANGLE)) {
                return nullptr;
            }
        }
        return std::unique_ptr<OffsetSource>(new EllipseSource(
            d.center, major, minor, s, start, sweep, closed, d.ratio == 1.0));
    }

    bool closed() const override {
        return m_closed;
    }

    const std::vector<double>& breaks() const override {
        return m_breaks;
    }

    bool jet(double t, const LC_CurveEvaluationSide, LC_CurveJet& out) const override {
        out = LC_CurveJet{};
        if (!(t >= m_breaks.front() && t <= m_breaks.back())) {
            return false;
        }
        if (m_closed && t == m_breaks.back()) {
            t = m_breaks.front(); // the seam is one point
        }
        const double eta = m_start + m_s * t;
        const double c = std::cos(eta);
        const double sn = std::sin(eta);
        out.point = m_centre + m_major * c + m_minor * sn;
        out.first = (m_minor * c - m_major * sn) * m_s;
        out.second = (m_major * c + m_minor * sn) * -1.0;
        return isFinite(out.point) && isFinite(out.first) && isFinite(out.second);
    }

    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        out = LC_CurveJetBounds{};
        LC_Interval c;
        LC_Interval sn;
        if (!trigBounds(a, b, c, sn)) {
            return false;
        }
        const auto along = [](const double p, const double q, const LC_Interval& u, const LC_Interval& v) {
            return LC_Interval::point(p) * u + LC_Interval::point(q) * v;
        };
        const LC_Interval s = LC_Interval::point(m_s);
        out.x = LC_Interval::point(m_centre.x) + along(m_major.x, m_minor.x, c, sn);
        out.y = LC_Interval::point(m_centre.y) + along(m_major.y, m_minor.y, c, sn);
        out.dx = s * along(-m_major.x, m_minor.x, sn, c);
        out.dy = s * along(-m_major.y, m_minor.y, sn, c);
        out.ddx = -along(m_major.x, m_minor.x, c, sn);
        out.ddy = -along(m_major.y, m_minor.y, c, sn);
        return out.isValid();
    }

    bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const override {
        if (!boundJet(a, b, out)) {
            return false;
        }
        LC_Interval c;
        LC_Interval sn;
        trigBounds(a, b, c, sn);
        const LC_Interval mx = LC_Interval::point(m_major.x);
        const LC_Interval my = LC_Interval::point(m_major.y);
        const LC_Interval nx = LC_Interval::point(m_minor.x);
        const LC_Interval ny = LC_Interval::point(m_minor.y);
        // C' x C'' = s (M x m) whatever eta is; |C'|^2 = |m|^2 + (|M|^2 - |m|^2) sin^2 - 2 (M.m) sin cos,
        // whose last term vanishes but for the rounding of m
        out.crossProduct = LC_Interval::point(m_s) * (mx * ny - my * nx);
        const LC_Interval majorSquared = sqr(mx) + sqr(my);
        const LC_Interval minorSquared = sqr(nx) + sqr(ny);
        out.speedSquaredProduct = minorSquared + (majorSquared - minorSquared) * sqr(sn) -
                                  LC_Interval::point(2.0) * (mx * nx + my * ny) * (sn * c);
        return out.isValid();
    }

    const std::vector<RS_Vector>& hull() const override {
        return m_hull;
    }

    bool straightSegment(RS_Vector&, RS_Vector&) const override {
        return false;
    }

    bool shrinksAway(const double signedDistance, const double band) const override {
        if (!m_closed) {
            return false;
        }
        // the inside is on the left of an ellipse that runs anticlockwise
        const bool inwards = (signedDistance > 0.0) == (m_s * cross(m_major, m_minor) > 0.0);
        if (!inwards) {
            return false;
        }
        const double axis1 = std::hypot(m_major.x, m_major.y);
        const double axis2 = std::hypot(m_minor.x, m_minor.y);
        const double a = std::max(axis1, axis2);
        const double b = std::min(axis1, axis2); // the minor semi-axis
        const double d = std::abs(signedDistance);
        if (d >= b) {
            return true; // at or past the true vanishing distance: nothing at all is left
        }
        if (d < b * b / a) {
            return false; // below the cusp: an untrimmed, full-sized offset survives
        }
        // Between the cusp and b the offset is trimmed to a closed curve with
        // corners on the major axis, whose own half-extent there - not how
        // close d is to b - measures how much survives: it is this, not d
        // itself, that a highly eccentric ellipse's offset can still be large
        // at even when d is a hair below b (A3 finding: a fixed band on d
        // wrongly called a large surviving curve fully shrunk away).
        const double half = std::sqrt((a - b) * (a + b)) * std::sqrt(std::max(0.0, 1.0 - (d / b) * (d / b)));
        return half <= band;
    }

private:
    EllipseSource(const RS_Vector& centre, const RS_Vector& major, const RS_Vector& minor, const double s,
                  const double start, const double sweep, const bool closed, const bool circular)
        : m_centre{centre.x, centre.y},
          m_major{major},
          m_minor{minor},
          m_s{s},
          m_start{start},
          m_closed{closed} {
        // the ends, and where eta crosses pi/4 + k pi/2 in between
        m_breaks.push_back(0.0);
        const double quarter = M_PI_2;
        const bool circularArc = !closed && circular;
        if (circularArc) {
            const std::size_t pieces = static_cast<std::size_t>(std::ceil(sweep / quarter));
            for (std::size_t i = 1; i < pieces; ++i) {
                m_breaks.push_back(sweep * static_cast<double>(i) / static_cast<double>(pieces));
            }
        } else {
            double first = std::fmod(s * (M_PI_4 - start), quarter);
            if (first < 0.0) {
                first += quarter;
            }
            const double margin = 1e-9 * std::max(1.0, sweep);
            for (double t = first; t < sweep - margin; t += quarter) {
                if (t > margin) {
                    m_breaks.push_back(t);
                }
            }
        }
        m_breaks.push_back(sweep);
        // the corners of its exact box, padded for rounding
        RS_Vector lo{false};
        RS_Vector hi{false};
        const auto include = [&](const double eta) {
            const RS_Vector p = m_centre + m_major * std::cos(eta) + m_minor * std::sin(eta);
            lo = lo.valid ? RS_Vector::minimum(lo, p) : p;
            hi = hi.valid ? RS_Vector::maximum(hi, p) : p;
        };
        include(start);
        include(start + s * sweep);
        // where x or y is extreme: tan eta = m.x / M.x, m.y / M.y
        for (const double base : {std::atan2(minor.x, major.x), std::atan2(minor.y, major.y)}) {
            for (const double eta : {base, base + M_PI}) {
                double along = std::fmod(s * (eta - start), 2.0 * M_PI);
                if (along < 0.0) {
                    along += 2.0 * M_PI;
                }
                if (closed || along <= sweep) {
                    include(eta);
                }
            }
        }
        const double pad = 64.0 * g_eps *
                           (std::abs(m_centre.x) + std::abs(m_centre.y) + std::hypot(major.x, major.y) +
                            std::hypot(minor.x, minor.y));
        lo = lo - RS_Vector{pad, pad};
        hi = hi + RS_Vector{pad, pad};
        m_hull = {{lo.x, lo.y}, {hi.x, lo.y}, {hi.x, hi.y}, {lo.x, hi.y}};
    }

    /** cos and sin of eta over the adapter's [a, b], rounded outward. */
    bool trigBounds(const double a, const double b, LC_Interval& c, LC_Interval& sn) const {
        if (!(a < b) || a < m_breaks.front() || b > m_breaks.back()) {
            return false;
        }
        const double ea = m_start + m_s * a;
        const double eb = m_start + m_s * b;
        // eta itself is rounded: widen it by a few ulps of its size
        const double slack = 4.0 * g_eps * std::max({1.0, std::abs(ea), std::abs(eb)});
        const double lo = std::min(ea, eb) - slack;
        const double hi = std::max(ea, eb) + slack;
        c = boundCos(lo, hi);
        sn = boundCos(lo - M_PI_2, hi - M_PI_2); // sin eta = cos(eta - pi/2)
        return true;
    }

    RS_Vector m_centre;
    RS_Vector m_major;
    RS_Vector m_minor;
    double m_s{1.0};
    double m_start{0.0};
    bool m_closed{false};
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

class PolylineSource final : public OffsetSource, public PolylineOffsetSource {
public:
    static std::unique_ptr<OffsetSource> make(const RS_Polyline& polyline) {
        auto result = std::unique_ptr<PolylineSource>{new PolylineSource{polyline.isClosed()}};
        double cursor = 0.0;
        result->m_breaks.push_back(cursor);
        for (const RS_Entity* child : polyline) {
            if (!child) return nullptr;
            auto source = makeSource(*child);
            if (!source || source->breaks().size() < 2) return nullptr;
            LC_OffsetSegment primitive;
            const bool hasPrimitive = makeOffsetSegment(*child, primitive);
            const auto& local = source->breaks();
            const double span = local.back() - local.front();
            if (!std::isfinite(span) || !(span > 0.0) || !std::isfinite(cursor + span)) return nullptr;
            result->m_pieces.push_back({std::move(source), cursor, span, primitive, hasPrimitive});
            // Only the first break is shared. Rounding away a later break
            // would hide a child or merge two of its smooth spans.
            for (std::size_t i = 1; i < local.size(); ++i) {
                const double global = cursor + (local[i] - local.front());
                const double previous = result->m_breaks.back();
                // Bounds and one-sided jets also need a representable interior.
                if (!std::isfinite(global) || !(previous < global) ||
                    std::nextafter(previous, global) == global) return nullptr;
                result->m_breaks.push_back(global);
            }
            const auto& hull = result->m_pieces.back().source->hull();
            result->m_hull.insert(result->m_hull.end(), hull.begin(), hull.end());
            cursor += span;
        }
        if (result->m_pieces.empty() || result->m_breaks.size() < 2) return nullptr;
        return result;
    }

    bool closed() const override { return m_closed; }
    const std::vector<double>& breaks() const override { return m_breaks; }
    bool jet(const double t, const LC_CurveEvaluationSide side, LC_CurveJet& out) const override {
        const double parameter = m_closed && t == m_breaks.back() && side != LC_CurveEvaluationSide::Left
            ? m_breaks.front() : t;
        const auto index = pieceAt(parameter, side);
        if (!index) { out = LC_CurveJet{}; return false; }
        const auto& piece = m_pieces[*index];
        const auto local = localParameter(piece, parameter);
        if (!local) { out = LC_CurveJet{}; return false; }
        return piece.source->jet(*local, side, out);
    }
    bool boundJet(const double a, const double b, LC_CurveJetBounds& out) const override {
        const auto index = pieceAt(a + (b - a) * .5, LC_CurveEvaluationSide::Interior);
        if (!index) { out = LC_CurveJetBounds{}; return false; }
        const auto& piece = m_pieces[*index];
        const auto start = localParameter(piece, a);
        const auto end = localParameter(piece, b);
        if (!start || !end || *start > *end) {
            out = LC_CurveJetBounds{};
            return false;
        }
        // On a shrinking circle the normal motion almost cancels the source
        // motion. Bound speed and curvature together even during noding.
        if (piece.hasPrimitive && piece.primitive.arc)
            return piece.source->boundJetWithProducts(*start, *end, out);
        return piece.source->boundJet(*start, *end, out);
    }
    bool boundJetWithProducts(const double a, const double b, LC_CurveJetBounds& out) const override {
        const auto index = pieceAt(a + (b - a) * .5, LC_CurveEvaluationSide::Interior);
        if (!index) { out = LC_CurveJetBounds{}; return false; }
        const auto& piece = m_pieces[*index];
        const auto start = localParameter(piece, a);
        const auto end = localParameter(piece, b);
        if (!start || !end || *start > *end) {
            out = LC_CurveJetBounds{};
            return false;
        }
        return piece.source->boundJetWithProducts(*start, *end, out);
    }
    bool boundJetForCusp(const double a, const double b, const double signedDistance,
                         LC_CurveJetBounds& out) const override {
        const auto index = pieceAt(a + (b - a) * .5, LC_CurveEvaluationSide::Interior);
        if (!index) { out = LC_CurveJetBounds{}; return false; }
        const auto& piece = m_pieces[*index];
        const auto start = localParameter(piece, a);
        const auto end = localParameter(piece, b);
        if (!start || !end || *start > *end) {
            out = LC_CurveJetBounds{};
            return false;
        }
        return piece.source->boundJetForCusp(*start, *end, signedDistance, out);
    }
    const std::vector<RS_Vector>& hull() const override { return m_hull; }
    bool straightSegment(RS_Vector& start, RS_Vector& end) const override {
        if (m_closed || m_pieces.size() != 1) return false;
        return m_pieces.front().source->straightSegment(start, end);
    }
    bool straightSpan(const std::size_t span) const override {
        if (span + 1 >= m_breaks.size()) return false;
        const double middle = m_breaks[span] + (m_breaks[span + 1] - m_breaks[span]) * 0.5;
        const auto index = pieceAt(middle, LC_CurveEvaluationSide::Interior);
        if (!index) return false;
        const Piece& piece = m_pieces[*index];
        RS_Vector start;
        RS_Vector end;
        if (!piece.source->straightSegment(start, end)) return false;
        const auto localStart = localParameter(piece, m_breaks[span]);
        const auto localEnd = localParameter(piece, m_breaks[span + 1]);
        const auto& localBreaks = piece.source->breaks();
        if (!localStart || !localEnd) return false;
        const double roundoff = 16.0 * std::numeric_limits<double>::epsilon() *
            std::max({1.0, std::abs(m_breaks[span]), std::abs(m_breaks[span + 1]),
                      std::abs(piece.offset), std::abs(*localStart), std::abs(*localEnd),
                      std::abs(localBreaks.front()), std::abs(localBreaks.back())});
        const double slack = std::min(roundoff, (localBreaks.back() - localBreaks.front()) * 0.25);
        return std::abs(*localStart - localBreaks.front()) <= slack &&
               std::abs(*localEnd - localBreaks.back()) <= slack;
    }
    bool straightVertices(std::vector<RS_Vector>& vertices) const override {
        vertices.clear();
        if (!m_closed || m_pieces.size() < 3) return false;
        RS_Vector previousEnd;
        for (std::size_t i = 0; i < m_pieces.size(); ++i) {
            RS_Vector start;
            RS_Vector end;
            if (!m_pieces[i].source->straightSegment(start, end) || start.distanceTo(end) == 0.0) {
                vertices.clear();
                return false;
            }
            const double scale = std::max({1.0, std::abs(start.x), std::abs(start.y), std::abs(end.x),
                                           std::abs(end.y), std::abs(previousEnd.x), std::abs(previousEnd.y)});
            const double slack = 64.0 * std::numeric_limits<double>::epsilon() * scale;
            if (i > 0 && start.distanceTo(previousEnd) > slack) {
                vertices.clear();
                return false;
            }
            vertices.push_back(start);
            previousEnd = end;
        }
        const double scale = std::max({1.0, std::abs(previousEnd.x), std::abs(previousEnd.y),
                                       std::abs(vertices.front().x), std::abs(vertices.front().y)});
        if (previousEnd.distanceTo(vertices.front()) > 64.0 * std::numeric_limits<double>::epsilon() * scale) {
            vertices.clear();
            return false;
        }
        return true;
    }
    bool circularOffsetSpan(const double a, const double b, const double signedDistance,
                            LC_OffsetSegment& segment) const override {
        if (!(a < b) || !std::isfinite(signedDistance)) return false;
        const auto index = pieceAt(a + (b - a) * 0.5, LC_CurveEvaluationSide::Interior);
        if (!index) return false;
        const Piece& piece = m_pieces[*index];
        if (!piece.hasPrimitive || !piece.primitive.arc) return false;
        const double pieceEnd = piece.offset + piece.span;
        if (a < piece.offset || b > pieceEnd) return false;
        const auto localA = localParameter(piece, a);
        const auto localB = localParameter(piece, b);
        if (!localA || !localB || !(*localA < *localB)) return false;
        const double orientation = std::copysign(1.0, piece.primitive.sweep);
        const double radius = piece.primitive.radius - orientation * signedDistance;
        if (!(radius > 0.0) || !std::isfinite(radius)) return false;
        segment = piece.primitive;
        segment.radius = radius;
        segment.startAngle += orientation * *localA;
        segment.sweep = orientation * (*localB - *localA);
        segment.a = segment.centre + RS_Vector{std::cos(segment.startAngle), std::sin(segment.startAngle)} * radius;
        const double endAngle = segment.startAngle + segment.sweep;
        segment.b = segment.centre + RS_Vector{std::cos(endAngle), std::sin(endAngle)} * radius;
        return std::isfinite(segment.startAngle) && std::isfinite(segment.sweep) &&
               segment.sweep != 0.0 && isFinite(segment.a) && isFinite(segment.b);
    }
    bool hasCircularSegment() const override {
        return std::any_of(m_pieces.begin(), m_pieces.end(),
            [](const Piece& piece) { return piece.hasPrimitive && piece.primitive.arc; });
    }
    bool shrinksAway(const double d, const double band) const override {
        if (!m_closed) return false;
        // A ring of circular children can collapse at the radius before any
        // regular offset spans exist. Require one continuous turn of one circle.
        if (m_pieces.front().hasPrimitive && m_pieces.front().primitive.arc) {
            const auto& first = m_pieces.front().primitive;
            // Rounding in the original frame survives localization. Keep the
            // residual radius and centre error within one evaluation budget.
            const double slack = 0.5 * band;
            RS_Vector end = first.a;
            double turn = 0.0;
            for (const auto& piece : m_pieces) {
                const auto& arc = piece.primitive;
                if (!piece.hasPrimitive || !arc.arc || arc.sweep * d <= 0.0 ||
                    end.distanceTo(arc.a) > slack || arc.centre.distanceTo(first.centre) > slack ||
                    std::abs(arc.radius - first.radius) > slack || std::abs(d) + slack < arc.radius) return false;
                end = arc.b;
                turn += arc.sweep;
            }
            return end.distanceTo(first.a) <= slack && std::abs(std::abs(turn) - 2 * M_PI) <= 128 * g_eps;
        }

        // A convex inset cannot enclose any area once a containing strip
        // is at most two radii wide. Work in the first edge's frame so a
        // rotated rectangle has the same limit. Reject multiply wound paths.
        std::vector<RS_Vector> vertices;
        if (!straightVertices(vertices)) return false;
        const RS_Vector edge = vertices[1] - vertices[0];
        const RS_Vector axis = edge * (1.0 / edge.magnitude());
        const double limit = 2.0 * std::abs(d) + band;
        RS_Vector lo{0, 0}, hi{0, 0};
        for (const auto& p : vertices) {
            const auto delta = p - vertices.front();
            const RS_Vector local{dot(delta, axis), cross(axis, delta)};
            lo = RS_Vector::minimum(lo, local);
            hi = RS_Vector::maximum(hi, local);
            if (hi.x - lo.x > limit && hi.y - lo.y > limit) return false;
        }
        double turn = 0.0;
        for (size_t i = 0; i < vertices.size(); ++i) {
            const auto& a = vertices[i];
            const auto& b = vertices[(i + 1) % vertices.size()];
            const auto& c = vertices[(i + 2) % vertices.size()];
            const double area = cross(b - a, c - b);
            const double along = dot(b - a, c - b);
            // Accept forward collinear subdivisions within evaluation error.
            if (area * d <= 0.0 && (along <= 0.0 || std::abs(area) > band * a.distanceTo(c))) return false;
            turn += std::atan2(area, along);
        }
        return std::abs(turn - std::copysign(2 * M_PI, d)) <= 64 * g_eps * vertices.size();
    }
    bool cubicSpans() const override {
        return std::all_of(m_pieces.begin(), m_pieces.end(),
            [](const Piece& piece) { return piece.source->cubicSpans(); });
    }

private:
    struct Piece {
        std::unique_ptr<OffsetSource> source;
        double offset;
        double span;
        LC_OffsetSegment primitive;
        bool hasPrimitive;
    };
    explicit PolylineSource(const bool closed) : m_closed{closed} {}

    static std::optional<double> localParameter(const Piece& piece, const double parameter) {
        const auto& breaks = piece.source->breaks();
        const double first = breaks.front();
        const double last = breaks.back();
        if (parameter == piece.offset + piece.span) return last;
        const double mapped = first + (parameter - piece.offset);
        // The concatenated parameter can be much larger than this child's
        // parameter when polyline spans mix lengths and angles.
        const double roundoff = 16.0 * std::numeric_limits<double>::epsilon() *
            std::max({1.0, std::abs(parameter), std::abs(piece.offset), std::abs(mapped),
                      std::abs(first), std::abs(last)});
        const double slack = std::min(roundoff, (last - first) * 0.25);
        if (!std::isfinite(mapped) || mapped < first - slack || mapped > last + slack)
            return std::nullopt;
        return std::clamp(mapped, first, last);
    }

    std::optional<std::size_t> pieceAt(const double t, const LC_CurveEvaluationSide side) const {
        if (!std::isfinite(t) || m_pieces.empty() || t < 0.0 || t > m_breaks.back()) return std::nullopt;
        // At a join only the left limit belongs to the preceding child.
        // The final child owns the upper endpoint unless jet wrapped the seam.
        const auto found = std::partition_point(m_pieces.begin(), m_pieces.end() - 1,
            [t, side](const Piece& piece) {
                const double end = piece.offset + piece.span;
                return end < t || (end == t && side != LC_CurveEvaluationSide::Left);
            });
        return static_cast<std::size_t>(found - m_pieces.begin());
    }

    bool m_closed;
    std::vector<Piece> m_pieces;
    std::vector<double> m_breaks;
    std::vector<RS_Vector> m_hull;
};

} // namespace

namespace LC_CurveOffsetInternal {

std::unique_ptr<OffsetSource> makeSource(const RS_Entity& entity) {
    if (const auto* line = dynamic_cast<const RS_Line*>(&entity)) return LineSource::make(*line);
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&entity)) {
        return std::make_unique<SplineSource>(*spline);
    }
    if (const auto* points = dynamic_cast<const LC_SplinePoints*>(&entity)) {
        return std::make_unique<SplinePointsSource>(*points);
    }
    if (const auto* hyperbola = dynamic_cast<const LC_Hyperbola*>(&entity)) {
        return HyperbolaSource::make(*hyperbola);
    }
    if (const auto* arc = dynamic_cast<const RS_Arc*>(&entity)) {
        const RS_ArcData& source = arc->getData();
        RS_EllipseData data;
        data.center = source.center; data.majorP = {source.radius, 0.0}; data.ratio = 1.0;
        data.angle1 = source.angle1; data.angle2 = source.angle2; data.reversed = source.reversed;
        data.isArc = source.angle1 != source.angle2;
        return EllipseSource::make(data, source.angle1 == source.angle2);
    }
    if (const auto* circle = dynamic_cast<const RS_Circle*>(&entity)) {
        const RS_CircleData& source = circle->getData();
        RS_EllipseData data;
        data.center = source.center; data.majorP = {source.radius, 0.0}; data.ratio = 1.0;
        return EllipseSource::make(data, true);
    }
    if (const auto* polyline = dynamic_cast<const RS_Polyline*>(&entity)) {
        return PolylineSource::make(*polyline);
    }
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&entity)) {
        return EllipseSource::make(*ellipse);
    }
    return nullptr;
}

/** cos over [a, b], rounded outward. */
LC_Interval boundCos(const double a, const double b) {
    double lo = std::min(std::cos(a), std::cos(b));
    double hi = std::max(std::cos(a), std::cos(b));
    // the extremes at the multiples of pi inside
    for (double k = std::ceil(a / M_PI); k * M_PI <= b; k += 1.0) {
        if (std::fmod(std::abs(k), 2.0) == 0.0) {
            hi = 1.0;
        }
        else {
            lo = -1.0;
        }
    }
    const double pad = 8.0 * g_eps;
    return LC_Interval::hull(std::max(-1.0, lo - pad), std::min(1.0, hi + pad));
}

const PolylineOffsetSource* asPolylineSource(const OffsetSource& source) {
    return dynamic_cast<const PolylineSource*>(&source);
}

} // namespace LC_CurveOffsetInternal
