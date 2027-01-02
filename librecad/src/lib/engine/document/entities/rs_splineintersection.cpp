/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Analytic intersections of an RS_Spline with lines, conics, arcs and other splines.

#include "rs_spline.h"

#include "lc_curvejet.h"
#include "lc_hyperbola.h"
#include "lc_parabola.h"
#include "lc_quadratic.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_constructionline.h"
#include "rs_ellipse.h"
#include "rs_entitycontainer.h"
#include "rs_line.h"
#include "rs_polyline.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {

constexpr double kParamTol = 1e-12;
constexpr int kMaxIsolateDepth = 64;

struct Homogeneous {
    long double x = 0;
    long double y = 0;
    long double w = 1;
};

struct Piece {
    int degree = 0;
    double u0 = 0;
    double u1 = 0;
    std::vector<Homogeneous> controls;
};

long double binomial(const int n, const int k) {
    if (k < 0 || k > n) {
        return 0;
    }
    long double value = 1;
    const int m = std::min(k, n - k);
    for (int i = 1; i <= m; ++i) {
        value = value * (n - m + i) / i;
    }
    return value;
}

long double evalBernstein(const std::vector<long double>& coeff, long double t) {
    std::vector<long double> work = coeff;
    for (size_t level = work.size(); level-- > 1;) {
        for (size_t i = 0; i < level; ++i) {
            work[i] = (1 - t) * work[i] + t * work[i + 1];
        }
    }
    return work.empty() ? 0 : work.front();
}

void splitBernstein(const std::vector<long double>& coeff, std::vector<long double>& left,
                    std::vector<long double>& right) {
    const size_t n = coeff.size();
    std::vector<std::vector<long double>> levels(n, coeff);
    for (size_t level = 1; level < n; ++level) {
        levels[level].resize(n - level);
        for (size_t i = 0; i + level < n; ++i) {
            levels[level][i] = 0.5L * (levels[level - 1][i] + levels[level - 1][i + 1]);
        }
    }
    left.resize(n);
    right.resize(n);
    for (size_t i = 0; i < n; ++i) {
        left[i] = levels[i][0];
        right[i] = levels[n - 1 - i][i];
    }
}

std::vector<long double> derivativeBernstein(const std::vector<long double>& coeff) {
    if (coeff.size() < 2) {
        return {0};
    }
    const int n = static_cast<int>(coeff.size()) - 1;
    std::vector<long double> deriv(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        deriv[static_cast<size_t>(i)] = n * (coeff[static_cast<size_t>(i) + 1] - coeff[static_cast<size_t>(i)]);
    }
    return deriv;
}

std::vector<long double> multiplyBernstein(const std::vector<long double>& a,
                                           const std::vector<long double>& b) {
    const int m = static_cast<int>(a.size()) - 1;
    const int n = static_cast<int>(b.size()) - 1;
    std::vector<long double> product(static_cast<size_t>(m + n + 1), 0);
    for (int k = 0; k <= m + n; ++k) {
        long double sum = 0;
        for (int i = std::max(0, k - n); i <= std::min(k, m); ++i) {
            sum += binomial(m, i) * binomial(n, k - i) * a[static_cast<size_t>(i)]
                * b[static_cast<size_t>(k - i)];
        }
        product[static_cast<size_t>(k)] = sum / binomial(m + n, k);
    }
    return product;
}

std::vector<long double> scaleBernstein(std::vector<long double> coeff, const long double scale) {
    for (long double& value : coeff) {
        value *= scale;
    }
    return coeff;
}

std::vector<long double> addBernstein(std::vector<long double> a, const std::vector<long double>& b) {
    if (a.size() < b.size()) {
        a.resize(b.size(), 0);
    }
    for (size_t i = 0; i < b.size(); ++i) {
        a[i] += b[i];
    }
    return a;
}

long double coeffScale(const std::vector<long double>& coeff) {
    long double scale = 0;
    for (const long double value : coeff) {
        scale = std::max(scale, std::abs(value));
    }
    return scale;
}

void isolateRoots(const std::vector<long double>& bern, const double t0, const double t1,
                  const int depth, const long double originScale, std::vector<double>& roots) {
    if (!(originScale > 0) || !std::isfinite(static_cast<double>(originScale))) {
        return;
    }
    const long double scale = coeffScale(bern);
    const long double tol = originScale * 1e-12L;
    if (scale <= tol) {
        roots.push_back(0.5 * (t0 + t1));
        return;
    }
    bool positive = true;
    bool negative = true;
    for (const long double value : bern) {
        positive = positive && value > tol;
        negative = negative && value < -tol;
    }
    if (positive || negative) {
        return;
    }
    if (depth >= kMaxIsolateDepth || t1 - t0 <= kParamTol) {
        const long double mid = evalBernstein(bern, 0.5L);
        if (std::abs(mid) <= originScale * 1e-8L) {
            roots.push_back(0.5 * (t0 + t1));
        }
        return;
    }
    std::vector<long double> left;
    std::vector<long double> right;
    splitBernstein(bern, left, right);
    const double mid = 0.5 * (t0 + t1);
    isolateRoots(left, t0, mid, depth + 1, originScale, roots);
    isolateRoots(right, mid, t1, depth + 1, originScale, roots);
}

double refineRoot(const std::vector<long double>& bern, double t) {
    const std::vector<long double> deriv = derivativeBernstein(bern);
    const long double scale = std::max(coeffScale(bern), 1e-30L);
    for (int i = 0; i < 12; ++i) {
        const long double value = evalBernstein(bern, t);
        const long double slope = evalBernstein(deriv, t);
        if (std::abs(slope) <= scale * 1e-18L) {
            break;
        }
        const double next = t - static_cast<double>(value / slope);
        if (!std::isfinite(next)) {
            break;
        }
        t = std::clamp(next, 0.0, 1.0);
    }
    return t;
}

