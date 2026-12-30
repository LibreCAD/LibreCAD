/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_Spline as a parametric curve for the offset engine: domain, breaks, jets, jet bounds,
// strokes and the fit-tangent check.

#include "rs_spline.h"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <optional>
#include <type_traits>
#include <utility>
#include <boost/multiprecision/cpp_int.hpp>
#include "lc_splinedetail.h"

using namespace LC_SplineDetail;

namespace {

constexpr size_t g_maxDegree = RS_Spline::MaxSupportedDegree;

// For a degree-p rational spline, the squared cusp polynomial has degree
// 12p-6. Keep the certificate available through the supported degree bound.
constexpr size_t g_maxRationalCuspPolynomialDegree = 12 * g_maxDegree - 6;

/**
 * Whether the degree, control points, weights and knot vector have the sizes a
 * curve needs. Values are checked separately, where they are used.
 */
bool hasEvaluableLayout(const RS_SplineData &d) {
  const size_t p = d.degree;
  const size_t ncp = d.controlPoints.size();
  return p >= 1 && p <= g_maxDegree && ncp >= p + 1 &&
         d.knotslist.size() == ncp + p + 1 && d.weights.size() == ncp;
}

/**
 * The non-zero B-spline basis functions of degree p on knot span s, and their
 * first three derivatives, at t (Piegl & Tiller, The NURBS Book, A2.3).
 * ders[k][j] is the k-th derivative of N_{s-p+j,p}(t).
 *
 * The knot differences are kept in the lower triangle of ndu, because the
 * derivative recurrence divides by them. On a span with U[s] < U[s+1] every one
 * of them spans that interval and so is positive.
 *
 * @return false if a knot difference is not positive or a value is not finite.
 */
bool dersBasisFunctions(const size_t s, const double t, const size_t p,
                        const std::vector<double> &U, double ders[4][g_maxDegree + 1]) {
  double ndu[g_maxDegree + 1][g_maxDegree + 1] = {};
  double left[g_maxDegree + 1] = {};
  double right[g_maxDegree + 1] = {};
  ndu[0][0] = 1.0;
  for (size_t j = 1; j <= p; ++j) {
    left[j] = t - U[s + 1 - j];
    right[j] = U[s + j] - t;
    double saved = 0.0;
    for (size_t r = 0; r < j; ++r) {
      ndu[j][r] = right[r + 1] + left[j - r];
      if (!(ndu[j][r] > 0.0)) {
        return false;
      }
      const double temp = ndu[r][j - 1] / ndu[j][r];
      ndu[r][j] = saved + (right[r + 1] * temp);
      saved = left[j - r] * temp;
    }
    ndu[j][j] = saved;
  }

  for (size_t j = 0; j <= p; ++j) {
    ders[0][j] = ndu[j][p];
    ders[1][j] = 0.0;
    ders[2][j] = 0.0;
    ders[3][j] = 0.0;
  }

  // derivatives above the degree vanish
  const int nd = static_cast<int>(std::min<size_t>(3, p));
  const int ip = static_cast<int>(p);
  double a[3][g_maxDegree + 1] = {};
  for (int r = 0; r <= ip; ++r) {
    int s1 = 0;
    int s2 = 1;
    a[0][0] = 1.0;
    for (int k = 1; k <= nd; ++k) {
      double d = 0.0;
      const int rk = r - k;
      const int pk = ip - k;
      if (r >= k) {
        a[s2][0] = a[s1][0] / ndu[pk + 1][rk];
        d = a[s2][0] * ndu[rk][pk];
      }
      const int j1 = (rk >= -1) ? 1 : -rk;
      const int j2 = (r - 1 <= pk) ? k - 1 : ip - r;
      for (int j = j1; j <= j2; ++j) {
        a[s2][j] = (a[s1][j] - a[s1][j - 1]) / ndu[pk + 1][rk + j];
        d += a[s2][j] * ndu[rk + j][pk];
      }
      if (r <= pk) {
        a[s2][k] = -a[s1][k - 1] / ndu[pk + 1][r];
        d += a[s2][k] * ndu[r][pk];
      }
      ders[k][r] = d;
      std::swap(s1, s2);
    }
  }

  double factor = static_cast<double>(p);
  for (int k = 1; k <= nd; ++k) {
    for (size_t j = 0; j <= p; ++j) {
      ders[k][j] *= factor;
    }
    factor *= static_cast<double>(ip - k);
  }

  for (int k = 0; k <= 3; ++k) {
    for (size_t j = 0; j <= p; ++j) {
      if (!std::isfinite(ders[k][j])) {
        return false;
      }
    }
  }
  return true;
}

bool isFinite(const RS_Vector &v) {
  return v.valid && std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/** A homogeneous point (w x, w y, w) as intervals. */
struct HomogeneousBox {
  LC_Interval x;
  LC_Interval y;
  LC_Interval w;
};

HomogeneousBox combine(const LC_Interval &alpha, const HomogeneousBox &a, const HomogeneousBox &b) {
  const LC_Interval beta = LC_Interval::point(1.0) - alpha;
  return {beta * a.x + alpha * b.x, beta * a.y + alpha * b.y, beta * a.w + alpha * b.w};
}

HomogeneousBox difference(const HomogeneousBox &a, const HomogeneousBox &b) {
  return {a.x - b.x, a.y - b.y, a.w - b.w};
}

HomogeneousBox scaled(const LC_Interval &factor, const HomogeneousBox &a) {
  return {factor * a.x, factor * a.y, factor * a.w};
}

/**
 * The blossom f(u[0], ..., u[q-1]) of a homogeneous B-spline segment of degree
 * q on knot span s, from its q + 1 control points there, pts[0 .. q] (control
 * points s - q .. s), by de Boor's algorithm with a different parameter at each
 * level; knot(k) is the spline's knot k. With a repeated (q - m) times and b
 * repeated m times it is Bezier control point m of the segment restricted to
 * [a, b]. pts is overwritten.
 */
template <typename Knot>
HomogeneousBox blossom(HomogeneousBox *pts, const size_t q, const size_t s, const double *u, const Knot &knot) {
  for (size_t r = 1; r <= q; ++r) {
    for (size_t j = q; j >= r; --j) {
      const LC_Interval lo = LC_Interval::point(knot(s - q + j));
      const LC_Interval hi = LC_Interval::point(knot(s + 1 + j - r));
      const LC_Interval alpha = (LC_Interval::point(u[r - 1]) - lo) / (hi - lo);
      pts[j] = combine(alpha, pts[j - 1], pts[j]);
    }
  }
  return pts[q];
}

/** The hull of values[0 .. count-1]. */
LC_Interval hullOf(const LC_Interval *values, const size_t count) {
  LC_Interval result = values[0];
  for (size_t i = 1; i < count; ++i) {
    result = LC_Interval::hull(result, values[i]);
  }
  return result;
}

/**
 * The Bezier net over [a, b], net[0 .. q], of a homogeneous B-spline segment of
 * degree q on knot span s with control points pts[0 .. q].
 */
template <typename Knot>
void segmentNet(const HomogeneousBox *pts, const size_t q, const size_t s, const double a, const double b,
                const Knot &knot, HomogeneousBox *net) {
  for (size_t m = 0; m <= q; ++m) {
    double u[g_maxDegree];
    for (size_t k = 0; k < q; ++k) {
      u[k] = (k < q - m) ? a : b;
    }
    HomogeneousBox work[g_maxDegree + 1];
    std::copy(pts, pts + q + 1, work);
    net[m] = blossom(work, q, s, u, knot);
  }
}

/** The hull of a Bezier net: it contains every value the segment takes (convex hull property). */
HomogeneousBox hullOfNet(const HomogeneousBox *net, const size_t q) {
  LC_Interval xs[g_maxDegree + 1];
  LC_Interval ys[g_maxDegree + 1];
  LC_Interval ws[g_maxDegree + 1];
  for (size_t m = 0; m <= q; ++m) {
    xs[m] = net[m].x;
    ys[m] = net[m].y;
    ws[m] = net[m].w;
  }
  return {hullOf(xs, q + 1), hullOf(ys, q + 1), hullOf(ws, q + 1)};
}

double binomial(const size_t n, const size_t k) {
  double c = 1.0;
  for (size_t i = 1; i <= k; ++i) {
    c = c * static_cast<double>(n + 1 - i) / static_cast<double>(i); // exact for the small n here
  }
  return c;
}

/**
 * The hull of the Bezier coefficients over a box of the product of two
 * polynomials given by their nets there, f[0 .. n] and g[0 .. m]:
 * B_i^n B_j^m = C(n, i) C(m, j) / C(n + m, i + j) B_(i+j)^(n+m).
 * @p product(i, j) is the product of f[i] and g[j].
 */
template <typename Product>
void productNet(const size_t n, const size_t m, const Product &product,
                LC_Interval *coefficients) {
  for (size_t k = 0; k <= n + m; ++k) {
    LC_Interval sum = LC_Interval::point(0.0);
    for (size_t i = (k > m) ? k - m : 0; i <= std::min(k, n); ++i) {
      const LC_Interval weight =
          LC_Interval::point(binomial(n, i)) * LC_Interval::point(binomial(m, k - i)) /
          LC_Interval::point(binomial(n + m, k));
      sum = sum + weight * product(i, k - i);
    }
    coefficients[k] = sum;
  }
}

template <typename Product>
LC_Interval productHull(const size_t n, const size_t m, const Product &product) {
  LC_Interval coefficients[4 * g_maxDegree + 1];
  productNet(n, m, product, coefficients);
  return hullOf(coefficients, n + m + 1);
}

} // namespace

RS_Vector RS_Spline::getPointAt(const double t) const {
  return evaluateWithDerivs(t).pos;
}

bool RS_Spline::getParameterDomain(double &t0, double &t1) const {
  if (!hasEvaluableLayout(m_data)) {
    return false;
  }
  const auto &U = m_data.knotslist;
  const double lo = U[m_data.degree];
  const double hi = U[m_data.controlPoints.size()];
  if (!std::isfinite(lo) || !std::isfinite(hi) || !(lo < hi)) {
    return false;
  }
  t0 = lo;
  t1 = hi;
  return true;
}

std::vector<double> RS_Spline::getBreakParameters() const {
  double t0 = 0.0;
  double t1 = 0.0;
  if (!getParameterDomain(t0, t1)) {
    return {};
  }
  const auto &U = m_data.knotslist;
  std::vector<double> breaks{t0};
  for (size_t i = m_data.degree + 1; i < m_data.controlPoints.size(); ++i) {
    const double u = U[i];
    if (!std::isfinite(u) || u < breaks.back()) {
      return {}; // decreasing knots: not a curve
    }
    if (u > breaks.back() && u < t1) {
      breaks.push_back(u);
    }
  }
  breaks.push_back(t1);
  return breaks;
}

bool RS_Spline::tryBoundJet(const double a, const double b, LC_CurveJetBounds &bounds,
                            const bool products) const {
  return tryBoundJetImpl(a, b, bounds, products, false, 0.0);
}

bool RS_Spline::tryBoundJetForCusp(const double a, const double b, LC_CurveJetBounds &bounds,
                                  const double signedDistance) const {
  return tryBoundJetImpl(a, b, bounds, true, true, signedDistance);
}

bool RS_Spline::tryBoundJetImpl(const double a, const double b, LC_CurveJetBounds &bounds,
                                const bool products, const bool cuspPolynomial,
                                const double signedDistance) const {
  bounds = LC_CurveJetBounds{};
  double t0 = 0.0;
  double t1 = 0.0;
  if (!std::isfinite(a) || !std::isfinite(b) || !(a < b) || !getParameterDomain(t0, t1) ||
      a < t0 || b > t1) {
    return false;
  }
  const auto &U = m_data.knotslist;
  const size_t p = m_data.degree;
  const size_t ncp = m_data.controlPoints.size();
  const auto domainBegin = U.begin() + static_cast<std::ptrdiff_t>(p);
  const auto domainEnd = U.begin() + static_cast<std::ptrdiff_t>(ncp + 1);
  const std::ptrdiff_t index = std::distance(U.begin(), std::upper_bound(domainBegin, domainEnd, a)) - 1;
  if (index < static_cast<std::ptrdiff_t>(p) || index > static_cast<std::ptrdiff_t>(ncp) - 1) {
    return false;
  }
  const auto span = static_cast<size_t>(index);
  if (b > U[span + 1]) {
    return false; // the box crosses a knot
  }
  bool equalWeights = true;
  double weightScale = 0.0;
  for (size_t i = span + 1 - p; i < span + p; ++i) {
    if (!(U[i] <= U[i + 1]) || !std::isfinite(U[i]) || !std::isfinite(U[i + 1])) {
      return false;
    }
  }
  for (size_t i = span - p; i <= span; ++i) {
    const double w = m_data.weights[i];
    if (!std::isfinite(w) || !(w > 0.0) || !isFinite(m_data.controlPoints[i])) {
      return false;
    }
    equalWeights = equalWeights && w == m_data.weights[span - p];
    weightScale = std::max(weightScale, w);
  }
  // Homogeneous coordinates and their derivatives are unchanged by a common
  // positive weight scale. Keeping the largest active weight near one reduces
  // interval-rounding growth in products such as A'W - AW', especially for
  // conditioned rational splines. Retain the original scale if normalization
  // would erase a positive input weight in double precision.
  bool normalizeWeights = std::isfinite(weightScale) && weightScale > 0.0;
  if (normalizeWeights) {
    for (size_t i = span - p; i <= span; ++i) {
      normalizeWeights = normalizeWeights && m_data.weights[i] / weightScale > 0.0;
    }
  }

  // The homogeneous control points of the span, and those of its first and
  // second derivative splines. Bounding a derivative from its own control
  // points, differences of the curve's, keeps a small box from dividing
  // rounding in nearly equal Bezier points by its width.
  // Relative to the span's first control point, so that the rational quotient
  // bounds scale with the span's size rather than with its coordinates.
  const RS_Vector origin = m_data.controlPoints[span - p];
  HomogeneousBox h[g_maxDegree + 1];
  for (size_t j = 0; j <= p; ++j) {
    const size_t i = span - p + j;
    const LC_Interval inputWeight = LC_Interval::point(m_data.weights[i]);
    const LC_Interval w = normalizeWeights
                              ? inputWeight / LC_Interval::point(weightScale)
                              : inputWeight;
    h[j] = {(LC_Interval::point(m_data.controlPoints[i].x) - LC_Interval::point(origin.x)) * w,
            (LC_Interval::point(m_data.controlPoints[i].y) - LC_Interval::point(origin.y)) * w, w};
  }
  HomogeneousBox h1[g_maxDegree];
  for (size_t j = 0; j < p; ++j) {
    const LC_Interval gap = LC_Interval::point(U[span + j + 1]) - LC_Interval::point(U[span - p + j + 1]);
    h1[j] = scaled(LC_Interval::point(static_cast<double>(p)) / gap, difference(h[j + 1], h[j]));
  }
  HomogeneousBox h2[g_maxDegree];
  for (size_t j = 0; j + 1 < p; ++j) {
    const LC_Interval gap = LC_Interval::point(U[span + j + 1]) - LC_Interval::point(U[span - p + j + 2]);
    h2[j] = scaled(LC_Interval::point(static_cast<double>(p - 1)) / gap, difference(h1[j + 1], h1[j]));
  }
  HomogeneousBox h3[g_maxDegree];
  for (size_t j = 0; j + 2 < p; ++j) {
    const LC_Interval gap = LC_Interval::point(U[span + j + 1]) -
                            LC_Interval::point(U[span - p + j + 3]);
    h3[j] = scaled(LC_Interval::point(static_cast<double>(p - 2)) / gap,
                   difference(h2[j + 1], h2[j]));
  }
  // a derivative spline's knots are the curve's without the first (and last)
  HomogeneousBox valueNet[g_maxDegree + 1];
  HomogeneousBox firstNet[g_maxDegree];
  HomogeneousBox secondNet[g_maxDegree];
  HomogeneousBox thirdNet[g_maxDegree + 1];
  segmentNet(h, p, span, a, b, [&U](const size_t k) { return U[k]; }, valueNet);
  segmentNet(h1, p - 1, span - 1, a, b, [&U](const size_t k) { return U[k + 1]; }, firstNet);
  const HomogeneousBox zero{LC_Interval::point(0.0), LC_Interval::point(0.0), LC_Interval::point(0.0)};
  if (p < 2) {
    secondNet[0] = zero;
  } else {
    segmentNet(h2, p - 2, span - 2, a, b, [&U](const size_t k) { return U[k + 2]; }, secondNet);
  }
  if (p < 3) {
    thirdNet[0] = zero;
  } else {
    segmentNet(h3, p - 3, span - 3, a, b,
               [&U](const size_t k) { return U[k + 3]; }, thirdNet);
  }
  const HomogeneousBox value = hullOfNet(valueNet, p);
  const HomogeneousBox first = hullOfNet(firstNet, p - 1);
  const HomogeneousBox second = hullOfNet(secondNet, (p < 2) ? 0 : p - 2);
  const HomogeneousBox third = hullOfNet(thirdNet, (p < 3) ? 0 : p - 3);
  const LC_Interval &ax = value.x;
  const LC_Interval &ay = value.y;
  const LC_Interval &ax1 = first.x;
  const LC_Interval &ay1 = first.y;
  const LC_Interval &ax2 = second.x;
  const LC_Interval &ay2 = second.y;
  const LC_Interval &ax3 = third.x;
  const LC_Interval &ay3 = third.y;

  LC_CurveJetBounds result;
  if (equalWeights) {
    // a polynomial curve: C = A / w with constant w
    const LC_Interval inputWeight = LC_Interval::point(m_data.weights[span - p]);
    const LC_Interval w = normalizeWeights
                              ? inputWeight / LC_Interval::point(weightScale)
                              : inputWeight;
    result.x = ax / w;
    result.y = ay / w;
    result.dx = ax1 / w;
    result.dy = ay1 / w;
    result.ddx = ax2 / w;
    result.ddy = ay2 / w;
    result.dddx = ax3 / w;
    result.dddy = ay3 / w;
    if (products) {
      // |C'|^2 and C' x C'' from the products of the derivatives' nets, which
      // cancel only by rounding where C' and C'' are parallel
      const LC_Interval w2 = w * w;
      const size_t q2 = (p < 2) ? 0 : p - 2;
      result.speedSquaredProduct = productHull(p - 1, p - 1, [&](const size_t i, const size_t j) {
        return (firstNet[i].x * firstNet[j].x + firstNet[i].y * firstNet[j].y) / w2;
      });
      result.crossProduct = productHull(p - 1, q2, [&](const size_t i, const size_t j) {
        return (firstNet[i].x * secondNet[j].y - firstNet[i].y * secondNet[j].x) / w2;
      });
    }
  } else {
    const LC_Interval &w = value.w;
    const LC_Interval &w1 = first.w;
    const LC_Interval &w2 = second.w;
    const LC_Interval &w3 = third.w;
    if (!w.isPositive()) {
      return false;
    }
    // C = A/W, C' = (A' - W'C)/W, C'' = (A'' - 2W'C' - W''C)/W
    const LC_Interval two = LC_Interval::point(2.0);
    result.x = ax / w;
    result.y = ay / w;
    result.dx = (ax1 - w1 * result.x) / w;
    result.dy = (ay1 - w1 * result.y) / w;
    result.ddx = (ax2 - two * w1 * result.dx - w2 * result.x) / w;
    result.ddy = (ay2 - two * w1 * result.dy - w2 * result.y) / w;
    const LC_Interval three = LC_Interval::point(3.0);
    result.dddx = (ax3 - three * w1 * result.ddx -
                   three * w2 * result.dx - w3 * result.x) / w;
    result.dddy = (ay3 - three * w1 * result.ddy -
                   three * w2 * result.dy - w3 * result.y) / w;
    if (products) {
      // The rational derivative is (A'W - AW') / W^2. Bound its squared
      // magnitude from that polynomial's own Bernstein coefficients; the
      // component quotient intervals can be needlessly broad near a slow
      // but regular tangent.
      const size_t numeratorDegree = 2 * p - 1;
      LC_Interval nx[2 * g_maxDegree + 1];
      LC_Interval ny[2 * g_maxDegree + 1];
      productNet(p - 1, p, [&](const size_t i, const size_t j) {
        return firstNet[i].x * valueNet[j].w - valueNet[j].x * firstNet[i].w;
      }, nx);
      productNet(p - 1, p, [&](const size_t i, const size_t j) {
        return firstNet[i].y * valueNet[j].w - valueNet[j].y * firstNet[i].w;
      }, ny);
      const LC_Interval speedNumerator = productHull(
          numeratorDegree, numeratorDegree, [&](const size_t i, const size_t j) {
            return nx[i] * nx[j] + ny[i] * ny[j];
          });
      const LC_Interval w2 = sqr(w);
      result.speedSquaredProduct = speedNumerator / sqr(w2);
      if (p < 2) {
        result.crossProduct = LC_Interval::point(0.0);
      } else {
        const size_t derivativeDegree = 2 * p - 2;
        LC_Interval mx[2 * g_maxDegree + 1];
        LC_Interval my[2 * g_maxDegree + 1];
        productNet(p - 2, p, [&](const size_t i, const size_t j) {
          return secondNet[i].x * valueNet[j].w - valueNet[j].x * secondNet[i].w;
        }, mx);
        productNet(p - 2, p, [&](const size_t i, const size_t j) {
          return secondNet[i].y * valueNet[j].w - valueNet[j].y * secondNet[i].w;
        }, my);
        const LC_Interval crossNumerator = productHull(
            numeratorDegree, derivativeDegree, [&](const size_t i, const size_t j) {
              return nx[i] * my[j] - ny[i] * mx[j];
            });
        result.crossProduct = crossNumerator / sqr(w2);

        // If g = |C'|^3 - d(C' x C''), every root also zeros
        // P = q^3 - d^2 W^4 r^2, for q=N.N and r=N x N'. Keep the
        // Bernstein coefficient nets so callers may prove only that P has no
        // root on a box. Squaring can add roots, so it cannot certify a cusp.
        constexpr size_t maxPolynomialDegree = g_maxRationalCuspPolynomialDegree;
        const size_t qDegree = 2 * numeratorDegree;
        const size_t polynomialDegree = 3 * qDegree;
        if (cuspPolynomial && std::isfinite(signedDistance) &&
            polynomialDegree <= maxPolynomialDegree && speedNumerator.hi() > 0.0) {
          LC_Interval speedCoefficients[4 * g_maxDegree + 1];
          productNet(numeratorDegree, numeratorDegree, [&](const size_t i, const size_t j) {
            return nx[i] * nx[j] + ny[i] * ny[j];
          }, speedCoefficients);
          LC_Interval qSquared[maxPolynomialDegree + 1];
          LC_Interval qCubed[maxPolynomialDegree + 1];
          LC_Interval weightSquared[2 * g_maxDegree + 1];
          LC_Interval weightFourth[4 * g_maxDegree + 1];
          LC_Interval crossCoefficients[4 * g_maxDegree + 1];
          LC_Interval crossSquared[maxPolynomialDegree + 1];
          LC_Interval distanceSquaredTerm[maxPolynomialDegree + 1];
          const size_t qSquaredDegree = 2 * qDegree;
          const size_t weightSquaredDegree = 2 * p;
          const size_t weightFourthDegree = 2 * weightSquaredDegree;
          const size_t crossDegree = numeratorDegree + derivativeDegree;
          const size_t crossSquaredDegree = 2 * crossDegree;
          productNet(qDegree, qDegree, [&](const size_t i, const size_t j) {
            return speedCoefficients[i] * speedCoefficients[j];
          }, qSquared);
          productNet(qSquaredDegree, qDegree, [&](const size_t i, const size_t j) {
            return qSquared[i] * speedCoefficients[j];
          }, qCubed);
          productNet(p, p, [&](const size_t i, const size_t j) {
            return valueNet[i].w * valueNet[j].w;
          }, weightSquared);
          productNet(weightSquaredDegree, weightSquaredDegree,
                     [&](const size_t i, const size_t j) {
                       return weightSquared[i] * weightSquared[j];
                     }, weightFourth);
          productNet(numeratorDegree, derivativeDegree, [&](const size_t i, const size_t j) {
            return nx[i] * my[j] - ny[i] * mx[j];
          }, crossCoefficients);
          productNet(crossDegree, crossDegree, [&](const size_t i, const size_t j) {
            return crossCoefficients[i] * crossCoefficients[j];
          }, crossSquared);
          productNet(weightFourthDegree, crossSquaredDegree,
                     [&](const size_t i, const size_t j) {
                       return weightFourth[i] * crossSquared[j];
                     }, distanceSquaredTerm);
          const LC_Interval distance = LC_Interval::point(signedDistance);
          const LC_Interval distanceSquared = distance * distance;
          bool allPositive = true;
          bool allNegative = true;
          bool allStrict = true;
          int previousSign = 0;
          int signVariations = 0;
          constexpr int impossibleVariation = -1000000;
          int noNonzeroCoefficients = 0;
          int negativeEnding = impossibleVariation;
          int positiveEnding = impossibleVariation;
          LC_Interval polynomialRange;
          const size_t distanceTermDegree = weightFourthDegree + crossSquaredDegree;
          if (distanceTermDegree == polynomialDegree) {
            for (size_t i = 0; i <= polynomialDegree; ++i) {
              const LC_Interval coefficient = qCubed[i] - distanceSquared * distanceSquaredTerm[i];
              polynomialRange = i == 0 ? coefficient
                                        : LC_Interval::hull(polynomialRange, coefficient);
              if (!coefficient.isPositive()) allPositive = false;
              if (!coefficient.isNegative()) allNegative = false;
              const int sign = coefficient.isPositive() ? 1 : coefficient.isNegative() ? -1 : 0;
              if (sign == 0) {
                allStrict = false;
              } else {
                if (previousSign != 0 && sign != previousSign) ++signVariations;
                previousSign = sign;
              }
              const int oldEmpty = noNonzeroCoefficients;
              const int oldNegative = negativeEnding;
              const int oldPositive = positiveEnding;
              const bool canBeZero = coefficient.lo() <= 0.0 && coefficient.hi() >= 0.0;
              noNonzeroCoefficients = canBeZero ? oldEmpty : impossibleVariation;
              negativeEnding = canBeZero ? oldNegative : impossibleVariation;
              positiveEnding = canBeZero ? oldPositive : impossibleVariation;
              if (coefficient.lo() < 0.0) {
                negativeEnding = std::max(
                    negativeEnding,
                    std::max({oldEmpty, oldNegative,
                              oldPositive == impossibleVariation
                                  ? impossibleVariation
                                  : oldPositive + 1}));
              }
              if (coefficient.hi() > 0.0) {
                positiveEnding = std::max(
                    positiveEnding,
                    std::max({oldEmpty, oldPositive,
                              oldNegative == impossibleVariation
                                  ? impossibleVariation
                                  : oldNegative + 1}));
              }
            }
            if (allStrict) result.rationalCuspRootVariationUpperBound = signVariations;
            result.rationalCuspIntervalVariationUpperBound =
                std::max({noNonzeroCoefficients, negativeEnding, positiveEnding});
            result.rationalCuspNoRootCertified = allPositive || allNegative;

            // P = q^3 - d^2 W^4 r^2 factors as
            // (q^(3/2) - d W^2 r)(q^(3/2) + d W^2 r). The first factor,
            // divided by W^6, is the offset-factor numerator. Use this
            // Bernstein enclosure only when the conjugate denominator is
            // provably positive; otherwise retain the ordinary interval bound.
            const LC_Interval conjugate =
                speedNumerator * sqrt(speedNumerator) +
                distance * crossNumerator * sqr(w);
            const LC_Interval weight2 = sqr(w);
            const LC_Interval weight6 = sqr(weight2) * weight2;
            const LC_Interval denominator = weight6 * conjugate;
            if (polynomialRange.isValid() && denominator.isPositive()) {
              result.rationalCuspFactorNumerator = polynomialRange / denominator;
              result.rationalCuspBoundDistance = signedDistance;
            }
          }
        }

        if (p >= 2 && speedNumerator.hi() > 0.0) {
          // N = A'W - AW', N' = A''W - AW'', and
          // N'' = A'''W + A''W' - A'W'' - AW'''. With C' = N/W^2,
          // g' has the sign of W^6 g' = 3 sqrt(N.N)(N.N')
          // - 6(W'/W)(N.N)^(3/2) - d W^2 cross(N,N'')
          // + 4 d W W' cross(N,N'), where g = |C'|^3 - d(C' x C'').
          const size_t secondNumeratorDegree = 2 * p - 3;
          LC_Interval n2x[4 * g_maxDegree + 1];
          LC_Interval n2y[4 * g_maxDegree + 1];
          LC_Interval n2aX[4 * g_maxDegree + 1];
          LC_Interval n2aY[4 * g_maxDegree + 1];
          LC_Interval n2bX[4 * g_maxDegree + 1];
          LC_Interval n2bY[4 * g_maxDegree + 1];
          LC_Interval n2cX[4 * g_maxDegree + 1];
          LC_Interval n2cY[4 * g_maxDegree + 1];
          LC_Interval n2dX[4 * g_maxDegree + 1];
          LC_Interval n2dY[4 * g_maxDegree + 1];
          for (size_t i = 0; i <= secondNumeratorDegree; ++i) {
            n2aX[i] = n2aY[i] = n2dX[i] = n2dY[i] = LC_Interval::point(0.0);
          }
          if (p >= 3) {
            productNet(p - 3, p, [&](const size_t j, const size_t k) {
              return thirdNet[j].x * valueNet[k].w;
            }, n2aX);
            productNet(p - 3, p, [&](const size_t j, const size_t k) {
              return thirdNet[j].y * valueNet[k].w;
            }, n2aY);
            productNet(p, p - 3, [&](const size_t j, const size_t k) {
              return valueNet[j].x * thirdNet[k].w;
            }, n2dX);
            productNet(p, p - 3, [&](const size_t j, const size_t k) {
              return valueNet[j].y * thirdNet[k].w;
            }, n2dY);
          }
          productNet(p - 2, p - 1, [&](const size_t j, const size_t k) {
            return secondNet[j].x * firstNet[k].w;
          }, n2bX);
          productNet(p - 2, p - 1, [&](const size_t j, const size_t k) {
            return secondNet[j].y * firstNet[k].w;
          }, n2bY);
          productNet(p - 1, p - 2, [&](const size_t j, const size_t k) {
            return firstNet[j].x * secondNet[k].w;
          }, n2cX);
          productNet(p - 1, p - 2, [&](const size_t j, const size_t k) {
            return firstNet[j].y * secondNet[k].w;
          }, n2cY);
          for (size_t i = 0; i <= secondNumeratorDegree; ++i) {
            n2x[i] = n2aX[i] + n2bX[i] - n2cX[i] - n2dX[i];
            n2y[i] = n2aY[i] + n2bY[i] - n2cY[i] - n2dY[i];
          }
          const LC_Interval dotNumerator = productHull(
              numeratorDegree, derivativeDegree, [&](const size_t i, const size_t j) {
                return nx[i] * mx[j] + ny[i] * my[j];
              });
          const LC_Interval crossDerivativeNumerator = productHull(
              numeratorDegree, secondNumeratorDegree, [&](const size_t i, const size_t j) {
                return nx[i] * n2y[j] - ny[i] * n2x[j];
              });
          const LC_Interval nonnegativeSpeedNumerator =
              LC_Interval::hull(std::max(0.0, speedNumerator.lo()), speedNumerator.hi());
          const LC_Interval sqrtSpeedNumerator = sqrt(nonnegativeSpeedNumerator);
          result.rationalFactorDerivativeBase =
              LC_Interval::point(3.0) * sqrtSpeedNumerator * dotNumerator -
              LC_Interval::point(6.0) * (w1 / w) * nonnegativeSpeedNumerator * sqrtSpeedNumerator;
          result.rationalFactorDerivativeDistanceTerm =
              sqr(w) * crossDerivativeNumerator -
              LC_Interval::point(4.0) * w * w1 * crossNumerator;
        }
      }
    }
  }
  result.x = result.x + LC_Interval::point(origin.x);
  result.y = result.y + LC_Interval::point(origin.y);
  if (!result.isValid()) {
    return false;
  }
  bounds = result;
  return true;
}

bool RS_Spline::tryStroke(const double tolerance, const size_t maxVertices,
                          std::vector<std::vector<RS_Vector>> &components) const {
  components.clear();
  const std::vector<double> breaks = getBreakParameters();
  if (breaks.size() < 2 || !std::isfinite(tolerance) || tolerance <= 0.0 || maxVertices < 2) {
    return false;
  }
  const auto fail = [&components] {
    components.clear();
    return false;
  };
  size_t vertexCount = 0;
  const auto append = [&](const double t, const LC_CurveEvaluationSide side) {
    LC_CurveJet jet;
    if (vertexCount >= maxVertices || !tryEvaluateJet(t, side, jet)) {
      return false;
    }
    if (components.empty()) {
      components.emplace_back();
    }
    components.back().push_back(jet.point);
    ++vertexCount;
    return true;
  };
  if (!append(breaks.front(), LC_CurveEvaluationSide::Right)) {
    return fail();
  }
  const std::vector<size_t> multiplicity = breakMultiplicities(m_data.knotslist, breaks);
  // A knot may break the curve: put its right limit in a new component when
  // it differs from the previous span's left limit. Never spend approximation
  // tolerance by connecting the two sides with a synthetic chord.
  std::vector<std::pair<double, double>> pending;
  for (size_t i = 1; i < breaks.size(); ++i) {
    if (i > 1) {
      LC_CurveJet start;
      if (!tryEvaluateJet(breaks[i - 1], LC_CurveEvaluationSide::Right, start)) {
        return fail();
      }
      bool distinctLimits = false;
      if (multiplicity[i - 1] > m_data.degree + 1 ||
          (multiplicity[i - 1] == m_data.degree + 1 &&
           !fullKnotHasGap(m_data, breaks[i - 1], distinctLimits))) {
        return fail();
      }
      if (distinctLimits || start.point != components.back().back()) {
        components.emplace_back();
        if (!append(breaks[i - 1], LC_CurveEvaluationSide::Right)) {
          return fail();
        }
      }
    }
    pending.assign(1, {breaks[i - 1], breaks[i]});
    while (!pending.empty()) {
      const auto [a, b] = pending.back();
      pending.pop_back();
      LC_CurveJetBounds bounds;
      if (!tryBoundJet(a, b, bounds)) {
        return fail();
      }
      const double ddx = std::max(std::abs(bounds.ddx.lo()), std::abs(bounds.ddx.hi()));
      const double ddy = std::max(std::abs(bounds.ddy.lo()), std::abs(bounds.ddy.hi()));
      const double h = b - a;
      if (h * h / 8.0 * std::hypot(ddx, ddy) > tolerance) {
        const double mid = a + 0.5 * h;
        if (!(mid > a && mid < b)) {
          return fail(); // no parameter left to split
        }
        pending.emplace_back(mid, b);
        pending.emplace_back(a, mid);
        continue;
      }
      const bool spanEnd = b == breaks[i];
      if (!append(b, spanEnd ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Interior)) {
        return fail();
      }
    }
  }
  return true;
}

bool RS_Spline::tryEvaluateJet(double t, const LC_CurveEvaluationSide side, LC_CurveJet &jet) const {
  jet = LC_CurveJet{};
  double t0 = 0.0;
  double t1 = 0.0;
  if (!std::isfinite(t) || !getParameterDomain(t0, t1)) {
    return false;
  }

  // A parameter computed from the domain ends can miss them by a few ulps.
  const double slack = 4.0 * std::numeric_limits<double>::epsilon() *
                       std::max({std::abs(t0), std::abs(t1), t1 - t0});
  if (t < t0) {
    if (t < t0 - slack) {
      return false;
    }
    t = t0;
  } else if (t > t1) {
    if (t > t1 + slack) {
      return false;
    }
    t = t1;
  }

  LC_CurveEvaluationSide limit = side;
  if (limit == LC_CurveEvaluationSide::Interior) {
    limit = (t < t1) ? LC_CurveEvaluationSide::Right : LC_CurveEvaluationSide::Left;
  }

  // Knot span s with U[s] <= t < U[s+1] (right limit) or U[s] < t <= U[s+1]
  // (left limit), searched among the spans of the domain.
  const auto &U = m_data.knotslist;
  const size_t p = m_data.degree;
  const size_t ncp = m_data.controlPoints.size();
  const auto domainBegin = U.begin() + static_cast<std::ptrdiff_t>(p);
  const auto domainEnd = U.begin() + static_cast<std::ptrdiff_t>(ncp + 1);
  const auto bound = (limit == LC_CurveEvaluationSide::Right)
                         ? std::upper_bound(domainBegin, domainEnd, t)
                         : std::lower_bound(domainBegin, domainEnd, t);
  const std::ptrdiff_t index = std::distance(U.begin(), bound) - 1;
  if (index < static_cast<std::ptrdiff_t>(p) || index > static_cast<std::ptrdiff_t>(ncp) - 1) {
    return false; // left limit at t0 or right limit at t1
  }
  const auto span = static_cast<size_t>(index);
  for (size_t i = span + 1 - p; i < span + p; ++i) {
    if (!(U[i] <= U[i + 1])) {
      return false;
    }
  }

  double ders[4][g_maxDegree + 1];
  if (!dersBasisFunctions(span, t, p, U, ders)) {
    return false;
  }

  // Homogeneous numerator A and denominator W with their derivatives. Work
  // relative to a local control point so translation does not turn a small
  // rational tangent into a subtraction of large absolute coordinates.
  const RS_Vector origin = m_data.controlPoints[span - p];
  RS_Vector a[4]{RS_Vector{0.0, 0.0, 0.0}, RS_Vector{0.0, 0.0, 0.0},
                 RS_Vector{0.0, 0.0, 0.0}, RS_Vector{0.0, 0.0, 0.0}};
  double w[4]{0.0, 0.0, 0.0, 0.0};
  for (size_t j = 0; j <= p; ++j) {
    const size_t i = span - p + j;
    const double wi = m_data.weights[i];
    const RS_Vector &pi = m_data.controlPoints[i];
    if (!std::isfinite(wi) || !(wi > 0.0) || !isFinite(pi)) {
      return false;
    }
    const RS_Vector relative = pi - origin;
    for (int k = 0; k <= 3; ++k) {
      a[k] += relative * (wi * ders[k][j]);
      w[k] += wi * ders[k][j];
    }
  }
  if (!std::isfinite(w[0]) || !(w[0] > 0.0)) {
    return false;
  }

  // Homogeneous quotient derivatives; multiplying by the reciprocal keeps
  // uniform tiny weights valid instead of using RS_Vector's guarded /.
  const double inverse = 1.0 / w[0];
  const RS_Vector relativePoint = a[0] * inverse;
  const RS_Vector point = origin + relativePoint;
  const RS_Vector first = (a[1] - relativePoint * w[1]) * inverse;
  const RS_Vector second = (a[2] - first * (2.0 * w[1]) - relativePoint * w[2]) * inverse;
  const RS_Vector third = (a[3] - second * (3.0 * w[1]) -
                           first * (3.0 * w[2]) - relativePoint * w[3]) * inverse;
  if (!isFinite(point) || !isFinite(first) || !isFinite(second) || !isFinite(third)) {
    return false;
  }
  jet.point = point;
  jet.first = first;
  jet.second = second;
  jet.third = third;
  return true;
}

bool RS_Spline::fitTangentsMatchCurve() const {
  const auto& data = m_data;
  const auto finitePlanar = [](const RS_Vector& point) {
    return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
           std::isfinite(point.z) && std::abs(point.z) <= RS_TOLERANCE;
  };
  if (!data.fitTangentsConstrained ||
      (data.degree < 1 || data.degree > 3) ||
      data.type != RS_SplineData::SplineType::ClampedOpen ||
      data.savedOpenType != RS_SplineData::SplineType::ClampedOpen ||
      data.m_closedFlag || data.m_periodicFlag || data.fitPoints.size() < 2 ||
      !RS_SplineFitBudget::allows(data.fitPoints.size(), 0) ||
      !std::isfinite(data.fitTolerance) || data.fitTolerance <= 0.0 ||
      data.controlPoints.size() < data.degree + 1 ||
      !finitePlanar(data.fitStartTangent) ||
      !finitePlanar(data.fitEndTangent)) return false;
  // Check array shape before scanning knots or weights. Subtract the small
  // order from the knot count to avoid overflow in control count + order.
  const std::size_t order = data.degree + 1;
  if (data.knotslist.size() < order ||
      data.knotslist.size() - order != data.controlPoints.size() ||
      data.weights.size() != data.controlPoints.size()) return false;
  // Bound knot scanning and all subsequent interval work before allocation.
  // Each knot value may occur at most order times.
  if (data.controlPoints.size() > g_maximumDisplaySegments * order) return false;
  // validate() checks knot ordering with comparisons that cannot reject NaN.
  // Refuse it before endpoint binary searches or display regeneration.
  if (std::any_of(data.knotslist.begin(), data.knotslist.end(),
                  [](double knot) { return !std::isfinite(knot); })) return false;
  if (std::any_of(data.weights.begin(), data.weights.end(),
                  [](double weight) {
                    return !std::isfinite(weight) || !(weight > 0.0);
                  })) return false;
  const double startMagnitude = data.fitStartTangent.magnitude();
  const double endMagnitude = data.fitEndTangent.magnitude();
  if (!std::isfinite(startMagnitude) || !std::isfinite(endMagnitude) ||
      (startMagnitude == 0.0 && endMagnitude == 0.0)) return false;
  if (!validate()) return false;

  double t0 = 0.0;
  double t1 = 0.0;
  if (!getParameterDomain(t0, t1)) return false;
  LC_CurveJet startJet;
  LC_CurveJet endJet;
  if (!tryEvaluateJet(t0, LC_CurveEvaluationSide::Right, startJet) ||
      !tryEvaluateJet(t1, LC_CurveEvaluationSide::Left, endJet)) return false;

  double coordinateScale = 1.0;
  for (const auto& point : data.controlPoints) {
    if (!finitePlanar(point)) return false;
    coordinateScale = std::max({coordinateScale, std::abs(point.x),
                                std::abs(point.y)});
  }
  const double pointTolerance = std::max(
      data.fitTolerance, 128.0 * std::numeric_limits<double>::epsilon() *
                             coordinateScale);
  for (const auto& point : data.fitPoints)
    if (!finitePlanar(point)) return false;

  const auto matchesDirection = [coordinateScale](const RS_Vector& actual,
                                                   const RS_Vector& expected,
                                                   double handleLength) {
    if (expected.magnitude() == 0.0) return true;
    const double actualLength = actual.magnitude();
    if (!std::isfinite(actualLength) || actualLength <= 0.0 ||
        !std::isfinite(handleLength) || handleLength <= 0.0) return false;
    const double representationalError =
        16.0 * std::numeric_limits<double>::epsilon() * coordinateScale /
        handleLength;
    if (!std::isfinite(representationalError) || representationalError > 1e-3)
      return false;
    // RS_Vector's scalar division deliberately skips small divisors, which
    // would leave tiny, opposite tangents looking almost equal. Divide each
    // component directly; hypot gives finite nonzero magnitudes here.
    const double expectedLength = expected.magnitude();
    const RS_Vector actualDirection{actual.x / actualLength, actual.y / actualLength,
                                    actual.z / actualLength};
    const RS_Vector expectedDirection{expected.x / expectedLength, expected.y / expectedLength,
                                      expected.z / expectedLength};
    return actualDirection.distanceTo(expectedDirection) <=
           std::max(1e-8, representationalError);
  };
  if (!matchesDirection(startJet.first, data.fitStartTangent,
                        data.controlPoints[1].distanceTo(data.controlPoints.front())) ||
      !matchesDirection(endJet.first, data.fitEndTangent,
                        data.controlPoints.back().distanceTo(
                            data.controlPoints[data.controlPoints.size() - 2]))) return false;

  // A displayed chord may pass close to a point while the spline itself does
  // not. Use outward-rounded spline bounds as a certificate: accepting a box
  // whose entire image lies within tolerance proves the existence of an
  // actual curve point there. The point search, including its Newton shortcut,
  // is only a way to find such a box and cannot itself establish a match.
  // Exhaustion or a numerically unbounded box refuses the fit rather than
  // accepting an unproved result. Children and source data are never changed.
  try {
    constexpr std::size_t maxIntervalChecks = 262144;
    constexpr unsigned maxNewtonIterations = 8;
    const auto breaks = getBreakParameters();
    if (breaks.size() < 2 || breaks.size() - 1 > g_maximumDisplaySegments ||
        breaks.size() - 1 > maxIntervalChecks / data.fitPoints.size()) return false;
    std::size_t checks = 0;
    const LC_Interval toleranceSquared = sqr(LC_Interval::point(pointTolerance));
    if (!toleranceSquared.isValid() || !std::isfinite(toleranceSquared.lo()) ||
        !std::isfinite(toleranceSquared.hi())) return false;
    // A span whose active controls are identical is exactly constant for any
    // positive weights. Detect it once; subdividing it cannot tighten a
    // boundary-distance interval, and can otherwise consume the entire budget.
    std::vector<std::optional<RS_Vector>> constantSpans;
    constantSpans.reserve(breaks.size() - 1);
    const auto domainBegin = data.knotslist.begin() + static_cast<std::ptrdiff_t>(data.degree);
    const auto domainEnd = data.knotslist.begin() + static_cast<std::ptrdiff_t>(data.controlPoints.size() + 1);
    for (std::size_t i = 0; i + 1 < breaks.size(); ++i) {
      const auto index = std::distance(data.knotslist.begin(),
          std::upper_bound(domainBegin, domainEnd, breaks[i])) - 1;
      if (index < static_cast<std::ptrdiff_t>(data.degree) ||
          index >= static_cast<std::ptrdiff_t>(data.controlPoints.size())) return false;
      const auto span = static_cast<std::size_t>(index);
      const auto& first = data.controlPoints[span - data.degree];
      bool constant = true;
      for (std::size_t j = span - data.degree + 1; j <= span; ++j) {
        const auto& control = data.controlPoints[j];
        constant = constant && control.x == first.x && control.y == first.y &&
                   control.z == first.z;
      }
      constantSpans.emplace_back(constant ? std::optional<RS_Vector>{first} : std::nullopt);
    }
    // The interval fast path handles ordinary cases. Resolve only an
    // ambiguous rounded boundary with exact rational arithmetic on the input
    // doubles, including z and the effective tolerance.
    const auto constantMatches = [&](const RS_Vector& control, const RS_Vector& point) {
      const auto dx = LC_Interval::point(control.x) - LC_Interval::point(point.x);
      const auto dy = LC_Interval::point(control.y) - LC_Interval::point(point.y);
      const auto dz = LC_Interval::point(control.z) - LC_Interval::point(point.z);
      const auto squared = sqr(dx) + sqr(dy) + sqr(dz);
      if (squared.isValid() && squared.hi() <= toleranceSquared.lo()) return true;
      if (squared.isValid() && squared.lo() > toleranceSquared.hi()) return false;
      using Exact = boost::multiprecision::cpp_rational;
      const Exact x = Exact(control.x) - Exact(point.x);
      const Exact y = Exact(control.y) - Exact(point.y);
      const Exact z = Exact(control.z) - Exact(point.z);
      const Exact tolerance{pointTolerance};
      return x * x + y * y + z * z <= tolerance * tolerance;
    };
    const bool constantZ = std::all_of(
        data.controlPoints.begin(), data.controlPoints.end(),
        [&](const RS_Vector& control) { return control.z == data.controlPoints.front().z; });
    const auto distanceSquared = [&](const LC_CurveJetBounds& bounds,
                                     const RS_Vector& point, double a, double b) {
      LC_Interval zDifference;
      if (constantZ) {
        zDifference = LC_Interval::point(data.controlPoints.front().z) -
                      LC_Interval::point(point.z);
      } else {
        // The curve bounds expose x/y only, but RS_Vector distance is 3D.
        // Bound the rational z difference on this same span with its
        // homogeneous Bezier net, relative to the target point.
        const auto& knots = data.knotslist;
        const auto begin = knots.begin() + static_cast<std::ptrdiff_t>(data.degree);
        const auto end = knots.begin() + static_cast<std::ptrdiff_t>(data.controlPoints.size() + 1);
        const auto index = std::distance(knots.begin(), std::upper_bound(begin, end, a)) - 1;
        if (index < static_cast<std::ptrdiff_t>(data.degree) ||
            index >= static_cast<std::ptrdiff_t>(data.controlPoints.size())) return LC_Interval{};
        const auto span = static_cast<std::size_t>(index);
        double weightScale = 0.0;
        for (std::size_t j = 0; j <= data.degree; ++j)
          weightScale = std::max(weightScale, data.weights[span - data.degree + j]);
        HomogeneousBox controls[g_maxDegree + 1];
        for (std::size_t j = 0; j <= data.degree; ++j) {
          const auto i = span - data.degree + j;
          const auto weight = LC_Interval::point(data.weights[i]) /
                              LC_Interval::point(weightScale);
          controls[j] = {(LC_Interval::point(data.controlPoints[i].z) -
                          LC_Interval::point(point.z)) * weight,
                         LC_Interval::point(0.0), weight};
        }
        HomogeneousBox net[g_maxDegree + 1];
        segmentNet(controls, data.degree, span, a, b,
                   [&knots](std::size_t k) { return knots[k]; }, net);
        const HomogeneousBox box = hullOfNet(net, data.degree);
        if (!box.w.isPositive()) return LC_Interval{};
        zDifference = box.x / box.w;
      }
      return sqr(bounds.x - LC_Interval::point(point.x)) +
             sqr(bounds.y - LC_Interval::point(point.y)) + sqr(zDifference);
    };
    const auto bound = [&](double a, double b, LC_CurveJetBounds& result) {
      if (checks == maxIntervalChecks) return false;
      ++checks;
      return tryBoundJet(a, b, result);
    };
    for (const auto& point : data.fitPoints) {
      bool matched = false;
      struct Pending { double a; double b; std::size_t span; };
      std::vector<Pending> pending;
      pending.reserve(breaks.size());
      for (std::size_t i = breaks.size() - 1; i > 0; --i)
        pending.push_back({breaks[i - 1], breaks[i], i - 1});
      while (!pending.empty() && !matched) {
        const auto [a, b, span] = pending.back();
        pending.pop_back();
        if (constantSpans[span]) {
          if (checks == maxIntervalChecks) return false;
          ++checks;
          matched = constantMatches(*constantSpans[span], point);
          continue;
        }
        LC_CurveJetBounds bounds;
        if (!bound(a, b, bounds)) {
          if (checks == maxIntervalChecks) return false;
          // A wide rational interval can fail to enclose a positive
          // denominator even though narrower intervals succeed.
          const double middle = a + (b - a) * 0.5;
          if (middle > a && middle < b) {
            pending.push_back({middle, b, span});
            pending.push_back({a, middle, span});
          }
          continue;
        }
        const LC_Interval distance = distanceSquared(bounds, point, a, b);
        if (!distance.isValid()) {
          const double middle = a + (b - a) * 0.5;
          if (middle > a && middle < b) {
            pending.push_back({middle, b, span});
            pending.push_back({a, middle, span});
          }
          continue;
        }
        if (distance.lo() > toleranceSquared.hi()) continue;
        if (distance.hi() <= toleranceSquared.lo()) {
          matched = true;
          break;
        }
        const double midpoint = a + (b - a) * 0.5;
        if (!(midpoint > a && midpoint < b)) continue;

        // Newton iteration proposes a parameter in this box. To account for
        // rounding and nearby knots, enclose a nonempty one-ulp interval on
        // one side of the proposed parameter and certify its whole image.
        double parameter = midpoint;
        for (unsigned iteration = 0; iteration < maxNewtonIterations; ++iteration) {
          LC_CurveJet jet;
          if (!tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet)) break;
          if (jet.point.distanceTo(point) <= 2.0 * pointTolerance) {
            double lo = parameter;
            double hi = std::nextafter(parameter, b);
            if (!(hi > lo) || hi > b) {
              hi = parameter;
              lo = std::nextafter(parameter, a);
            }
            if (lo >= a && hi <= b && hi > lo) {
              LC_CurveJetBounds candidate;
              if (bound(lo, hi, candidate)) {
                const LC_Interval candidateDistance = distanceSquared(candidate, point, lo, hi);
                if (candidateDistance.isValid() &&
                    candidateDistance.hi() <= toleranceSquared.lo()) {
                  matched = true;
                  break;
                }
              } else if (checks == maxIntervalChecks) {
                return false;
              }
            }
          }
          const double dx = jet.point.x - point.x;
          const double dy = jet.point.y - point.y;
          const double numerator = dx * jet.first.x + dy * jet.first.y;
          const double denominator = jet.first.x * jet.first.x +
              jet.first.y * jet.first.y + dx * jet.second.x + dy * jet.second.y;
          if (!std::isfinite(numerator) || !std::isfinite(denominator) ||
              denominator == 0.0) break;
          const double next = std::clamp(parameter - numerator / denominator, a, b);
          if (!std::isfinite(next) || next == parameter) break;
          parameter = next;
        }
        if (!matched) {
          pending.push_back({midpoint, b, span});
          pending.push_back({a, midpoint, span});
        }
      }
      if (!matched) return false;
    }
    return true;
  } catch (const std::bad_alloc&) {
    return false;
  } catch (const std::length_error&) {
    return false;
  }
}