std::vector<double> uniqueParameters(std::vector<double> roots) {
    std::sort(roots.begin(), roots.end());
    std::vector<double> unique;
    for (const double root : roots) {
        if (root < -1e-10 || root > 1.0 + 1e-10) {
            continue;
        }
        const double clamped = std::clamp(root, 0.0, 1.0);
        if (unique.empty() || clamped - unique.back() > 1e-5) {
            unique.push_back(clamped);
        }
    }
    return unique;
}

Homogeneous evaluateHomogeneous(const Piece& piece, const long double t) {
    std::vector<Homogeneous> work = piece.controls;
    for (size_t level = work.size(); level-- > 1;) {
        for (size_t i = 0; i < level; ++i) {
            work[i].x = (1 - t) * work[i].x + t * work[i + 1].x;
            work[i].y = (1 - t) * work[i].y + t * work[i + 1].y;
            work[i].w = (1 - t) * work[i].w + t * work[i + 1].w;
        }
    }
    return work.front();
}

bool cartesian(const Homogeneous& point, RS_Vector& out) {
    if (!(std::abs(point.w) > 1e-18L) || !std::isfinite(static_cast<double>(point.w))) {
        return false;
    }
    out = RS_Vector(static_cast<double>(point.x / point.w), static_cast<double>(point.y / point.w));
    return out.valid && std::isfinite(out.x) && std::isfinite(out.y);
}

void splitPiece(const Piece& piece, Piece& left, Piece& right) {
    const size_t n = piece.controls.size();
    std::vector<std::vector<Homogeneous>> levels(n, piece.controls);
    for (size_t level = 1; level < n; ++level) {
        levels[level].resize(n - level);
        for (size_t i = 0; i + level < n; ++i) {
            levels[level][i].x = 0.5L * (levels[level - 1][i].x + levels[level - 1][i + 1].x);
            levels[level][i].y = 0.5L * (levels[level - 1][i].y + levels[level - 1][i + 1].y);
            levels[level][i].w = 0.5L * (levels[level - 1][i].w + levels[level - 1][i + 1].w);
        }
    }
    left = piece;
    right = piece;
    left.controls.resize(n);
    right.controls.resize(n);
    for (size_t i = 0; i < n; ++i) {
        left.controls[i] = levels[i][0];
        right.controls[i] = levels[n - 1 - i][i];
    }
    const double mid = 0.5 * (piece.u0 + piece.u1);
    left.u1 = mid;
    right.u0 = mid;
}

bool hullBox(const Piece& piece, double& minX, double& minY, double& maxX, double& maxY) {
    minX = minY = std::numeric_limits<double>::infinity();
    maxX = maxY = -std::numeric_limits<double>::infinity();
    for (const Homogeneous& control : piece.controls) {
        RS_Vector point;
        if (!cartesian(control, point)) {
            return false;
        }
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
    return minX <= maxX;
}

bool boxesOverlap(const Piece& a, const Piece& b, const double margin) {
    double aMinX, aMinY, aMaxX, aMaxY, bMinX, bMinY, bMaxX, bMaxY;
    if (!hullBox(a, aMinX, aMinY, aMaxX, aMaxY) || !hullBox(b, bMinX, bMinY, bMaxX, bMaxY)) {
        return true;
    }
    return aMinX <= bMaxX + margin && bMinX <= aMaxX + margin
        && aMinY <= bMaxY + margin && bMinY <= aMaxY + margin;
}

double hullDiameter(const Piece& piece) {
    double minX, minY, maxX, maxY;
    if (!hullBox(piece, minX, minY, maxX, maxY)) {
        return std::numeric_limits<double>::infinity();
    }
    return std::hypot(maxX - minX, maxY - minY);
}

bool insertKnotLocal(std::vector<RS_Vector>& controls, std::vector<double>& weights,
                     std::vector<double>& knots, const int degree, const double u) {
    const size_t p = static_cast<size_t>(degree);
    const size_t n = controls.size();
    if (n <= p + 1 || weights.size() != n || knots.size() != n + p + 1) {
        return false;
    }
    const double umin = knots[p];
    const double umax = knots[n];
    if (u <= umin + RS_TOLERANCE || u >= umax - RS_TOLERANCE) {
        return false;
    }
    size_t k = p;
    if (u >= knots[n]) {
        k = n - 1;
    } else if (u > knots[p]) {
        const auto it = std::upper_bound(knots.cbegin(), knots.cend(), u);
        k = static_cast<size_t>(std::distance(knots.cbegin(), it) - 1);
    }
    size_t multiplicity = 0;
    for (int j = static_cast<int>(k); j >= 0 && std::abs(knots[static_cast<size_t>(j)] - u) <= RS_TOLERANCE; --j) {
        ++multiplicity;
    }
    if (multiplicity >= p) {
        return false;
    }
    struct HW {
        long double x, y, w;
    };
    std::vector<HW> source(n);
    std::vector<HW> inserted(n + 1);
    for (size_t i = 0; i < n; ++i) {
        source[i] = {controls[i].x * weights[i], controls[i].y * weights[i], weights[i]};
    }
    const size_t unchanged = k - p + 1;
    for (size_t i = 0; i < unchanged; ++i) {
        inserted[i] = source[i];
    }
    for (size_t i = k - multiplicity; i < n; ++i) {
        inserted[i + 1] = source[i];
    }
    for (size_t i = k - multiplicity; i >= k - p + 1; --i) {
        const double span = knots[i + p] - knots[i];
        const long double alpha = span > RS_TOLERANCE ? (u - knots[i]) / span : 0.5L;
        inserted[i] = {
            source[i].x * alpha + source[i - 1].x * (1 - alpha),
            source[i].y * alpha + source[i - 1].y * (1 - alpha),
            source[i].w * alpha + source[i - 1].w * (1 - alpha)
        };
        if (i == 0) {
            break;
        }
    }
    knots.insert(knots.begin() + static_cast<std::ptrdiff_t>(k + 1), u);
    controls.resize(n + 1);
    weights.resize(n + 1);
    for (size_t i = 0; i <= n; ++i) {
        if (!(inserted[i].w > RS_TOLERANCE)) {
            return false;
        }
        controls[i] = RS_Vector(static_cast<double>(inserted[i].x / inserted[i].w),
                                static_cast<double>(inserted[i].y / inserted[i].w));
        weights[i] = static_cast<double>(inserted[i].w);
    }
    return true;
}

bool extractPieces(const RS_Spline& source, std::vector<Piece>& pieces, RS_Vector& origin) {
    pieces.clear();
    if (!source.validate()) {
        return false;
    }
    const int degree = source.getDegree();
    if (degree < 1 || degree > RS_Spline::MaxSupportedDegree) {
        return false;
    }
    // Public getters unwrap a closed spline and drop the wrapped seam. The
    // stored net is the curve that evaluation uses, including that seam.
    std::vector<RS_Vector> controls = source.isClosed()
        ? source.getData().controlPoints
        : source.getControlPoints();
    std::vector<double> weights = source.isClosed()
        ? source.getData().weights
        : source.getWeights();
    std::vector<double> knots = source.isClosed()
        ? source.getData().knotslist
        : source.getKnotVector();
    const std::vector<double> breaks = source.getBreakParameters();
    if (breaks.size() < 2 || weights.size() != controls.size()) {
        return false;
    }
    for (size_t i = 1; i + 1 < breaks.size(); ++i) {
        for (int guard = 0; guard < degree; ++guard) {
            int multiplicity = 0;
            for (const double knot : knots) {
                if (std::abs(knot - breaks[i]) <= RS_TOLERANCE) {
                    ++multiplicity;
                }
            }
            if (multiplicity >= degree) {
                break;
            }
            if (!insertKnotLocal(controls, weights, knots, degree, breaks[i])) {
                return false;
            }
        }
    }
    const size_t count = controls.size();
    if (count < static_cast<size_t>(degree) + 1
        || (count - 1) % static_cast<size_t>(degree) != 0
        || weights.size() != count) {
        return false;
    }
    const size_t pieceCount = (count - 1) / static_cast<size_t>(degree);
    if (pieceCount + 1 != breaks.size()) {
        return false;
    }
    long double ox = 0;
    long double oy = 0;
    for (const RS_Vector& point : controls) {
        ox += point.x;
        oy += point.y;
    }
    ox /= static_cast<long double>(count);
    oy /= static_cast<long double>(count);
    origin = RS_Vector(static_cast<double>(ox), static_cast<double>(oy));
    pieces.resize(pieceCount);
    for (size_t piece = 0; piece < pieceCount; ++piece) {
        pieces[piece].degree = degree;
        pieces[piece].u0 = breaks[piece];
        pieces[piece].u1 = breaks[piece + 1];
        pieces[piece].controls.resize(static_cast<size_t>(degree) + 1);
        const size_t start = piece * static_cast<size_t>(degree);
        for (int i = 0; i <= degree; ++i) {
            const RS_Vector& point = controls[start + static_cast<size_t>(i)];
            const long double weight = weights[start + static_cast<size_t>(i)];
            if (!(weight > 0) || !point.valid) {
                return false;
            }
            pieces[piece].controls[static_cast<size_t>(i)] = {
                weight * (point.x - origin.x),
                weight * (point.y - origin.y),
                weight
            };
        }
    }
    return !pieces.empty();
}

double pointScale(const RS_Vector& point) {
    return std::max({1.0, std::abs(point.x), std::abs(point.y)});
}

void publish(RS_VectorSolutions& hits, const RS_Vector& point) {
    if (!point.valid) {
        return;
    }
    const double tol = 1e-5;
    for (const RS_Vector& kept : hits) {
        if (kept.distanceTo(point) <= tol) {
            return;
        }
    }
    hits.push_back(point);
}

bool onSegment(const RS_Line& line, const RS_Vector& point) {
    const RS_Vector start = line.getStartpoint();
    const RS_Vector delta = line.getEndpoint() - start;
    const double length2 = delta.squared();
    if (!(length2 > 0)) {
        return point.distanceTo(start) <= 1e-8 * pointScale(point);
    }
    const double t = (point - start).dotP(delta) / length2;
    if (t < -1e-9 || t > 1.0 + 1e-9) {
        return false;
    }
    const RS_Vector projected = start + delta * std::clamp(t, 0.0, 1.0);
    return projected.distanceTo(point) <= 1e-8 * pointScale(point);
}

std::vector<long double> componentBernstein(const Piece& piece, const int which) {
    std::vector<long double> coeff(piece.controls.size());
    for (size_t i = 0; i < piece.controls.size(); ++i) {
        coeff[i] = which == 0 ? piece.controls[i].x
                 : which == 1 ? piece.controls[i].y
                              : piece.controls[i].w;
    }
    return coeff;
}

bool pointOnPiece(const RS_Spline& spline, const Piece& piece, const double local,
                  RS_Vector& point) {
    const double u = piece.u0 + local * (piece.u1 - piece.u0);
    LC_CurveJet jet;
    const LC_CurveEvaluationSide side = local >= 1.0 - 1e-15
        ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right;
    if (!spline.tryEvaluateJet(std::clamp(u, piece.u0, piece.u1), side, jet) || !jet.point.valid) {
        return false;
    }
    point = jet.point;
    return true;
}

template <typename Accept>
void collectPolynomialHits(const RS_Spline& spline, const Piece& piece,
                           const std::vector<long double>& bern, RS_VectorSolutions& hits,
                           Accept accept) {
    std::vector<double> roots;
    isolateRoots(bern, 0.0, 1.0, 0, std::max(coeffScale(bern), 0.0L), roots);
    const long double scale = std::max(coeffScale(bern), 1e-30L);
    for (double root : uniqueParameters(std::move(roots))) {
        root = refineRoot(bern, root);
        if (std::abs(evalBernstein(bern, root)) > scale * 1e-7L) {
            continue;
        }
        RS_Vector point;
        if (!pointOnPiece(spline, piece, root, point)) {
            continue;
        }
        if (accept(point)) {
            publish(hits, point);
        }
    }
}

void intersectLine(const RS_Spline& spline, const std::vector<Piece>& pieces,
                   const RS_Vector& origin, const RS_Line& line, RS_VectorSolutions& hits) {
    const LC_Quadratic quadratic = line.getQuadratic();
    const std::vector<double> ce = quadratic.getCoefficients();
    if (ce.size() < 3) {
        return;
    }
    const long double a = ce[0];
    const long double b = ce[1];
    const long double c = ce[2] + a * origin.x + b * origin.y;
    for (const Piece& piece : pieces) {
        std::vector<long double> bern(piece.controls.size());
        for (size_t i = 0; i < piece.controls.size(); ++i) {
            bern[i] = a * piece.controls[i].x + b * piece.controls[i].y + c * piece.controls[i].w;
        }
        collectPolynomialHits(spline, piece, bern, hits, [&](const RS_Vector& point) {
            return onSegment(line, point);
        });
    }
}

void intersectConstructionLine(const RS_Spline& spline, const std::vector<Piece>& pieces,
                               const RS_Vector& origin, const RS_ConstructionLine& line,
                               RS_VectorSolutions& hits) {
    const RS_Vector delta = line.getPoint2() - line.getPoint1();
    if (!delta.valid || !(delta.squared() > 0)) {
        return;
    }
    // A construction line is infinite. The finite-segment clip used for an
    // RS_Line would drop hits outside the two definition points.
    const LC_Quadratic quadratic = line.getQuadratic();
    const std::vector<double> ce = quadratic.getCoefficients();
    if (ce.size() < 3) {
        return;
    }
    const long double a = ce[0];
    const long double b = ce[1];
    const long double c = ce[2] + a * origin.x + b * origin.y;
    for (const Piece& piece : pieces) {
        std::vector<long double> bern(piece.controls.size());
        for (size_t i = 0; i < piece.controls.size(); ++i) {
            bern[i] = a * piece.controls[i].x + b * piece.controls[i].y + c * piece.controls[i].w;
        }
        collectPolynomialHits(spline, piece, bern, hits, [&](const RS_Vector& point) {
            return line.isPointOnEntity(point, 1e-7 * pointScale(point));
        });
    }
}

template <typename Accept>
void intersectCircleLocus(const RS_Spline& spline, const std::vector<Piece>& pieces,
                          const RS_Vector& origin, const RS_Vector& center, const long double radius,
                          RS_VectorSolutions& hits, Accept accept) {
    if (!(radius > 0) || !center.valid) {
        return;
    }
    const long double cx = center.x - origin.x;
    const long double cy = center.y - origin.y;
    for (const Piece& piece : pieces) {
        const auto x = componentBernstein(piece, 0);
        const auto y = componentBernstein(piece, 1);
        const auto w = componentBernstein(piece, 2);
        auto xShift = x;
        auto yShift = y;
        for (size_t i = 0; i < w.size(); ++i) {
            xShift[i] -= cx * w[i];
            yShift[i] -= cy * w[i];
        }
        auto bern = addBernstein(multiplyBernstein(xShift, xShift), multiplyBernstein(yShift, yShift));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(w, w), -radius * radius));
        collectPolynomialHits(spline, piece, bern, hits, accept);
    }
}

void intersectCircle(const RS_Spline& spline, const std::vector<Piece>& pieces,
                     const RS_Vector& origin, const RS_Circle& circle, RS_VectorSolutions& hits) {
    const RS_Vector center = circle.getCenter();
    const long double radius = circle.getRadius();
    intersectCircleLocus(spline, pieces, origin, center, radius, hits, [&](const RS_Vector& point) {
        const double residual = std::abs(point.distanceTo(center) - static_cast<double>(radius));
        return residual <= 1e-7 * pointScale(point);
    });
}

void intersectArc(const RS_Spline& spline, const std::vector<Piece>& pieces,
                  const RS_Vector& origin, const RS_Arc& arc, RS_VectorSolutions& hits) {
    const RS_Vector center = arc.getCenter();
    const long double radius = arc.getRadius();
    intersectCircleLocus(spline, pieces, origin, center, radius, hits, [&](const RS_Vector& point) {
        const double residual = std::abs(point.distanceTo(center) - static_cast<double>(radius));
        // The circle equation finds the supporting circle. The arc itself keeps
        // only the angular span, including its endpoints.
        return residual <= 1e-7 * pointScale(point)
            && arc.isPointOnEntity(point, 1e-7 * pointScale(point));
    });
}

void intersectEllipse(const RS_Spline& spline, const std::vector<Piece>& pieces,
                      const RS_Vector& origin, const RS_Ellipse& ellipse, RS_VectorSolutions& hits) {
    const RS_Vector center = ellipse.getCenter();
    const RS_Vector major = ellipse.getMajorP();
    const double majorRadius = major.magnitude();
    const double ratio = ellipse.getRatio();
    if (!(majorRadius > 0) || !(ratio > 0)) {
        return;
    }
    const double minorRadius = majorRadius * ratio;
    const RS_Vector axis = major / majorRadius;
    const RS_Vector perp(-axis.y, axis.x);
    const long double cx = center.x - origin.x;
    const long double cy = center.y - origin.y;
    for (const Piece& piece : pieces) {
        const auto x = componentBernstein(piece, 0);
        const auto y = componentBernstein(piece, 1);
        const auto w = componentBernstein(piece, 2);
        std::vector<long double> localX(w.size());
        std::vector<long double> localY(w.size());
        for (size_t i = 0; i < w.size(); ++i) {
            const long double dx = x[i] - cx * w[i];
            const long double dy = y[i] - cy * w[i];
            localX[i] = dx * axis.x + dy * axis.y;
            localY[i] = dx * perp.x + dy * perp.y;
        }
        auto bern = addBernstein(
            scaleBernstein(multiplyBernstein(localX, localX), minorRadius * minorRadius),
            scaleBernstein(multiplyBernstein(localY, localY), majorRadius * majorRadius));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(w, w),
            -majorRadius * majorRadius * minorRadius * minorRadius));
        collectPolynomialHits(spline, piece, bern, hits, [&](const RS_Vector& point) {
            return ellipse.isPointOnEntity(point, 1e-7 * pointScale(point));
        });
    }
}

bool nonRational(const Piece& piece) {
    for (const Homogeneous& control : piece.controls) {
        if (std::abs(control.w - 1) > 1e-12L) {
            return false;
        }
    }
    return true;
}

std::vector<long double> bernsteinToMonomial(const std::vector<long double>& bern) {
    const int n = static_cast<int>(bern.size()) - 1;
    std::vector<long double> mono(bern.size(), 0);
    for (int i = 0; i <= n; ++i) {
        const long double scale = binomial(n, i) * bern[static_cast<size_t>(i)];
        for (int j = 0; j <= n - i; ++j) {
            const long double term = scale * binomial(n - i, j) * ((j % 2) ? -1 : 1);
            mono[static_cast<size_t>(i + j)] += term;
        }
    }
    return mono;
}

long double evalMonomial(const std::vector<long double>& mono, const long double t) {
    long double value = 0;
    for (size_t i = mono.size(); i-- > 0;) {
        value = value * t + mono[i];
    }
    return value;
}

long double determinant(std::vector<std::vector<long double>> matrix) {
    const size_t n = matrix.size();
    long double det = 1;
    for (size_t col = 0; col < n; ++col) {
        size_t pivot = col;
        for (size_t row = col + 1; row < n; ++row) {
            if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col])) {
                pivot = row;
            }
        }
        if (std::abs(matrix[pivot][col]) < 1e-24L) {
            return 0;
        }
        if (pivot != col) {
            std::swap(matrix[pivot], matrix[col]);
            det = -det;
        }
        det *= matrix[col][col];
        for (size_t row = col + 1; row < n; ++row) {
            const long double factor = matrix[row][col] / matrix[col][col];
            for (size_t k = col; k < n; ++k) {
                matrix[row][k] -= factor * matrix[col][k];
            }
        }
    }
    return det;
}

long double resultant(const std::vector<long double>& first, const std::vector<long double>& second) {
    // Coefficients are low-to-high; Sylvester uses high-to-low.
    int degA = static_cast<int>(first.size()) - 1;
    int degB = static_cast<int>(second.size()) - 1;
    while (degA > 0 && std::abs(first[static_cast<size_t>(degA)]) < 1e-18L) {
        --degA;
    }
    while (degB > 0 && std::abs(second[static_cast<size_t>(degB)]) < 1e-18L) {
        --degB;
    }
    if (degA < 1 && degB < 1) {
        return (std::abs(first[0]) < 1e-18L && std::abs(second[0]) < 1e-18L) ? 0 : 1;
    }
    if (degA < 1) {
        return std::pow(first[0], degB);
    }
    if (degB < 1) {
        return std::pow(second[0], degA);
    }
    const int size = degA + degB;
    std::vector<std::vector<long double>> matrix(static_cast<size_t>(size),
                                                 std::vector<long double>(static_cast<size_t>(size), 0));
    for (int row = 0; row < degB; ++row) {
        for (int i = 0; i <= degA; ++i) {
            matrix[static_cast<size_t>(row)][static_cast<size_t>(row + i)] =
                first[static_cast<size_t>(degA - i)];
        }
    }
    for (int row = 0; row < degA; ++row) {
        for (int i = 0; i <= degB; ++i) {
            matrix[static_cast<size_t>(degB + row)][static_cast<size_t>(row + i)] =
                second[static_cast<size_t>(degB - i)];
        }
    }
    return determinant(std::move(matrix));
}

std::vector<long double> interpolateMonomial(const std::vector<long double>& samples,
                                             const std::vector<long double>& nodes) {
    const size_t n = samples.size();
    std::vector<long double> coeff(n, 0);
    for (size_t i = 0; i < n; ++i) {
        std::vector<long double> basis{1};
        long double denom = 1;
        for (size_t j = 0; j < n; ++j) {
            if (j == i) {
                continue;
            }
            denom *= nodes[i] - nodes[j];
            std::vector<long double> next(basis.size() + 1, 0);
            for (size_t k = 0; k < basis.size(); ++k) {
                next[k] -= nodes[j] * basis[k];
                next[k + 1] += basis[k];
            }
            basis.swap(next);
        }
        const long double scale = samples[i] / denom;
        for (size_t k = 0; k < basis.size(); ++k) {
            coeff[k] += scale * basis[k];
        }
    }
    return coeff;
}

std::vector<long double> monomialToBernstein(const std::vector<long double>& mono) {
    // Convert by evaluating monomials at Bernstein nodes via de Casteljau inversion is hard;
    // sample and fit is unnecessary here: isolate the monomial form by converting to Bernstein
    // through binomial inversion of the forward map. Use evaluation at i/n and solve.
    const int n = static_cast<int>(mono.size()) - 1;
    std::vector<long double> bern(mono.size());
    // Direct formula: a_k = sum_{i=0}^k C(k,i)/C(n,i) * m_i, with m_i the monomial coeff.
    for (int k = 0; k <= n; ++k) {
        long double value = 0;
        for (int i = 0; i <= k; ++i) {
            value += binomial(k, i) / binomial(n, i) * mono[static_cast<size_t>(i)];
        }
        bern[static_cast<size_t>(k)] = value;
    }
    return bern;
}

void nearestNewton(const RS_Spline& spline, const double u0, const double u1, const RS_Vector& target,
                   double& bestU, double& bestDist) {
    double u = std::clamp(bestU, u0, u1);
    for (int i = 0; i < 10; ++i) {
        LC_CurveJet jet;
        const LC_CurveEvaluationSide side = u >= u1 - 1e-15 ? LC_CurveEvaluationSide::Left
                                                            : LC_CurveEvaluationSide::Right;
        if (!spline.tryEvaluateJet(u, side, jet) || !jet.point.valid || !jet.first.valid) {
            break;
        }
        const RS_Vector delta = jet.point - target;
        const double slope = jet.first.squared();
        const double second = jet.second.valid ? delta.dotP(jet.second) : 0;
        const double denom = slope + second;
        if (!(std::abs(denom) > 1e-18)) {
            break;
        }
        const double next = std::clamp(u - delta.dotP(jet.first) / denom, u0, u1);
        if (std::abs(next - u) < 1e-14) {
            u = next;
            break;
        }
        u = next;
    }
    LC_CurveJet jet;
    if (spline.tryEvaluateJet(u, LC_CurveEvaluationSide::Interior, jet) && jet.point.valid) {
        const double dist = jet.point.distanceTo(target);
        if (dist < bestDist) {
            bestDist = dist;
            bestU = u;
        }
    }
}

bool nearestDistance(const RS_Spline& spline, const std::vector<Piece>& pieces,
                     const RS_Vector& target, double& distance) {
    double best = std::numeric_limits<double>::infinity();
    double bestU = 0;
    for (const Piece& piece : pieces) {
        for (int sample = 0; sample <= 128; ++sample) {
            const double local = sample / 128.0;
            RS_Vector point;
            if (!pointOnPiece(spline, piece, local, point)) {
                continue;
            }
            const double dist = point.distanceTo(target);
            if (dist < best) {
                best = dist;
                bestU = piece.u0 + local * (piece.u1 - piece.u0);
            }
        }
        nearestNewton(spline, piece.u0, piece.u1, target, bestU, best);
    }
    if (!std::isfinite(best)) {
        return false;
    }
    distance = best;
    return true;
}

bool pairNewton(const RS_Spline& first, const Piece& a, const RS_Spline& second, const Piece& b,
                double& sa, double& sb, RS_Vector& point) {
    sa = 0.5;
    sb = 0.5;
    for (int i = 0; i < 12; ++i) {
        const double ua = a.u0 + sa * (a.u1 - a.u0);
        const double ub = b.u0 + sb * (b.u1 - b.u0);
        LC_CurveJet ja;
        LC_CurveJet jb;
        if (!first.tryEvaluateJet(ua, LC_CurveEvaluationSide::Interior, ja)
            || !second.tryEvaluateJet(ub, LC_CurveEvaluationSide::Interior, jb)
            || !ja.point.valid || !jb.point.valid || !ja.first.valid || !jb.first.valid) {
            return false;
        }
        const RS_Vector delta = ja.point - jb.point;
        const double a11 = ja.first.squared();
        const double a12 = -ja.first.dotP(jb.first);
        const double a22 = jb.first.squared();
        const double det = a11 * a22 - a12 * a12;
        if (!(std::abs(det) > 1e-18)) {
            break;
        }
        const double r1 = -delta.dotP(ja.first);
        const double r2 = delta.dotP(jb.first);
        const double ds = (r1 * a22 - a12 * r2) / det;
        const double dt = (a11 * r2 - a12 * r1) / det;
        sa = std::clamp(sa + ds / std::max(a.u1 - a.u0, 1e-18), 0.0, 1.0);
        sb = std::clamp(sb + dt / std::max(b.u1 - b.u0, 1e-18), 0.0, 1.0);
    }
    RS_Vector pa;
    RS_Vector pb;
    if (!pointOnPiece(first, a, sa, pa) || !pointOnPiece(second, b, sb, pb)) {
        return false;
    }
    if (pa.distanceTo(pb) > 1e-7 * pointScale(pa)) {
        return false;
    }
    point = pa;
    return true;
}

void intersectPiecesSubdivision(const RS_Spline& first, const Piece& a, const RS_Spline& second,
                                const Piece& b, const int depth, RS_VectorSolutions& hits) {
    const double margin = 1e-9 * std::max(1.0, hullDiameter(a) + hullDiameter(b));
    if (!boxesOverlap(a, b, margin)) {
        return;
    }
    const double size = std::max(hullDiameter(a), hullDiameter(b));
    if (depth >= 28 || size <= 1e-6 * std::max(1.0, size + 1.0) && size <= 1e-4) {
        double sa = 0;
        double sb = 0;
        RS_Vector point;
        if (pairNewton(first, a, second, b, sa, sb, point)) {
            publish(hits, point);
        }
        return;
    }
    Piece aLeft, aRight, bLeft, bRight;
    if (hullDiameter(a) >= hullDiameter(b)) {
        splitPiece(a, aLeft, aRight);
        intersectPiecesSubdivision(first, aLeft, second, b, depth + 1, hits);
        intersectPiecesSubdivision(first, aRight, second, b, depth + 1, hits);
    } else {
        splitPiece(b, bLeft, bRight);
        intersectPiecesSubdivision(first, a, second, bLeft, depth + 1, hits);
        intersectPiecesSubdivision(first, a, second, bRight, depth + 1, hits);
    }
}

void intersectPiecesResultant(const RS_Spline& first, const Piece& a, const RS_Spline& second,
                              const Piece& b, RS_VectorSolutions& hits) {
    const auto ax = bernsteinToMonomial(componentBernstein(a, 0));
    const auto ay = bernsteinToMonomial(componentBernstein(a, 1));
    const auto bx = bernsteinToMonomial(componentBernstein(b, 0));
    const auto by = bernsteinToMonomial(componentBernstein(b, 1));
    const int degree = std::max(a.degree * b.degree, 1);
    std::vector<long double> nodes(static_cast<size_t>(degree) + 1);
    std::vector<long double> samples(nodes.size());
    long double sampleScale = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        nodes[i] = nodes.size() == 1 ? 0 : static_cast<long double>(i) / (nodes.size() - 1);
        std::vector<long double> px = bx;
        std::vector<long double> py = by;
        const long double sx = evalMonomial(ax, nodes[i]);
        const long double sy = evalMonomial(ay, nodes[i]);
        px[0] -= sx;
        py[0] -= sy;
        samples[i] = resultant(px, py);
        sampleScale = std::max(sampleScale, std::abs(samples[i]));
    }
    if (!(sampleScale > 0) || sampleScale < 1e-18L) {
        return;
    }
    for (long double& sample : samples) {
        sample /= sampleScale;
    }
    const std::vector<long double> mono = interpolateMonomial(samples, nodes);
    const std::vector<long double> bern = monomialToBernstein(mono);
    std::vector<double> roots;
    isolateRoots(bern, 0.0, 1.0, 0, std::max(coeffScale(bern), 0.0L), roots);
    for (double root : uniqueParameters(std::move(roots))) {
        root = refineRoot(bern, root);
        RS_Vector point;
        if (!pointOnPiece(first, a, root, point)) {
            continue;
        }
        double distance = 0;
        std::vector<Piece> one{b};
        if (!nearestDistance(second, one, point, distance)) {
            continue;
        }
        if (distance <= 1e-7 * pointScale(point)) {
            publish(hits, point);
        }
    }
}

bool segmentData(const LC_SplinePointsSegment& segment, RS_SplineData& data) {
    if (segment.kind == LC_SplinePointsSegment::Kind::Line) {
        data = RS_SplineData(1, false);
        data.controlPoints = {segment.start, segment.end};
        data.knotslist = {0, 0, 1, 1};
        data.weights = {1, 1};
        return true;
    }
    if (segment.kind == LC_SplinePointsSegment::Kind::Quadratic) {
        data = RS_SplineData(2, false);
        data.controlPoints = {segment.start, segment.control, segment.end};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.weights = {1, 1, 1};
        return true;
    }
    return false;
}

void intersectSpline(const RS_Spline& first, const RS_Spline& second, RS_VectorSolutions& hits) {
    std::vector<Piece> sharedA;
    std::vector<Piece> sharedB;
    RS_Vector sharedOrigin;
    RS_Vector origin;
    if (!extractPieces(first, sharedA, sharedOrigin) || !extractPieces(second, sharedB, origin)) {
        return;
    }
    const RS_Vector shift(origin.x - sharedOrigin.x, origin.y - sharedOrigin.y);
    for (Piece& piece : sharedB) {
        for (Homogeneous& control : piece.controls) {
            control.x += control.w * shift.x;
            control.y += control.w * shift.y;
        }
    }
    for (const Piece& a : sharedA) {
        for (const Piece& b : sharedB) {
            if (a.degree <= 3 && b.degree <= 3 && nonRational(a) && nonRational(b)) {
                intersectPiecesResultant(first, a, second, b, hits);
            } else {
                intersectPiecesSubdivision(first, a, second, b, 0, hits);
            }
        }
    }
}

void intersectHyperbola(const RS_Spline& spline, const std::vector<Piece>& pieces,
                        const RS_Vector& origin, const LC_Hyperbola& hyperbola,
                        RS_VectorSolutions& hits) {
    if (!hyperbola.isValid()) {
        return;
    }
    const std::vector<double> ce = hyperbola.getQuadratic().getCoefficients();
    if (ce.size() < 6) {
        return;
    }
    const long double a = ce[0];
    const long double b = ce[1];
    const long double c = ce[2];
    const long double d = ce[3];
    const long double e = ce[4];
    const long double f = ce[5];
    const long double ox = origin.x;
    const long double oy = origin.y;
    // World coefficients become a local quadratic after the piece origin shift.
    const long double localD = 2.0L * a * ox + b * oy + d;
    const long double localE = b * ox + 2.0L * c * oy + e;
    const long double localF = a * ox * ox + b * ox * oy + c * oy * oy + d * ox + e * oy + f;
    for (const Piece& piece : pieces) {
        const auto x = componentBernstein(piece, 0);
        const auto y = componentBernstein(piece, 1);
        const auto w = componentBernstein(piece, 2);
        auto bern = addBernstein(
            scaleBernstein(multiplyBernstein(x, x), a),
            scaleBernstein(multiplyBernstein(x, y), b));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(y, y), c));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(x, w), localD));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(y, w), localE));
        bern = addBernstein(bern, scaleBernstein(multiplyBernstein(w, w), localF));
        collectPolynomialHits(spline, piece, bern, hits, [&](const RS_Vector& point) {
            // The implicit equation covers both branches. The stored hyperbola
            // keeps only its finite span.
            return hyperbola.isPointOnEntity(point, 1e-7 * pointScale(point));
        });
    }
}

void intersectSplinePoints(const RS_Spline& spline, const LC_SplinePoints& points,
                           RS_VectorSolutions& hits) {
    const size_t count = points.getSegmentCount();
    for (size_t index = 0; index < count; ++index) {
        LC_SplinePointsSegment segment;
        if (!points.tryGetSegment(index, segment)) {
            continue;
        }
        RS_SplineData data;
        if (!segmentData(segment, data)) {
            continue;
        }
        RS_Spline piece(nullptr, data);
        if (!piece.validate()) {
            continue;
        }
        intersectSpline(spline, piece, hits);
    }
}

} // namespace

bool RS_Spline::usesCurveIntersection(const RS_Entity* other) const {
    if (other == nullptr || other == this || !validate()) {
        return false;
    }
    switch (other->rtti()) {
    case RS2::EntityLine:
    case RS2::EntityCircle:
        return true;
    case RS2::EntityConstructionLine: {
        const auto* line = static_cast<const RS_ConstructionLine*>(other);
        const RS_Vector delta = line->getPoint2() - line->getPoint1();
        return delta.valid && delta.squared() > 0;
    }
    case RS2::EntityPolyline:
        return static_cast<const RS_EntityContainer*>(other)->count() > 0;
    case RS2::EntityArc:
        return static_cast<const RS_Arc*>(other)->getRadius() > 0;
    case RS2::EntityEllipse:
        return true;
    case RS2::EntitySpline:
        return static_cast<const RS_Spline*>(other)->validate();
    case RS2::EntitySplinePoints:
        return static_cast<const LC_SplinePoints*>(other)->getSegmentCount() > 0;
    case RS2::EntityParabola:
        return static_cast<const LC_Parabola*>(other)->getSegmentCount() > 0;
    case RS2::EntityHyperbola:
        return static_cast<const LC_Hyperbola*>(other)->isValid();
    default:
        return false;
    }
}

RS_VectorSolutions RS_Spline::getIntersection(const RS_Entity* other) const {
    RS_VectorSolutions hits;
    if (other == nullptr || other == this) {
        return hits;
    }
    std::vector<Piece> pieces;
    RS_Vector origin;
    if (!extractPieces(*this, pieces, origin)) {
        return hits;
    }
    switch (other->rtti()) {
    case RS2::EntityLine:
        intersectLine(*this, pieces, origin, *static_cast<const RS_Line*>(other), hits);
        break;
    case RS2::EntityConstructionLine:
        intersectConstructionLine(*this, pieces, origin, *static_cast<const RS_ConstructionLine*>(other), hits);
        break;
    case RS2::EntityCircle:
        intersectCircle(*this, pieces, origin, *static_cast<const RS_Circle*>(other), hits);
        break;
    case RS2::EntityArc:
        intersectArc(*this, pieces, origin, *static_cast<const RS_Arc*>(other), hits);
        break;
    case RS2::EntityEllipse:
        intersectEllipse(*this, pieces, origin, *static_cast<const RS_Ellipse*>(other), hits);
        break;
    case RS2::EntitySpline:
        intersectSpline(*this, *static_cast<const RS_Spline*>(other), hits);
        break;
    case RS2::EntitySplinePoints:
        intersectSplinePoints(*this, *static_cast<const LC_SplinePoints*>(other), hits);
        break;
    case RS2::EntityParabola:
        // A parabola is stored as the same quadratic spline-points segment.
        intersectSplinePoints(*this, *static_cast<const LC_Parabola*>(other), hits);
        break;
    case RS2::EntityHyperbola:
        intersectHyperbola(*this, pieces, origin, *static_cast<const LC_Hyperbola*>(other), hits);
        break;
    case RS2::EntityPolyline: {
        const auto* polyline = static_cast<const RS_EntityContainer*>(other);
        for (const RS_Entity* child : *polyline) {
            if (child == nullptr) {
                continue;
            }
            for (const RS_Vector& hit : getIntersection(child)) {
                publish(hits, hit);
            }
        }
        break;
    }
    default:
        break;
    }
    return hits;
}

bool RS_Spline::doIsPointOnEntity(const RS_Vector& coord, const double tolerance) const {
    if (!coord.valid) {
        return false;
    }
    std::vector<Piece> pieces;
    RS_Vector origin;
    if (!extractPieces(*this, pieces, origin)) {
        return RS_EntityContainer::doGetDistanceToPoint(coord, nullptr, RS2::ResolveNone, RS_MAXDOUBLE)
            <= std::abs(tolerance);
    }
    double distance = 0;
    if (!nearestDistance(*this, pieces, coord, distance)) {
        return false;
    }
    return distance <= std::abs(tolerance);
}
