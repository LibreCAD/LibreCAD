/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2025 librecad.org
** Copyright (C) 2025 Dongxu Li (github.com/dxli)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
* USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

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

#include "lc_curveoffset.h"
#include "lc_scaledtolerance.h"
#include "lc_splinehelper.h"
#include "rs_debug.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "rs_pen.h"

namespace {
constexpr double g_knotTolerance = 5e-6;

bool sameDoubleBits(double a, double b) noexcept {
  return std::memcmp(&a, &b, sizeof(double)) == 0;
}

bool sameNumberBits(const std::vector<double> &a, const std::vector<double> &b) noexcept {
  return a.size() == b.size() &&
      std::equal(a.begin(), a.end(), b.begin(), sameDoubleBits);
}

bool samePointBits(const RS_Vector &a, const RS_Vector &b) noexcept {
  return a.valid == b.valid && sameDoubleBits(a.x, b.x) && sameDoubleBits(a.y, b.y) && sameDoubleBits(a.z, b.z);
}

double coordinateUlp(const double value) noexcept {
  const double above = std::nextafter(value, std::numeric_limits<double>::infinity());
  const double below = std::nextafter(value, -std::numeric_limits<double>::infinity());
  double step = 0.0;
  if (std::isfinite(above)) step = std::max(step, std::abs(above - value));
  if (std::isfinite(below)) step = std::max(step, std::abs(value - below));
  return step;
}

double evaluationSeamTolerance(const std::vector<RS_Vector> &controls,
                               const RS_Vector &first,
                               const RS_Vector &last) noexcept {
  if (controls.empty()) return std::numeric_limits<double>::quiet_NaN();
  RS_Vector low = controls.front();
  RS_Vector high = low;
  for (const RS_Vector &control : controls) {
    low = RS_Vector::minimum(low, control);
    high = RS_Vector::maximum(high, control);
  }
  const double extent = low.distanceTo(high);
  if (!std::isfinite(extent)) return std::numeric_limits<double>::quiet_NaN();
  const double pointUlp = std::max(
      {coordinateUlp(first.x), coordinateUlp(first.y),
       coordinateUlp(last.x), coordinateUlp(last.y)});
  return 2.0 * std::max(std::numeric_limits<double>::epsilon() * extent,
                        pointUlp);
}

std::optional<bool> geometricSeamStatus(const RS_Spline &spline) {
  const auto classify = [&](const RS_Vector &first,
                            const RS_Vector &last) -> std::optional<bool> {
    const auto finitePoint = [](const RS_Vector &point) {
      return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
             std::isfinite(point.z);
    };
    if (!finitePoint(first) || !finitePoint(last)) return std::nullopt;
    const double gap = first.distanceTo(last);
    const double tolerance = evaluationSeamTolerance(
        spline.getData().controlPoints, first, last);
    if (!std::isfinite(gap) || !std::isfinite(tolerance)) return std::nullopt;
    return gap <= tolerance;
  };
  const auto displayedStatus = [&](const RS_Spline &displayed)
      -> std::optional<bool> {
    if (displayed.count() == 0) return std::nullopt;
    const RS_Entity *firstEntity = displayed.entityAt(0);
    const RS_Entity *lastEntity = displayed.entityAt(displayed.count() - 1);
    if (!firstEntity || !lastEntity) return std::nullopt;
    return classify(firstEntity->getStartpoint(), lastEntity->getEndpoint());
  };

  if (const auto displayed = displayedStatus(spline); displayed)
    return displayed;

  double startParameter = 0.0;
  double endParameter = 0.0;
  if (spline.getParameterDomain(startParameter, endParameter)) {
    if (const auto evaluated = classify(spline.getPointAt(startParameter),
                                        spline.getPointAt(endParameter));
        evaluated)
      return evaluated;
  }

  // update() may have been called by a client to clear the current display.
  // Rebuild a disposable source view so the seam check uses the same endpoints
  // as normal display generation, even for legacy layouts whose direct endpoint
  // evaluation is not available.
  RS_Spline rebuilt(nullptr, spline.getData());
  return displayedStatus(rebuilt);
}

bool hasFiniteSplineData(const RS_SplineData &data) noexcept {
  return std::all_of(data.controlPoints.begin(), data.controlPoints.end(),
                     [](const RS_Vector &point) {
                       return point.valid && std::isfinite(point.x) &&
                              std::isfinite(point.y) && std::isfinite(point.z);
                     }) &&
         std::all_of(data.weights.begin(), data.weights.end(),
                     [](const double weight) {
                       return std::isfinite(weight) && weight > 0.0;
                     }) &&
         std::all_of(data.knotslist.begin(), data.knotslist.end(),
                     [](const double knot) { return std::isfinite(knot); });
}

bool isPeriodicKnotExtension(const RS_SplineData &data) noexcept {
  if (data.degree == 0 || data.controlPoints.size() <= data.degree)
    return false;
  const size_t periodKnotCount = data.controlPoints.size() - data.degree;
  if (periodKnotCount == 0 ||
      data.knotslist.size() != periodKnotCount + 2 * data.degree + 1)
    return false;
  const double period = data.knotslist[periodKnotCount] - data.knotslist[0];
  if (!std::isfinite(period) || !(period > 0.0)) return false;
  for (size_t i = 0; i + periodKnotCount < data.knotslist.size(); ++i) {
    const double expected = data.knotslist[i] + period;
    const double actual = data.knotslist[i + periodKnotCount];
    if (!std::isfinite(expected) || !std::isfinite(actual)) return false;
    const double tolerance = 2.0 * std::max(
        {coordinateUlp(expected), coordinateUlp(actual),
         std::numeric_limits<double>::epsilon() * std::abs(period)});
    if (std::abs(actual - expected) > tolerance) return false;
  }
  return true;
}

void transformTangentByMirror(RS_Vector &tangent, const RS_Vector &axisStart,
                              const RS_Vector &axisEnd) {
  RS_Vector origin{0.0, 0.0, 0.0};
  RS_Vector mirroredOrigin = origin;
  mirroredOrigin.mirror(axisStart, axisEnd);
  tangent.mirror(axisStart, axisEnd);
  tangent -= mirroredOrigin;
}

void transformTangentByScale(RS_Vector &tangent, const RS_Vector &factor) {
  tangent.x *= factor.x;
  tangent.y *= factor.y;
  tangent.z *= factor.z;
}

// Display polylines use at least this many segments when space permits and
// refine where the curvature exceeds the relative tolerance. Every component
// consumes part of the single hard segment budget; excess spans are not joined
// by a coarse global fallback.
constexpr int g_minimumDisplaySegments = 32;
constexpr size_t g_maximumDisplaySegments = 4096;
constexpr double g_displayRelativeTolerance = 1e-3;

/// Solves the dense linear system for spline interpolation (internal control
/// points). Wraps RS_Math::linearSolver with proper augmented matrix
/// construction. Returns true on success (unique solution), false if singular
/// or ill-conditioned.
bool solveSystem(const std::vector<std::vector<double>> &coef,
                 const std::vector<double> &rhs, std::vector<double> &sol) {
  const size_t n = coef.size();
  if (n == 0){
    return true; // trivial case, nothing to solve
  }

  std::vector<std::vector<double>> aug(n, std::vector<double>(n + 1));

  for (size_t i = 0; i < n; ++i) {
    std::copy(coef[i].begin(), coef[i].end(), aug[i].begin());
    aug[i].back() = rhs[i];
  }

  return RS_Math::linearSolver(aug, sol);
}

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

/**
 * Arc length of the curve from the start of its domain, tabulated at knots and
 * at subdivisions of each knot span (5-point Gauss-Legendre per piece).
 */
using ArcLengthTable = RS_Spline::ArcLengthTable;

/**
 * A fingerprint of the data a table is built for. RS_Spline::getData() hands
 * out a mutable reference, so a cache cannot rely on being told about a
 * change; this walk over the data is a thousandth of the cost of the table.
 */
std::uint64_t splineGeometryFingerprint(const RS_SplineData &data) noexcept {
  std::uint64_t hash = 1469598103934665603ULL;
  const auto integer = [&hash](const std::uint64_t value) {
    hash = (hash ^ value) * 1099511628211ULL;
  };
  const auto mix = [&integer](const double value) {
    std::uint64_t bits = 0;
    static_assert(sizeof bits == sizeof value);
    std::memcpy(&bits, &value, sizeof bits);
    integer(bits);
  };
  const auto point = [&integer, &mix](const RS_Vector &value) {
    mix(value.x); mix(value.y); mix(value.z); integer(value.valid);
  };
  const auto points = [&integer, &point](const auto &values) {
    integer(values.size());
    for (const RS_Vector &value : values) point(value);
  };
  const auto numbers = [&integer, &mix](const auto &values) {
    integer(values.size());
    for (const double value : values) mix(value);
  };
  integer(data.degree);
  integer(static_cast<unsigned>(data.type));
  integer(static_cast<unsigned>(data.savedOpenType));
  integer(data.m_closedFlag); integer(data.m_periodicFlag);
  points(data.controlPoints); points(data.fitPoints);
  numbers(data.knotslist); numbers(data.weights); numbers(data.savedOpenKnots);
  mix(data.fitTolerance);
  integer(data.fitTangentsConstrained);
  point(data.fitStartTangent); point(data.fitEndTangent);
  return hash;
}

double speedAt(const RS_Spline &spline, const double t) {
  LC_CurveJet jet;
  return spline.tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, jet) ? jet.first.magnitude()
                                                                          : std::numeric_limits<double>::quiet_NaN();
}

/** Arc length over [a, b] inside one knot span. */
double pieceLength(const RS_Spline &spline, const double a, const double b) {
  static constexpr double nodes[] = {-0.9061798459386640, -0.5384693101056831, 0.0, 0.5384693101056831,
                                     0.9061798459386640};
  static constexpr double weights[] = {0.2369268850561891, 0.4786286704993665, 0.5688888888888889,
                                       0.4786286704993665, 0.2369268850561891};
  const double half = 0.5 * (b - a);
  const double middle = 0.5 * (a + b);
  double sum = 0.0;
  for (int i = 0; i < 5; ++i) {
    sum += weights[i] * speedAt(spline, middle + half * nodes[i]);
  }
  return sum * half;
}

/**
 * The multiplicity of each of @p breaks among @p knots, which are
 * non-decreasing and in the same order, in one walk over both. A count over
 * the whole knot vector for every break is quadratic in the control points,
 * and this runs for every spline of a drawing on every mouse move.
 */
std::vector<size_t> breakMultiplicities(const std::vector<double> &knots,
                                        const std::vector<double> &breaks) {
  std::vector<size_t> multiplicity(breaks.size(), 0);
  if (!std::is_sorted(knots.begin(), knots.end())) {
    // not a curve; counted the slow way rather than silently wrongly
    for (size_t k = 0; k < breaks.size(); ++k) {
      multiplicity[k] = static_cast<size_t>(std::count(knots.begin(), knots.end(), breaks[k]));
    }
    return multiplicity;
  }
  size_t i = 0;
  for (size_t k = 0; k < breaks.size(); ++k) {
    while (i < knots.size() && knots[i] < breaks[k]) {
      ++i;
    }
    size_t j = i;
    while (j < knots.size() && knots[j] == breaks[k]) {
      ++j;
    }
    multiplicity[k] = j - i;
  }
  return multiplicity;
}

// At an interior knot of multiplicity degree+1, the one-sided limits are
// adjacent control points, irrespective of their positive weights. Compare
// their represented coordinates exactly: RS_Vector equality is tolerant and
// would turn a small genuine gap into a synthetic segment.
bool fullKnotHasGap(const RS_SplineData &data, double knot, bool &gap) {
  const auto first = data.knotslist.begin() +
                     static_cast<std::ptrdiff_t>(data.degree + 1);
  const auto end = data.knotslist.begin() +
                   static_cast<std::ptrdiff_t>(data.controlPoints.size());
  const auto found = std::lower_bound(first, end, knot);
  if (found == end || *found != knot) return false;
  const auto rightIndex = static_cast<size_t>(found - data.knotslist.begin());
  if (rightIndex == 0 || rightIndex >= data.controlPoints.size()) return false;
  const auto &left = data.controlPoints[rightIndex - 1];
  const auto &right = data.controlPoints[rightIndex];
  gap = left.x != right.x || left.y != right.y || left.z != right.z;
  return true;
}

bool buildArcLengthTable(const RS_Spline &spline, ArcLengthTable &table) { // uncached
  const std::vector<double> breaks = spline.getBreakParameters();
  if (breaks.size() < 2) {
    return false;
  }
  constexpr int piecesPerSpan = 8;
  table.t = {breaks.front()};
  table.length = {0.0};
  for (size_t i = 0; i + 1 < breaks.size(); ++i) {
    for (int k = 1; k <= piecesPerSpan; ++k) {
      const double a = table.t.back();
      const double b = (k == piecesPerSpan) ? breaks[i + 1] : breaks[i] + (breaks[i + 1] - breaks[i]) * k / piecesPerSpan;
      const double length = pieceLength(spline, a, b);
      if (!std::isfinite(length)) {
        return false;
      }
      table.t.push_back(b);
      table.length.push_back(table.length.back() + length);
    }
  }
  return table.length.back() > 0.0;
}

/** The parameter at arc length s from the start, refined by Newton steps. */
double parameterAtLength(const RS_Spline &spline, const ArcLengthTable &table, const double s) {
  const auto upper = std::upper_bound(table.length.begin(), table.length.end(), s);
  if (upper == table.length.begin()) {
    return table.t.front();
  }
  if (upper == table.length.end()) {
    return table.t.back();
  }
  const auto i = static_cast<size_t>(std::distance(table.length.begin(), upper)) - 1;
  const double a = table.t[i];
  const double b = table.t[i + 1];
  const double span = table.length[i + 1] - table.length[i];
  double t = (span > 0.0) ? a + (b - a) * (s - table.length[i]) / span : a;
  for (int iteration = 0; iteration < 4; ++iteration) {
    const double speed = speedAt(spline, t);
    if (!(speed > 0.0)) {
      break;
    }
    t = std::clamp(t - (table.length[i] + pieceLength(spline, a, t) - s) / speed, a, b);
  }
  return t;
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

bool RS_SplineFitBudget::allows(const std::size_t pointCount,
                                const std::size_t systemSize) noexcept {
  if (pointCount > MaxPointCount || systemSize > MaxSystemSize) return false;
  if (systemSize == 0) return true;
  if (systemSize > MaxMatrixCells / systemSize) return false;

  const std::size_t matrixCells = systemSize * systemSize;
  if (matrixCells > MaxMatrixCells ||
      systemSize > MaxWorkUnits / systemSize / systemSize / 2)
    return false;

  const std::size_t workspaceValues = MaxWorkspaceBytes / sizeof(double);
  const std::size_t augmentedColumns = 2 * systemSize;
  const std::size_t solverVectors = 4 * systemSize;
  if (augmentedColumns > workspaceValues ||
      solverVectors > workspaceValues - augmentedColumns ||
      matrixCells >
          (workspaceValues - augmentedColumns - solverVectors) / 3)
    return false;
  const std::size_t matrixBytes =
      (3 * matrixCells + augmentedColumns + solverVectors) * sizeof(double);
  const std::size_t rowMetadataBytes =
      3 * systemSize * sizeof(std::vector<double>);
  return rowMetadataBytes <= MaxWorkspaceBytes - matrixBytes;
}

/** Constructor for RS_SplineData */
RS_SplineData::RS_SplineData(const int degree, const bool closed) : degree(degree) {
  type = closed ? SplineType::WrappedClosed : SplineType::ClampedOpen;
  savedOpenType = type;
}

/** Stream operator for RS_SplineData */
std::ostream &operator<<(std::ostream &os, const RS_SplineData &ld) {
  os << "(degree:" << ld.degree << " type:" << static_cast<int>(ld.type);
  if (!ld.controlPoints.empty()) {
      os << " cps:" << ld.controlPoints.size();
  }
  if (!ld.knotslist.empty()) {
      os << " knots:" << ld.knotslist.size();
  }
  if (!ld.weights.empty()) {
      os << " weights:" << ld.weights.size();
  }
  if (!ld.fitPoints.empty()) {
      os << " fit:" << ld.fitPoints.size();
  }
  os << ")";
  return os;
}

/** Constructor */
RS_Spline::RS_Spline(RS_EntityContainer *parent, const RS_SplineData &d)
    : RS_EntityContainer(parent), m_data(d) {
  if (m_data.type == RS_SplineData::SplineType::WrappedClosed &&
      m_data.weights.size() == m_data.controlPoints.size() &&
      !hasWrappedControlPoints()) {
    addWrapping();
  }
  bindFitDefinitionToCurrentData();
  RS_Spline::calculateBorders();
  RS_Spline::update();
}

/** Clone */
RS_Entity *RS_Spline::clone() const {
  return new RS_Spline(*this);
}

std::optional<std::size_t> RS_Spline::displayEntityUpperBound(const RS_SplineData& data) noexcept {
    (void)data;
    return g_maximumDisplaySegments;
}

/** M_Data access */
RS_SplineData &RS_Spline::getData() { return m_data; }
const RS_SplineData &RS_Spline::getData() const { return m_data; }

std::uint64_t RS_Spline::geometryFingerprint(const RS_SplineData &data) noexcept {
  return splineGeometryFingerprint(data);
}

bool RS_Spline::hasCurrentFitDefinition() const noexcept {
  return m_fitDefinitionBound &&
      (!m_data.fitPoints.empty() || m_data.fitTangentsConstrained) &&
      m_fitDefinitionFingerprint == geometryFingerprint(m_data);
}

void RS_Spline::bindFitDefinitionToCurrentData() noexcept {
  m_fitDefinitionBound = !m_data.fitPoints.empty() ||
                         m_data.fitTangentsConstrained;
  m_fitDefinitionFingerprint = m_fitDefinitionBound
      ? geometryFingerprint(m_data)
      : 0;
}

void RS_Spline::updateFitDefinitionFreshnessAfterTransform(bool wasCurrent) noexcept {
  if (wasCurrent) {
    bindFitDefinitionToCurrentData();
  } else {
    // A stale fingerprint can match again after an inverse transform.
    m_fitDefinitionBound = false;
    m_fitDefinitionFingerprint = 0;
  }
}

void RS_Spline::preserveFitDefinitionFreshness(RS_Spline &prepared) const noexcept {
  if (!hasCurrentFitDefinition()) {
    prepared.m_fitDefinitionBound = false;
    prepared.m_fitDefinitionFingerprint = 0;
  }
}

RS_EntityContainer::OwnedReplacement RS_Spline::replacePreparedSpline(RS_Spline &prepared) {
  static_assert(std::is_nothrow_swappable_v<RS_SplineData>);
  const auto minimum = prepared.getMin(), maximum = prepared.getMax();
  auto children = prepared.takeEntities();
  // Keep document-domain refusal, but retire old display children only after
  // the definition, freshness state and bounds have all been published.
  auto notification = replaceOwnedEntities(std::move(children), RetiredDocumentPolicy::Reject,
                                            RetiredEntityPolicy::Defer);
  using std::swap;
  swap(m_data, prepared.m_data);
  swap(m_fitDefinitionFingerprint, prepared.m_fitDefinitionFingerprint);
  swap(m_fitDefinitionBound, prepared.m_fitDefinitionBound);
  m_arcLength.t.clear(); m_arcLength.length.clear(); m_arcLengthBuilt = false;
  m_minV = minimum; m_maxV = maximum;
  return notification;
}

/** Unwrapped size */
size_t RS_Spline::getUnwrappedSize() const {
  size_t s = m_data.controlPoints.size();
  if (s <= m_data.degree) {
      return s;
  }
  if (m_data.type == RS_SplineData::SplineType::WrappedClosed) {
    s -= (s > m_data.degree) ? m_data.degree : s;
  }
  return s;
}

/** Unwrapped vectors */
std::vector<RS_Vector> RS_Spline::getUnwrappedControlPoints() const {
  const size_t s = getUnwrappedSize();
  return (s != 0u) ? std::vector<RS_Vector>(m_data.controlPoints.begin(),
                                    m_data.controlPoints.begin() + s)
           : std::vector<RS_Vector>{};
}

std::vector<double> RS_Spline::getUnwrappedWeights() const {
  const size_t s = getUnwrappedSize();
  if (m_data.weights.size() != m_data.controlPoints.size()) return {};
  return (s != 0u) ? std::vector<double>(m_data.weights.begin(), m_data.weights.begin() + s)
           : std::vector<double>{};
}

std::vector<double> RS_Spline::getUnwrappedKnotVector() const {
  const size_t s = getUnwrappedSize();
  if (s == 0) {
      return {};
  }
  const size_t bs = s + m_data.degree + 1;
  return bs <= m_data.knotslist.size()
             ? std::vector<double>(m_data.knotslist.begin(),
                                   m_data.knotslist.begin() + bs)
             : std::vector<double>{};
}

/** Wrapping helpers */
void RS_Spline::removeWrapping() { LC_SplineHelper::removeWrapping(m_data); }

void RS_Spline::addWrapping() { LC_SplineHelper::addWrapping(m_data); }

void RS_Spline::updateControlAndWeightWrapping() {
  LC_SplineHelper::updateControlAndWeightWrapping(m_data, isClosed(),
                                                  getUnwrappedSize());
}

void RS_Spline::updateKnotWrapping() {
  LC_SplineHelper::updateKnotWrapping(m_data, isClosed(), getUnwrappedSize());
}

/** Borders */
void RS_Spline::calculateBorders() {
  resetBorders();
  const size_t s = getUnwrappedSize();
  for (size_t i = 0; i < s; ++i) {
    m_minV = RS_Vector::minimum(m_data.controlPoints[i], m_minV);
    m_maxV = RS_Vector::maximum(m_data.controlPoints[i], m_maxV);
  }
  // Cached display lines can intentionally outlive the source net (for
  // example in a disabled INSERT). Parent bounds recalculation must include
  // that visible geometry as well as the control hull. Use each child's
  // existing bounds without recursively rebuilding its cache.
  for (const auto *child : *this) {
    if (!child || child == this || !child->getFlag(RS2::FlagVisible) || child->isDeleted()) continue;
    // Without a graphic there is no layer table against which to validate a
    // copied layer pointer; include the flagged-visible child conservatively.
    if (child->getGraphic() && !child->isVisible()) continue;
    const RS_Vector low = child->getMin();
    const RS_Vector high = child->getMax();
    if (!low.valid || !high.valid || !std::isfinite(low.x) || !std::isfinite(low.y) ||
        !std::isfinite(high.x) || !std::isfinite(high.y) || low.x > high.x || low.y > high.y)
      continue;
    adjustBorders(child);
  }
}

/** Degree */
void RS_Spline::setDegree(const int degree) {
  if (degree < 1 || degree > MaxSupportedDegree) {
      throw std::invalid_argument("Degree must be 1-6");
  }
  if (m_data.degree == static_cast<size_t>(degree)) {
      return;
  }
  m_data.clearFitDefinition();
  // The knot vector, and the control points a closed spline wraps, are sized by the degree: a closed
  // spline is unwrapped with its old degree and wrapped again with the new one, and knots made for
  // the old degree are replaced by uniform knots for the spline's type. Setting the degree alone left
  // a spline that failed validate(), so update() drew nothing.
  const bool closed = isClosed();
  if (closed) {
      removeWrapping();
  }
  m_data.degree = degree;
  const size_t count = m_data.controlPoints.size();
  if (count < m_data.degree + 1) {
      m_data.knotslist.clear();
  }
  else if (m_data.type == RS_SplineData::SplineType::Standard) {
      m_data.knotslist = LC_SplineHelper::generateOpenUniformKnotVector(count, m_data.degree + 1);
  }
  else {
      m_data.knotslist = LC_SplineHelper::knot(count, m_data.degree + 1);
  }
  if (closed) {
      addWrapping();
  }
  update();
}
int RS_Spline::getDegree() const { return m_data.degree; }


/** Counts */
size_t RS_Spline::getNumberOfControlPoints() const {
  return getUnwrappedSize();
}
size_t RS_Spline::getNumberOfKnots() const { return m_data.knotslist.size(); }

/** Closed */
bool RS_Spline::isClosed() const {
  return m_data.type == RS_SplineData::SplineType::WrappedClosed;
}

/** Set closed */
void RS_Spline::setClosed(const bool c) {
  if (c == isClosed()) {
      return;
  }
  if (getUnwrappedSize() <= m_data.degree) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setClosed: insufficient points");
    m_data.type = c ? RS_SplineData::SplineType::WrappedClosed
                  : RS_SplineData::SplineType::ClampedOpen;
    return;
  }
  // LC_SplineHelper can accept a conversion that validate() rejects, such as the periodic knots it
  // makes from a clamped knot vector whose first inner knot is repeated; keep such a spline as it was
  // rather than one that update() draws nothing for.
  const RS_SplineData previous = m_data;
  const bool wasValid = validate();
  if (c) {
    if (m_data.type == RS_SplineData::SplineType::ClampedOpen) {
        LC_SplineHelper::toWrappedClosedFromClampedOpen(m_data);
    }
    else if (m_data.type == RS_SplineData::SplineType::Standard) {
        LC_SplineHelper::toWrappedClosedFromStandard(m_data);
    }
    else {
        assert(false && "unknown spline type for closing");
    }
  } else {
    if (m_data.type == RS_SplineData::SplineType::WrappedClosed) {
        LC_SplineHelper::toClampedOpenFromWrappedClosed(m_data);
    }
    else if (m_data.type == RS_SplineData::SplineType::Standard) {
        LC_SplineHelper::toClampedOpenFromStandard(m_data);
    }
    else {
        assert(false && "unknown spline type for closing");
    }
  }
  if (wasValid && !validate()) {
    RS_DEBUG->print(RS_Debug::D_WARNING, "RS_Spline::setClosed: conversion gives an invalid spline");
    m_data = previous;
  }
  update();
}

/** Change type */
void RS_Spline::changeType(const RS_SplineData::SplineType newType) {
  if (m_data.type == newType) {
      return;
  }
  const RS_SplineData::SplineType oldType = m_data.type;
  if (m_data.controlPoints.size() < m_data.degree + 1) {
    RS_DEBUG->print(RS_Debug::D_DEBUGGING,
                    "RS_Spline::changeType: insufficient points");
    m_data.type = newType;
    return;
  }
  const RS_SplineData previous = m_data;
  const bool wasValid = validate();

  if (newType == RS_SplineData::SplineType::Standard) {
    if (oldType == RS_SplineData::SplineType::ClampedOpen) {
        LC_SplineHelper::toStandardFromClampedOpen(m_data);
    }
    else if (oldType == RS_SplineData::SplineType::WrappedClosed) {
        LC_SplineHelper::toStandardFromWrappedClosed(m_data);
    }
  } else if (newType == RS_SplineData::SplineType::ClampedOpen) {
    if (oldType == RS_SplineData::SplineType::Standard) {
        LC_SplineHelper::toClampedOpenFromStandard(m_data);
    }
    else if (oldType == RS_SplineData::SplineType::WrappedClosed) {
        LC_SplineHelper::toClampedOpenFromWrappedClosed(m_data);
    }
  } else if (newType == RS_SplineData::SplineType::WrappedClosed) {
    if (oldType == RS_SplineData::SplineType::Standard) {
        LC_SplineHelper::toWrappedClosedFromStandard(m_data);
    }
    else if (oldType == RS_SplineData::SplineType::ClampedOpen) {
        LC_SplineHelper::toWrappedClosedFromClampedOpen(m_data);
    }
  }

  // LC_SplineHelper keeps the data and the type when it cannot convert them. Setting the type anyway
  // gave data of another type, such as control points that are not wrapped for WrappedClosed, which
  // validate() rejects, so that update() drew nothing; so does a conversion LC_SplineHelper accepts
  // but validate() does not.
  if (wasValid && !validate()) {
    m_data = previous;
  }
  if (m_data.type != newType) {
    RS_DEBUG->print(RS_Debug::D_WARNING, "RS_Spline::changeType: cannot convert the spline to type %d",
                    static_cast<int>(newType));
  }
}

/** Clamped knot adjustment */
std::vector<double>
RS_Spline::adjustToOpenClamped(const std::vector<double> &knots, const size_t numControl, const size_t order, bool) const {
  return LC_SplineHelper::clampKnotVector(knots, numControl, order);
}

/** Reference points */
RS_VectorSolutions RS_Spline::getRefPoints() const {
  return RS_VectorSolutions(getControlPoints());
}
// the nearest of the reference points above, not of the ends of the drawn lines, which moveRef() does not move
RS_Vector RS_Spline::doGetNearestRef(const RS_Vector &coord, double *dist) const {
  return RS_Entity::doGetNearestRef(coord, dist);
}

RS_Vector RS_Spline::doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const {
    return RS_Entity::doGetNearestSelectedRef(coord, dist);
}

/** Update approximation */
void RS_Spline::update() {
  clear();
  if (!validate()) {
      return;
  }
  std::vector<std::vector<RS_Vector>> components;
  fillDisplayComponents(components);

  size_t segmentCount = 0;
  for (const auto& component : components) {
      if (component.size() > 1) {
          segmentCount += component.size() - 1;
      }
  }

  // A wrapped spline may close at the parameter-domain seam. Connect only
  // endpoints that agree to floating-point evaluation precision; the closed
  // flag alone must not create a chord across an unrelated component gap.
  if (isClosed() && !components.empty() && !components.front().empty() &&
      !components.back().empty()) {
      const RS_Vector first = components.front().front();
      const RS_Vector last = components.back().back();
      const double seamGap = first.distanceTo(last);
      const double seamTolerance = evaluationSeamTolerance(
          m_data.controlPoints, first, last);
      if (std::isfinite(seamGap) && seamGap > 0.0 && seamGap <= seamTolerance &&
          segmentCount < g_maximumDisplaySegments) {
          components.back().push_back(first);
          ++segmentCount;
      }
  }

  for (const auto& component : components) {
      for (size_t i = 0; i + 1 < component.size(); ++i) {
          // A new entity takes the current layer and pen. Cleared, so that the
          // line follows the spline's, whatever is current when it is rebuilt.
          auto *line = new RS_Line(this, component[i], component[i + 1]);
          line->setLayer(nullptr);
          line->setPen(RS_Pen(RS2::FlagInvalid));
          addEntity(line);
      }
  }
}

void RS_Spline::fillDisplayComponents(
    std::vector<std::vector<RS_Vector>> &components) const {
  components.clear();
  double t0 = 0.0;
  double t1 = 0.0;
  const std::vector<double> breaks = getBreakParameters();
  if (!getParameterDomain(t0, t1) || breaks.size() < 2) {
    return;
  }
  const size_t spanCount = breaks.size() - 1;
  if (spanCount == 0 || spanCount > g_maximumDisplaySegments) {
    return;
  }
  const double domainLength = t1 - t0;
  if (!std::isfinite(domainLength) || !(domainLength > 0.0)) {
    return;
  }

  RS_Vector lo = m_data.controlPoints.empty() ? RS_Vector{} : m_data.controlPoints.front();
  RS_Vector hi = lo;
  for (const RS_Vector &v : m_data.controlPoints) {
    lo = RS_Vector::minimum(lo, v);
    hi = RS_Vector::maximum(hi, v);
  }
  const double tolerance = g_displayRelativeTolerance * lo.distanceTo(hi);
  const auto &U = m_data.knotslist;
  const std::vector<size_t> multiplicity = breakMultiplicities(U, breaks);
  components.reserve(spanCount);

  const auto appendSpan = [&](const size_t k, const size_t segmentCount) {
    const double a = breaks[k];
    const double b = breaks[k + 1];
    LC_CurveJet start;
    if (!tryEvaluateJet(a, LC_CurveEvaluationSide::Right, start)) {
      return false;
    }
    if (components.empty()) {
      components.emplace_back();
      components.back().push_back(start.point);
    } else if (k > 0) {
      bool gap = false;
      if (multiplicity[k] > m_data.degree + 1 ||
          (multiplicity[k] == m_data.degree + 1 &&
           !fullKnotHasGap(m_data, a, gap))) {
        return false;
      }
      if (gap || (multiplicity[k] >= m_data.degree &&
                  start.point != components.back().back())) {
        components.emplace_back();
        components.back().push_back(start.point);
      }
    }
    for (size_t i = 1; i <= segmentCount; ++i) {
      const bool end = i == segmentCount;
      const double t = end ? b : a + (b - a) * static_cast<double>(i) /
                                             static_cast<double>(segmentCount);
      LC_CurveJet jet;
      if (!tryEvaluateJet(t, end ? LC_CurveEvaluationSide::Left
                                 : LC_CurveEvaluationSide::Interior,
                         jet)) {
        return false;
      }
      components.back().push_back(jet.point);
    }
    return true;
  };

  const auto uniformFallback = [&] {
    components.clear();
    components.reserve(spanCount);
    const size_t segmentBudget = std::max<size_t>(
        static_cast<size_t>(g_minimumDisplaySegments), spanCount);
    size_t segmentsUsed = 0;
    for (size_t k = 0; k < spanCount; ++k) {
      const size_t remainingSpans = spanCount - k - 1;
      const size_t available = segmentBudget - segmentsUsed - remainingSpans;
      const double share = std::ceil(
          static_cast<double>(segmentBudget) * (breaks[k + 1] - breaks[k]) /
          domainLength);
      // Saturate in floating point before conversion: a finite value can
      // still exceed the representable range of size_t.
      const size_t requested = std::isfinite(share) && share < static_cast<double>(available)
          ? std::max<size_t>(1, static_cast<size_t>(share))
          : available;
      const size_t count = std::min(available, requested);
      if (!appendSpan(k, count)) {
        components.clear();
        return false;
      }
      segmentsUsed += count;
    }
    return true;
  };

  if (!std::isfinite(tolerance) || !(tolerance > 0.0)) {
    (void)uniformFallback();
    return;
  }

  // Refine each knot span while reserving one segment for every remaining
  // span. Breaks remain component boundaries regardless of tessellation.
  size_t segmentsUsed = 0;
  for (size_t k = 0; k + 1 < breaks.size(); ++k) {
    const double a = breaks[k];
    const double b = breaks[k + 1];
    LC_CurveJetBounds bounds;
    if (!tryBoundJet(a, b, bounds)) {
      (void)uniformFallback();
      return;
    }
    const double bend = std::hypot(std::max(std::abs(bounds.ddx.lo()), std::abs(bounds.ddx.hi())),
                                   std::max(std::abs(bounds.ddy.lo()), std::abs(bounds.ddy.hi())));
    if (!std::isfinite(bend)) {
      (void)uniformFallback();
      return;
    }
    const double share = std::ceil(g_minimumDisplaySegments * (b - a) / domainLength);
    const double needed = std::ceil((b - a) * std::sqrt(bend / (8.0 * tolerance)));
    const size_t remainingSpans = spanCount - k - 1;
    const size_t available = g_maximumDisplaySegments - segmentsUsed - remainingSpans;
    const double requested = std::max({1.0, share, needed});
    const size_t count = !std::isfinite(requested) || requested >= static_cast<double>(available)
        ? available
        : static_cast<size_t>(requested);
    if (!appendSpan(k, count)) {
      (void)uniformFallback();
      return;
    }
    segmentsUsed += count;
  }
}

/** Stroke points */
void RS_Spline::fillStrokePoints(const int segments, std::vector<RS_Vector> &points) const {
  const auto &kv = m_data.knotslist;
  const double tmin = kv[m_data.degree];
  // Fixed: correct tmax that works for both open and wrapped-closed splines
  const double tmax = m_data.knotslist[m_data.knotslist.size() - m_data.degree - 1];
  const double step = (tmax - tmin) / segments;
  for (int i = 0; i <= segments; ++i) {
      points.push_back(getPointAt(tmin + i * step));
  }
}

/** Endpoints (invalid if closed) */
RS_Vector RS_Spline::getStartpoint() const {
  double t0 = 0.0;
  double t1 = 0.0;
  LC_CurveJet jet;
  if (isClosed() || !getParameterDomain(t0, t1) ||
      !tryEvaluateJet(t0, LC_CurveEvaluationSide::Right, jet)) {
    return RS_Vector(false);
  }
  return jet.point;
}

RS_Vector RS_Spline::getEndpoint() const {
  double t0 = 0.0;
  double t1 = 0.0;
  LC_CurveJet jet;
  if (isClosed() || !getParameterDomain(t0, t1) ||
      !tryEvaluateJet(t1, LC_CurveEvaluationSide::Left, jet)) {
    return RS_Vector(false);
  }
  return jet.point;
}

/** Nearest (invalid overrides) */
RS_Vector RS_Spline::doGetNearestEndpoint(const RS_Vector &coord, double *dist, RS_Entity** entity) const {
  if (dist != nullptr) {
    *dist = RS_MAXDOUBLE;
  }
  const RS_Vector start = getStartpoint();
  const RS_Vector end = getEndpoint();
  if (!start.valid || !end.valid) {
    return RS_Vector(false); // closed or not a curve: no endpoints
  }
  const double toStart = coord.distanceTo(start);
  const double toEnd = coord.distanceTo(end);
  RS_Vector nearest = (toStart <= toEnd) ? start : end;
  double nearestDistance = std::min(toStart, toEnd);
  // and its corners: where a knot of full multiplicity breaks the tangent, as
  // at the vertices of an offset polyline
  const std::vector<double> breaks = getBreakParameters();
  const std::vector<size_t> multiplicity = breakMultiplicities(m_data.knotslist, breaks);
  for (size_t k = 1; k + 1 < breaks.size(); ++k) {
    if (multiplicity[k] < m_data.degree) {
      continue;
    }
    LC_CurveJet before;
    LC_CurveJet after;
    if (!tryEvaluateJet(breaks[k], LC_CurveEvaluationSide::Left, before) ||
        !tryEvaluateJet(breaks[k], LC_CurveEvaluationSide::Right, after)) {
      continue;
    }
    const double turn = std::atan2(std::abs(before.first.x * after.first.y - before.first.y * after.first.x),
                                   RS_Vector::dotP(before.first, after.first));
    if (!(turn > RS_TOLERANCE_ANGLE)) {
      continue; // smooth, or no tangent to compare
    }
    const double distance = coord.distanceTo(before.point);
    if (distance < nearestDistance) {
      nearest = before.point;
      nearestDistance = distance;
    }
  }
  if (dist != nullptr) {
    *dist = nearestDistance;
  }
  if (entity != nullptr) {
    *entity = const_cast<RS_Spline *>(this);
  }
  return nearest;
}
RS_Vector RS_Spline::doGetNearestCenter(const RS_Vector &, double *, RS_Entity**) const {
  return RS_Vector(false);
}
const RS_Spline::ArcLengthTable &RS_Spline::arcLengthTable() const {
  const std::uint64_t fingerprint = geometryFingerprint(m_data);
  if (!m_arcLengthBuilt || fingerprint != m_arcLengthFor) {
    m_arcLength = ArcLengthTable{};
    if (!buildArcLengthTable(*this, m_arcLength)) {
      m_arcLength = ArcLengthTable{}; // no table: t stays empty
    }
    m_arcLengthFor = fingerprint;
    m_arcLengthBuilt = true;
  }
  return m_arcLength;
}

RS_Vector RS_Spline::doGetNearestMiddle(const RS_Vector &coord, double *dist, const int middlePoints) const {
  if (dist != nullptr) {
    *dist = RS_MAXDOUBLE;
  }
  // the points dividing an open curve into middlePoints + 1 parts of equal length
  if (isClosed() || middlePoints < 1) {
    return RS_Vector(false);
  }
  const ArcLengthTable &table = arcLengthTable();
  if (table.t.size() < 2) {
    return RS_Vector(false);
  }
  const double total = table.length.back();
  RS_Vector best(false);
  double bestDistance = RS_MAXDOUBLE;
  for (int k = 1; k <= middlePoints; ++k) {
    const RS_Vector p = getPointAt(parameterAtLength(*this, table, total * k / (middlePoints + 1)));
    if (p.valid && coord.distanceTo(p) < bestDistance) {
      bestDistance = coord.distanceTo(p);
      best = p;
    }
  }
  if (dist != nullptr && best.valid) {
    *dist = bestDistance;
  }
  return best;
}
RS_Vector RS_Spline::doGetNearestDist(const double distance, const RS_Vector &coord, double *dist) const {
  if (dist != nullptr) {
    *dist = RS_MAXDOUBLE;
  }
  // the point that far along the curve from the end nearer to coord
  const RS_Vector start = getStartpoint();
  const RS_Vector end = getEndpoint();
  if (!start.valid || !end.valid || !std::isfinite(distance)) {
    return RS_Vector(false);
  }
  const ArcLengthTable &table = arcLengthTable();
  if (table.t.size() < 2) {
    return RS_Vector(false);
  }
  const double total = table.length.back();
  if (distance < 0.0 || distance > total) {
    return RS_Vector(false);
  }
  const bool fromStart = coord.distanceTo(start) <= coord.distanceTo(end);
  const RS_Vector p = getPointAt(parameterAtLength(*this, table, fromStart ? distance : total - distance));
  if (dist != nullptr && p.valid) {
    *dist = coord.distanceTo(p);
  }
  return p;
}

/** Transformations
 * Each transforms the control and fit points, then update() rebuilds the lines the spline is drawn,
 * hit-tested and bounded by; transforming the points alone left those lines where they were.
 * Copy vector arguments because they may alias points that change in the loops below.
 */
void RS_Spline::move(const RS_Vector &offset) {
  if (!tryMove(offset))
    RS_DEBUG->print(RS_Debug::D_WARNING, "Spline move refused: invalid or unrepresentable geometry");
}

bool RS_Spline::tryMove(const RS_Vector &offset) {
  if (rtti() == RS2::EntityOffsetCurve || !offset.valid ||
      !std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z)) return false;
  // The argument can alias a control or fit point: retain the exact value
  // while preflighting and applying the same additions to every stored point.
  const RS_Vector displacement = offset;
  const auto finiteMoved = [&](const RS_Vector &point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
           std::isfinite(point.x + displacement.x) &&
           std::isfinite(point.y + displacement.y) &&
           std::isfinite(point.z + displacement.z);
  };
  if (!std::all_of(m_data.controlPoints.begin(), m_data.controlPoints.end(), finiteMoved) ||
      !std::all_of(m_data.fitPoints.begin(), m_data.fitPoints.end(), finiteMoved)) return false;
  // A finite translation can round distinct neighboring controls or fit
  // samples onto the same coordinate even when the overall net remains
  // nonconstant. Refuse this loss conservatively: a repeated pair that was
  // already coincident remains admissible, including weighted controls.
  // Comparing adjacent pairs is linear and also detects complete collapse;
  // it does not certify every possible change in the curve under rounding.
  const auto collapsesAdjacentPair = [&](const std::vector<RS_Vector> &points) {
    for (size_t i = 1; i < points.size(); ++i) {
      const RS_Vector &a = points[i - 1], &b = points[i];
      const bool distinct = a.x != b.x || a.y != b.y || a.z != b.z;
      if (distinct && a.x + displacement.x == b.x + displacement.x &&
          a.y + displacement.y == b.y + displacement.y &&
          a.z + displacement.z == b.z + displacement.z) return true;
    }
    return false;
  };
  if (collapsesAdjacentPair(m_data.controlPoints) ||
      collapsesAdjacentPair(m_data.fitPoints)) return false;
  // Build the entire replacement before changing the source. A finite control
  // net can still make display evaluation fail after translation; publishing
  // the coordinates first would then silently erase the old displayed curve.
  if (!isOwner()) return false;
  std::optional<RS_EntityContainer::OwnedReplacement> notification;
  try {
    const bool preserveFitDefinition = hasCurrentFitDefinition();
    RS_Spline prepared(nullptr, RS_SplineData{});
    prepared.m_data = m_data;
    for (auto &cp : prepared.m_data.controlPoints) cp += displacement;
    for (auto &fp : prepared.m_data.fitPoints) fp += displacement;
    if (preserveFitDefinition) prepared.bindFitDefinitionToCurrentData();
    else {
      prepared.m_fitDefinitionBound = false;
      prepared.m_fitDefinitionFingerprint = 0;
    }
    prepared.update();
    if (count() > 0 && prepared.count() == 0) return false;
    const auto finitePoint = [](const RS_Vector &point) {
      return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
             std::isfinite(point.z);
    };
    for (const RS_Entity *child : prepared) {
      const auto *line = dynamic_cast<const RS_Line *>(child);
      if (!line || line->getParent() != &prepared || !finitePoint(line->getStartpoint()) ||
          !finitePoint(line->getEndpoint())) return false;
    }
    if (prepared.count() > 0 &&
        (!finitePoint(prepared.getMin()) || !finitePoint(prepared.getMax()))) return false;
    // An identity still undergoes the same ownership and detached-display
    // validation, but must not retire selected children or rewrite exact data.
    if (displacement.x == 0.0 && displacement.y == 0.0 && displacement.z == 0.0)
      return true;
    notification.emplace(replacePreparedSpline(prepared));
  } catch (const std::bad_alloc &) {
    return false;
  } catch (const std::length_error &) {
    return false;
  } catch (const std::invalid_argument &) {
    return false;
  }
  // Selection observers run only after the complete replacement is published.
  // Do not access this object after the callback; it may destroy the source.
  notification->notify();
  return true;
}

void RS_Spline::rotate(const RS_Vector &center, const double angle) {
  if (!tryRotate(center, angle))
    RS_DEBUG->print(RS_Debug::D_WARNING, "Spline rotation refused: invalid geometry or unrepresentable fit tolerance");
}

void RS_Spline::rotate(const RS_Vector &center, const RS_Vector &angleVector) {
  if (!tryRotate(center, angleVector))
    RS_DEBUG->print(RS_Debug::D_WARNING, "Spline rotation refused: invalid geometry or unrepresentable fit tolerance");
}

bool RS_Spline::tryRotate(const RS_Vector &center, const double angle) {
  if (rtti() == RS2::EntityOffsetCurve || !std::isfinite(angle)) return false;
  if (angle == 0.0) return true;
  return tryRotate(center, RS_Vector{angle});
}

bool RS_Spline::tryRotate(const RS_Vector &center, const RS_Vector &angleVector) {
  if (rtti() == RS2::EntityOffsetCurve || !center.valid || !angleVector.valid ||
      !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
      !std::isfinite(angleVector.x) || !std::isfinite(angleVector.y)) return false;
  if (angleVector.x == 1.0 && angleVector.y == 0.0) return true;
  // Copy the arguments because either can alias source geometry. Preflight
  // the same represented transform before any source field is changed.
  const RS_Vector pivot = center, rotation = angleVector;
  const auto finite = [](const RS_Vector &point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
  };
  const auto finiteRotated = [&](const RS_Vector &point, const RS_Vector &origin) {
    if (!finite(point)) return false;
    RS_Vector transformed = point;
    transformed.rotate(origin, rotation);
    return finite(transformed);
  };
  if (!std::all_of(m_data.controlPoints.begin(), m_data.controlPoints.end(),
                   [&](const RS_Vector &p) { return finiteRotated(p, pivot); }) ||
      !std::all_of(m_data.fitPoints.begin(), m_data.fitPoints.end(),
                   [&](const RS_Vector &p) { return finiteRotated(p, pivot); }) ||
      !finiteRotated(m_data.fitStartTangent, RS_Vector{0.0, 0.0, 0.0}) ||
      !finiteRotated(m_data.fitEndTangent, RS_Vector{0.0, 0.0, 0.0})) return false;
  const bool preserveFitDefinition = hasCurrentFitDefinition();
  double fitTolerance = m_data.fitTolerance;
  if ((!m_data.fitPoints.empty() || m_data.fitTangentsConstrained) &&
      std::isfinite(fitTolerance) && fitTolerance > 0.0) {
    try {
      if (!LC_ScaledTolerance::rotationToleranceOutward(fitTolerance, rotation.x, rotation.y)) return false;
    } catch (const std::bad_alloc &) {
      return false;
    } catch (const std::length_error &) {
      return false;
    }
  }
  for (auto &cp : m_data.controlPoints) cp.rotate(pivot, rotation);
  for (auto &fp : m_data.fitPoints) fp.rotate(pivot, rotation);
  m_data.fitStartTangent.rotate(RS_Vector{0.0, 0.0, 0.0}, rotation);
  m_data.fitEndTangent.rotate(RS_Vector{0.0, 0.0, 0.0}, rotation);
  m_data.fitTolerance = fitTolerance;
  updateFitDefinitionFreshnessAfterTransform(preserveFitDefinition);
  update();
  return true;
}

void RS_Spline::scale(const RS_Vector &center, const RS_Vector &factor) {
  (void)tryScale(center, factor);
}

bool RS_Spline::tryScale(const RS_Vector &center, const RS_Vector &factor) {
  // A native offset has its own certificate-preserving transform path.
  if (rtti() == RS2::EntityOffsetCurve) return false;
  const bool preserveFitDefinition = hasCurrentFitDefinition();
  const RS_Vector pivot = center, scaling = factor;
  double fitTolerance = m_data.fitTolerance;
  // The XY operator norm of a diagonal scale is max(|x|, |y|). Stage the
  // distance tolerance before touching geometry so callers can detect an
  // unrepresentable result without seeing a partial transform.
  const double magnitude = std::max(std::abs(scaling.x), std::abs(scaling.y));
  if ((!m_data.fitPoints.empty() || m_data.fitTangentsConstrained) &&
      std::isfinite(fitTolerance) && fitTolerance > 0.0 &&
      std::isfinite(scaling.x) && std::isfinite(scaling.y) && magnitude > 0.0) {
    try {
      if (!LC_ScaledTolerance::scaleToleranceOutward(fitTolerance, magnitude))
        return false;
    } catch (const std::bad_alloc &) {
      return false;
    } catch (const std::length_error &) {
      return false;
    }
  }
  for (auto &cp : m_data.controlPoints) {
      cp.scale(pivot, scaling);
  }
  for (auto &fp : m_data.fitPoints) {
      fp.scale(pivot, scaling);
  }
  transformTangentByScale(m_data.fitStartTangent, scaling);
  transformTangentByScale(m_data.fitEndTangent, scaling);
  m_data.fitTolerance = fitTolerance;
  updateFitDefinitionFreshnessAfterTransform(preserveFitDefinition);
  update();
  return true;
}

RS_Entity &RS_Spline::shear(const double k) {
  if (!tryShear(k))
    RS_DEBUG->print(RS_Debug::D_WARNING, "Spline shear refused: invalid geometry or unrepresentable fit tolerance");
  return *this;
}

bool RS_Spline::tryShear(const double k) {
  if (rtti() == RS2::EntityOffsetCurve || !std::isfinite(k)) return false;
  if (k == 0.0) return true;
  // Validate all transformed coordinates before changing the source. Shear
  // uses x += k*y, including on fit tangents; finite inputs can still overflow.
  const auto finiteAfterShear = [k](const RS_Vector &point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
           std::isfinite(point.x + k * point.y);
  };
  if (!std::all_of(m_data.controlPoints.begin(), m_data.controlPoints.end(), finiteAfterShear) ||
      !std::all_of(m_data.fitPoints.begin(), m_data.fitPoints.end(), finiteAfterShear) ||
      !finiteAfterShear(m_data.fitStartTangent) || !finiteAfterShear(m_data.fitEndTangent)) return false;
  const bool preserveFitDefinition = hasCurrentFitDefinition();
  double fitTolerance = m_data.fitTolerance;
  if ((!m_data.fitPoints.empty() || m_data.fitTangentsConstrained) &&
      std::isfinite(fitTolerance) && fitTolerance > 0.0 && std::isfinite(k)) {
    try {
      if (!LC_ScaledTolerance::shearToleranceOutward(fitTolerance, k)) return false;
    } catch (const std::bad_alloc &) {
      return false;
    } catch (const std::length_error &) {
      return false;
    }
  }
  for (auto &cp : m_data.controlPoints) {
      cp.shear(k);
  }
  for (auto &fp : m_data.fitPoints) {
      fp.shear(k);
  }
  m_data.fitStartTangent.shear(k);
  m_data.fitEndTangent.shear(k);
  m_data.fitTolerance = fitTolerance;
  updateFitDefinitionFreshnessAfterTransform(preserveFitDefinition);
  update();
  return true;
}

void RS_Spline::mirror(const RS_Vector &a1, const RS_Vector &a2) {
  const bool preserveFitDefinition = hasCurrentFitDefinition();
  const RS_Vector first = a1, second = a2;
  for (auto &cp : m_data.controlPoints) {
      cp.mirror(first, second);
  }
  for (auto &fp : m_data.fitPoints) {
      fp.mirror(first, second);
  }
  transformTangentByMirror(m_data.fitStartTangent, first, second);
  transformTangentByMirror(m_data.fitEndTangent, first, second);
  updateFitDefinitionFreshnessAfterTransform(preserveFitDefinition);
  update();
}

void RS_Spline::moveRef(const RS_Vector &ref, const RS_Vector &offset) {
  // The reference points are the control points. Moving the ends of the drawn lines instead, as the
  // container does, left the control points in place and lasted only until the lines were rebuilt.
  // Callers may pass points belonging to this spline; do not invalidate or
  // change the arguments while iterating over the control array.
  const RS_Vector reference = ref;
  const RS_Vector delta = offset;
  bool moved = false;
  bool changed = false;
  for (size_t i = 0; i < getUnwrappedSize(); ++i) {
      RS_Vector &point = m_data.controlPoints[i];
      if (std::abs(point.x - reference.x) < 1.0e-4 && std::abs(point.y - reference.y) < 1.0e-4) {
          const RS_Vector before = point;
          point.move(delta);
          moved = true;
          changed = changed || !samePointBits(point, before);
      }
  }
  if (!moved) {
      return;
  }
  if (!changed) {
      update();
      return;
  }
  m_data.clearFitDefinition();
  if (isClosed()) {
      updateControlAndWeightWrapping();
  }
  update();
}

/** Revert direction */
void RS_Spline::revertDirection() {
  const bool preserveFitDefinition = hasCurrentFitDefinition();
  // The reversed curve runs over the mirrored parameter t' = U[0] + U[m] - t.
  // Reversing a knot vector alone leaves it decreasing, which no spline accepts.
  auto mirror = [](std::vector<double> &knots) {
    if (knots.empty()) {
      return;
    }
    const double sum = knots.front() + knots.back();
    std::reverse(knots.begin(), knots.end());
    for (double &k : knots) {
      k = sum - k;
    }
  };
  // Reversing the whole control array keeps a wrapped closed spline wrapped:
  // its first and last degree entries still repeat each other.
  std::reverse(m_data.controlPoints.begin(), m_data.controlPoints.end());
  std::reverse(m_data.weights.begin(), m_data.weights.end());
  std::reverse(m_data.fitPoints.begin(), m_data.fitPoints.end());
  std::swap(m_data.fitStartTangent, m_data.fitEndTangent);
  m_data.fitStartTangent *= -1.0;
  m_data.fitEndTangent *= -1.0;
  mirror(m_data.knotslist);
  mirror(m_data.savedOpenKnots);
  updateFitDefinitionFreshnessAfterTransform(preserveFitDefinition);
  update();
}

std::vector<RS_Entity *> RS_Spline::createOffset(const RS_Vector &coord, const double &distance) const {
  return LC_CurveOffset::createLegacyOffset(*this, coord, distance);
}

/** Draw */
void RS_Spline::draw(RS_Painter *painter) { RS_EntityContainer::draw(painter); }

/** Accessors */
std::vector<RS_Vector> RS_Spline::getControlPoints() const {
  return getUnwrappedControlPoints();
}
std::vector<double> RS_Spline::getWeights() const {
  return getUnwrappedWeights();
}
double RS_Spline::getWeight(const size_t i) const {
  return i < m_data.weights.size() ? m_data.weights[i] : 1.0;
}

/** Add control point */
void RS_Spline::addControlPoint(const RS_Vector &v, const double w) {
  m_data.clearFitDefinition();
  const RS_SplineData::SplineType newType = m_data.type;
  changeType(RS_SplineData::SplineType::Standard);
  addControlPointRaw(v, w);
  const size_t n = m_data.controlPoints.size();
  if (n >= m_data.degree + 1) {
    if (m_data.knotslist.empty()) {
      m_data.knotslist =
          LC_SplineHelper::generateOpenUniformKnotVector(n, m_data.degree + 1);
    } else {
        LC_SplineHelper::extendKnotVector(m_data.knotslist);
    }
    LC_SplineHelper::ensureMonotonic(m_data.knotslist);
  }
  changeType(newType);
  calculateBorders();
  update();
}

void RS_Spline::addControlPointRaw(const RS_Vector &v, const double w) {
  m_data.controlPoints.push_back(v);
  m_data.weights.push_back(w);
}

/** Remove last */
void RS_Spline::removeLastControlPoint() {
  if (!m_data.controlPoints.empty()) {
    m_data.clearFitDefinition();
    m_data.controlPoints.pop_back();
    m_data.weights.pop_back();
  }
  if (isClosed()) {
      updateControlAndWeightWrapping();
  }
  update();
}

/** Set weights/control/knots */
void RS_Spline::setWeight(const size_t i, const double w) {
  if (i < m_data.weights.size()) {
    if (sameDoubleBits(m_data.weights[i], w)) {
      update();
      return;
    }
    m_data.clearFitDefinition();
    m_data.weights[i] = w;
    if (isClosed()) {
        updateControlAndWeightWrapping();
    }
    // fixme - is it really necessary? That might be not good for bulk update, probably call update explicitly once after all modifications?
    // after all, this instance of entity will go to undoable and the clone will be added into the document - so probably update should be
    // called on clone later?
    update();
  }
}
void RS_Spline::setWeights(const std::vector<double> &w) {
  if (sameNumberBits(m_data.weights, w)) {
    update();
    return;
  }
  // Stage the new values before touching either the net or its fit intent.
  // The caller may pass m_data.weights itself.
  auto replacement = w;
  m_data.weights.swap(replacement);
  m_data.clearFitDefinition();
  if (isClosed()) {
      updateControlAndWeightWrapping();
  }
  update(); // fixme - is it really necessary? That might be not good for bulk update, probably call update explicitly once after all modifications?
}
void RS_Spline::setControlPoint(const size_t i, const RS_Vector &v) {
  if (i < m_data.controlPoints.size()) {
    // v can refer to a fit point, which invalidation will erase.
    const RS_Vector value = v;
    if (samePointBits(m_data.controlPoints[i], value)) {
      update();
      return;
    }
    m_data.clearFitDefinition();
    m_data.controlPoints[i] = value;
    if (isClosed()) {
        updateControlAndWeightWrapping();
    }
    update();  // fixme - is it really necessary? That might be not good for bulk update, probably call update explicitly once after all modifications?
  }
}
void RS_Spline::setKnot(const size_t i, const double k) {
  if (i >= m_data.knotslist.size()) {
    return;
  }
  if (sameDoubleBits(m_data.knotslist[i], k)) {
    update();
    return;
  }

  if (!isClosed()) {
    auto knots = m_data.knotslist;
    knots[i] = k;
    setKnotVector(knots);
    return;
  }

  // A WrappedClosed knot is addressed in the stored vector. Never normalize a
  // caller's edit: repeated knots are meaningful, and the final 2p knots may
  // belong to a noncanonical but valid source representation.
  if (!validate() || !hasFiniteSplineData(m_data) ||
      !std::is_sorted(m_data.knotslist.begin(), m_data.knotslist.end()))
    return;

  std::optional<RS_EntityContainer::OwnedReplacement> notification;
  try {
    RS_SplineData candidateData = m_data;
    const bool periodicKnots = isPeriodicKnotExtension(m_data);
    const size_t periodKnotCount = getUnwrappedSize();
    if (periodicKnots && periodKnotCount > 0) {
      const size_t cycles = i / periodKnotCount;
      const size_t phase = i % periodKnotCount;
      const double delta = k - m_data.knotslist[i];
      if (!std::isfinite(delta)) return;
      if (phase == 0 && cycles > 0) {
        // Editing a repeated period boundary changes the period. Shift each
        // later period by the accumulated change so the entire stored vector
        // remains a periodic extension.
        const double periodDelta = delta / static_cast<double>(cycles);
        if (!std::isfinite(periodDelta)) return;
        for (size_t index = 0; index < candidateData.knotslist.size(); ++index) {
          const double replacement =
              m_data.knotslist[index] +
              static_cast<double>(index / periodKnotCount) * periodDelta;
          if (!std::isfinite(replacement)) return;
          candidateData.knotslist[index] = replacement;
        }
      } else if (phase == 0) {
        // Moving the first period boundary translates its repeated copies
        // while leaving the period length unchanged.
        for (size_t index = 0; index < candidateData.knotslist.size();
             index += periodKnotCount) {
          const double replacement = m_data.knotslist[index] + delta;
          if (!std::isfinite(replacement)) return;
          candidateData.knotslist[index] = replacement;
        }
      } else {
        // A non-boundary knot has the same offset in every repeated period.
        for (size_t index = phase; index < candidateData.knotslist.size();
             index += periodKnotCount) {
          const double replacement = m_data.knotslist[index] + delta;
          if (!std::isfinite(replacement)) return;
          candidateData.knotslist[index] = replacement;
        }
      }
    } else {
      candidateData.knotslist[i] = k;
    }
    candidateData.knotslist[i] = k;

    if (!std::all_of(candidateData.knotslist.begin(),
                     candidateData.knotslist.end(),
                     [](const double knot) { return std::isfinite(knot); }) ||
        !std::is_sorted(candidateData.knotslist.begin(),
                        candidateData.knotslist.end()))
      return;
    candidateData.clearFitDefinition();

    RS_Spline prepared(nullptr, candidateData);
    if (!prepared.validate() ||
        (periodicKnots && !isPeriodicKnotExtension(prepared.getData())))
      return;
    const std::optional<bool> previousSeam = geometricSeamStatus(*this);
    const std::optional<bool> candidateSeam = geometricSeamStatus(prepared);
    if (!previousSeam || !candidateSeam || previousSeam != candidateSeam)
      return;
    if (count() > 0 && prepared.count() == 0) return;
    notification.emplace(replacePreparedSpline(prepared));
  } catch (const std::bad_alloc &) {
    return;
  } catch (const std::length_error &) {
    return;
  }
  notification->notify();
}

/** Insert/remove control point */
void RS_Spline::insertControlPoint(const size_t i, const RS_Vector &v, const double w, const bool preserve) {
  m_data.clearFitDefinition();
  m_data.controlPoints.insert(m_data.controlPoints.begin() + i, v);
  m_data.weights.insert(m_data.weights.begin() + i, w);
  if (!preserve) {
      m_data.knotslist.clear();
  }
  if (isClosed()) {
      updateControlAndWeightWrapping();
  }
  update();
}

void RS_Spline::removeControlPoint(const size_t i) {
  if (i < m_data.controlPoints.size()) {
    m_data.clearFitDefinition();
    m_data.controlPoints.erase(m_data.controlPoints.begin() + i);
    m_data.weights.erase(m_data.weights.begin() + i);
    m_data.knotslist.clear();
  }
  if (isClosed()) {
      updateControlAndWeightWrapping();
  }
  update();
}

/** Knot vector access */
std::vector<double> RS_Spline::getKnotVector() const {
  return getUnwrappedKnotVector();
}
void RS_Spline::setKnotVector(const std::vector<double> &k) {
  if (!std::all_of(k.begin(), k.end(), [](const double knot) {
        return std::isfinite(knot);
      }) || !std::is_sorted(k.begin(), k.end())) {
      RS_DEBUG->print(RS_Debug::D_WARNING, "invalid knot vector");
      return;
  }
  if (sameNumberBits(m_data.knotslist, k)) {
    update();
    return;
  }

  auto originalKnots = k;
  m_data.knotslist.swap(originalKnots);
  bool valid = false;
  try {
    if (isClosed()) updateKnotWrapping();
    valid = validate();
  } catch (...) {
    m_data.knotslist.swap(originalKnots);
    throw;
  }
  if (!valid) {
      RS_DEBUG->print(RS_Debug::D_WARNING, "invalid knot vector");
      m_data.knotslist.swap(originalKnots);
      return;
  }
  if (!sameNumberBits(m_data.knotslist, originalKnots)) m_data.clearFitDefinition();
  update();
}

/** Knot generators */
std::vector<double> RS_Spline::knot(const size_t num, const size_t order) const {
  return LC_SplineHelper::knot(num, order);
}
std::vector<double> RS_Spline::openUniformKnot(const size_t num, const size_t order) const {
  return LC_SplineHelper::generateOpenUniformKnotVector(num, order);
}
std::vector<double> RS_Spline::knotu(const size_t num, const size_t order) const {
  return LC_SplineHelper::convertOpenToClosedKnotVector(
      openUniformKnot(num, order), num, order - 1);
}

/** Rational B-spline point generation */
void RS_Spline::rbspline(const size_t npts, const size_t k, const size_t numPoints,
                         const std::vector<RS_Vector> &b,
                         const std::vector<double> &h,
                         std::vector<RS_Vector> &p) const {
  const int nplusc = npts + k;
  std::vector<double> x(nplusc, 0.0);
  for (int i = 1; i < nplusc; ++i) {
      x[i] = (i >= static_cast<int>(k) && i <= static_cast<int>(npts))
                 ? x[i - 1] + 1.0
                 : x[i - 1];
  }
  double t = 0.0;
  const double step = x.back() / numPoints;
  for (int idx = 1; idx <= static_cast<int>(numPoints); ++idx) {
    if (x.back() - t < g_knotTolerance) {
        t = x.back() - g_knotTolerance;
    }
    auto nb = rbasis(k, t, npts, x, h);
    RS_Vector pt(0.0, 0.0);
    for (int i = 0; i < static_cast<int>(npts); ++i) {
        pt += b[i] * nb[i];
    }
    p.push_back(pt);
    t += step;
  }
}

void RS_Spline::rbsplinu(const size_t npts, const size_t k, const size_t numPoints,
                         const std::vector<RS_Vector> &b,
                         const std::vector<double> &h,
                         std::vector<RS_Vector> &p) const {
  const int nplusc = npts + k;
  std::vector<double> x(nplusc, 0.0);
  for (int i = 1; i < nplusc; ++i) {
      x[i] = x[i - 1] + 1.0;
  }
  double t = k - 1, step = static_cast<double>(npts) / numPoints;
  for (int idx = 1; idx <= static_cast<int>(numPoints); ++idx) {
    if (x.back() - t < g_knotTolerance) {
        t = x.back() - g_knotTolerance;
    }
    auto nb = rbasis(k, t, npts, x, h);
    RS_Vector pt(0.0, 0.0);
    for (int i = 0; i < static_cast<int>(npts); ++i) {
        pt += b[i] * nb[i];
    }
    p.push_back(pt);
    t += step;
  }
}

/** Wrapped check */
bool RS_Spline::hasWrappedControlPoints() const {
  const size_t s = m_data.controlPoints.size();
  const size_t deg = m_data.degree;
  if (s <= deg || m_data.weights.size() != s) {
      return false;
  }
  for (size_t i = 0; i < deg; ++i) {
    if (m_data.controlPoints[s - deg + i] != m_data.controlPoints[i]) {
        return false;
    }
  }
  for (size_t i = 0; i < deg; ++i) {
    if (!RS_Math::equal(m_data.weights[s - deg + i], m_data.weights[i],
                        RS_TOLERANCE)) {
        return false;
    }
  }
  return true;
}

/** Output */
std::ostream &operator<<(std::ostream &os, const RS_Spline &l) {
  os << "RS_Spline: " << l.getData();
  return os;
}

/** Derivative zeros */
std::vector<double> RS_Spline::findDerivativeZeros(const bool isX) const {
  std::vector<double> zeros;
  const std::vector<double> breaks = getBreakParameters();
  if (breaks.size() < 2) {
    return zeros;
  }

  // The derivative component on the span being searched: at a break it takes the
  // limit from inside that span, since it may jump there. NaN on failure.
  auto derivative = [this, isX](const double t, const LC_CurveEvaluationSide side) {
    LC_CurveJet jet;
    if (!tryEvaluateJet(t, side, jet)) {
      return std::numeric_limits<double>::quiet_NaN();
    }
    return isX ? jet.first.x : jet.first.y;
  };
  auto addIfBracketed = [&](const double a, const double b, const double fa, const double fb) {
    if (fa == 0.0) {
      zeros.push_back(a);
    } else if (fb == 0.0) {
      zeros.push_back(b);
    } else {
      const double root = bisectDerivativeZero(a, b, fa, fb, isX);
      if (std::isfinite(root)) {
        zeros.push_back(root);
      }
    }
  };

  // A derivative component of a cubic span has up to two roots; sampling each
  // span several times separates them unless they almost coincide.
  constexpr int samplesPerSpan = 8;
  for (size_t i = 0; i + 1 < breaks.size(); ++i) {
    const double a = breaks[i];
    const double b = breaks[i + 1];
    double t0 = a;
    double f0 = derivative(a, LC_CurveEvaluationSide::Right);
    for (int k = 1; k <= samplesPerSpan; ++k) {
      const bool last = (k == samplesPerSpan);
      const double t1 = last ? b : a + (b - a) * k / samplesPerSpan;
      const double f1 = derivative(t1, last ? LC_CurveEvaluationSide::Left
                                            : LC_CurveEvaluationSide::Interior);
      addIfBracketed(t0, t1, f0, f1);
      t0 = t1;
      f0 = f1;
    }
  }
  // A closed spline's component can change sign across the seam itself, which
  // neither end interval brackets unless it evaluates to exactly zero.
  if (isClosed()) {
    const double first = derivative(breaks.front(), LC_CurveEvaluationSide::Right);
    const double last = derivative(breaks.back(), LC_CurveEvaluationSide::Left);
    if (std::isfinite(first) && std::isfinite(last) && first != 0.0 && last != 0.0 &&
        std::signbit(first) != std::signbit(last)) {
      zeros.push_back(breaks.front());
    }
  }

  std::sort(zeros.begin(), zeros.end());
  zeros.erase(
      std::unique(zeros.begin(), zeros.end(),
                  [](const double a, const double b) { return std::abs(a - b) < 1e-8; }),
      zeros.end());

  return zeros;
}

/** Tight borders */
void RS_Spline::calculateTightBorders() {
  resetBorders();
  if (!isClosed()) {
    m_minV = RS_Vector::minimum(getStartpoint(), m_minV);
    m_maxV = RS_Vector::maximum(getStartpoint(), m_maxV);
    m_minV = RS_Vector::minimum(getEndpoint(), m_minV);
    m_maxV = RS_Vector::maximum(getEndpoint(), m_maxV);
  }
  for (const double t : findDerivativeZeros(true)) {
    RS_Vector pt = getPointAt(t);
    m_minV = RS_Vector::minimum(pt, m_minV);
    m_maxV = RS_Vector::maximum(pt, m_maxV);
  }
  for (const double t : findDerivativeZeros(false)) {
    RS_Vector pt = getPointAt(t);
    m_minV = RS_Vector::minimum(pt, m_minV);
    m_maxV = RS_Vector::maximum(pt, m_maxV);
  }
}

/** NURBS evaluation */
RS_Vector RS_Spline::evaluateNURBS(const RS_SplineData &d, const double t) {
  const size_t p = d.degree;
  const size_t n = d.controlPoints.size() - 1;
  if (n < p) {
      return RS_Vector(false);
  }
  const size_t span = findSpan(n, p, t, d.knotslist);
  const auto basis = basisFunctions(span, t, p, d.knotslist);
  RS_Vector pt(0.0, 0.0);
  double wsum = 0.0;
  for (size_t i = 0; i <= p; ++i) {
    const size_t idx = span - p + i;
    const double w = d.weights[idx];
    pt += d.controlPoints[idx] * basis[i] * w;
    wsum += basis[i] * w;
  }
  return wsum > RS_TOLERANCE ? pt / wsum : pt;
}

/** rbasis */
std::vector<double> RS_Spline::rbasis(const int c, const double t, const int npts,
                                      const std::vector<double> &x,
                                      const std::vector<double> &h) {
  const int nplusc = npts + c;
  std::vector<double> alpha(nplusc, 0.0);
  for (int i = 0; i < nplusc - 1; ++i) {
      if (t >= x[i] && t < x[i + 1]) {
          alpha[i] = 1.0;
      }
  }
  for (int k = 2; k <= c; ++k) {
    for (int i = 0; i < nplusc - k; ++i) {
      if (alpha[i] != 0.0) {
          alpha[i] = ((t - x[i]) * alpha[i]) / (x[i + k - 1] - x[i]);
      }
      if (alpha[i + 1] != 0.0) {
          alpha[i] += ((x[i + k] - t) * alpha[i + 1]) / (x[i + k] - x[i + 1]);
      }
    }
  }
  if (t >= x[nplusc - 1]) {
      alpha[npts - 1] = 1.0;
  }
  double sum = 0.0;
  for (int i = 0; i < npts; ++i) {
      sum += alpha[i] * h[i];
  }
  std::vector<double> r(npts, 0.0);
  if (sum != 0.0) {
      for (int i = 0; i < npts; ++i) {
          r[i] = alpha[i] * h[i] / sum;
      }
  }
  return r;
}

/** Fit points interpolation */
// Updated setFitPoints (now uses the file-local solveSystem)

void RS_Spline::setFitPoints(const std::vector<RS_Vector> &fitPoints,
                             const bool useCentripetal /*= true*/) {
  (void)trySetFitPoints(fitPoints, useCentripetal);
}

bool RS_Spline::trySetFitPoints(const std::vector<RS_Vector> &fitPoints,
                                const bool useCentripetal) {
  if (!RS_SplineFitBudget::allows(fitPoints.size(), 0)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: fit-point count exceeds limit");
    return false;
  }
  const auto finitePoint = [](const RS_Vector& point) {
    return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
           std::isfinite(point.z);
  };
  if (!std::all_of(fitPoints.begin(), fitPoints.end(), finitePoint)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: fit points must be finite");
    return false;
  }

  // Build the replacement off to the side. In particular, do not publish the
  // fit list, degree, knots or partial control net until interpolation has
  // produced a complete candidate.
  RS_Spline prepared(nullptr, m_data);
  RS_SplineData &candidate = prepared.m_data;
  const auto publish = [&]() {
    auto notification = replacePreparedSpline(prepared);
    notification.notify();
  };

  candidate.clearFitTangents();
  candidate.fitPoints = fitPoints;
  if (candidate.fitPoints.size() < 2) {
    prepared.calculateBorders();
    prepared.bindFitDefinitionToCurrentData();
    prepared.update();
    publish();
    return true;
  }

  const bool closed = (candidate.fitPoints.front().distanceTo(candidate.fitPoints.back()) <
                 RS_TOLERANCE) &&
                candidate.fitPoints.size() > 2;
  std::vector<RS_Vector> fp = candidate.fitPoints;
  if (closed) {
      fp.pop_back();
  }

  // Keep the interpolation system near zero. Solving directly with drawing
  // coordinates near 1e16 loses local geometry when the endpoint terms are
  // subtracted from each fit-point equation.
  const RS_Vector origin = fp.front();
  std::vector<RS_Vector> localFp;
  localFp.reserve(fp.size());
  for (const RS_Vector& point : fp) {
    const RS_Vector local = point - origin;
    if (!finitePoint(local)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_Spline::setFitPoints: local fit coordinates overflow");
      return false;
    }
    localFp.push_back(local);
  }

  // interpolate as open, close afterwards

  size_t num = fp.size();
  // A clamped degree-p B-spline needs at least p+1 control points. When the
  // caller asks for degree p with fewer than p+1 fit points, lower the working
  // degree to (num-1) so the interpolation produces a valid spline (single
  // Bezier patch of the highest degree the data supports).  Without this
  // clamp, the basis-function loop below indexes A[row][idx-1] past sys=num-2
  // and corrupts memory.
  int p = std::clamp(static_cast<int>(candidate.degree), 1, 3);
  if (p > static_cast<int>(num) - 1) {
      p = static_cast<int>(num) - 1;
  }
  candidate.degree = static_cast<size_t>(p);
  assert(p >= 1 && p <= 3);
  const size_t n = num - 1;

  // Enhanced centripetal + second-order term → virtually oscillation-free
  std::vector<double> u(num, 0.0);
  double total = 0.0;
  for (size_t i = 1; i < num; ++i) {
    const double d = localFp[i].distanceTo(localFp[i - 1]);
    double term = useCentripetal ? std::sqrt(d) : d;

    if (useCentripetal && i >= 2) {
      const double sd = ((localFp[i] - localFp[i - 1]) -
                          (localFp[i - 1] - localFp[i - 2])).magnitude();
      if (std::isfinite(sd) && sd > 0.0) {
          term += 2.9 * std::sqrt(sd);
      }
    }

    total += term;
    u[i] = total;
  }

  if (!std::isfinite(total)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: non-finite parameter range");
    return false;
  }

  if (total == 0.0) { // all interpolated points coincide exactly
    candidate.degree = 1;
    candidate.type = RS_SplineData::SplineType::ClampedOpen;
    candidate.controlPoints = {fp.front(), fp.front()};
    candidate.weights = {1.0, 1.0};
    candidate.knotslist = {0, 0, 1, 1};
    prepared.calculateBorders();
    prepared.bindFitDefinitionToCurrentData();
    prepared.update();
    publish();
    return true;
  }
  for (size_t i = 1; i < num; ++i) {
      u[i] /= total;
  }

  // Clamped averaged knot vector
  std::vector<double> U(n + p + 2, 0.0);
  for (int i = 0; i <= p; ++i) {
      U[i] = 0.0, U[n + 1 + i] = 1.0;
  }
  for (int j = 1; j <= static_cast<int>(n - p); ++j) {
    double s = 0.0;
    for (int k = 0; k < p; ++k) {
        s += u[j + k];
    }
    U[p + j] = s / p;
  }
  candidate.knotslist = std::move(U);

  // Fixed end control points
  candidate.controlPoints.assign(num, RS_Vector(false));
  candidate.weights.assign(num, 1.0);
  candidate.controlPoints[0] = fp.front();
  candidate.controlPoints[n] = fp.back();

  // Only short-circuit when there is no interior system to solve (sys == 0).
  // The previous cutoff `num <= p+1` skipped the solve for cases like num=4,
  // p=3 (a single cubic Bezier interpolating 4 fit points), leaving the
  // interior control points as RS_Vector(false) — which read back as (0,0)
  // and produced a collapsed spline.
  if (num <= 2) {
    if (closed) {
        prepared.setClosed(true);
    }
    prepared.calculateBorders();
    prepared.bindFitDefinitionToCurrentData();
    prepared.update();
    publish();
    return true;
  }

  // Build system for internal control points
  const size_t sys = num - 2;
  if (!RS_SplineFitBudget::allows(fitPoints.size(), sys)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: interpolation exceeds limits");
    return false;
  }
  std::vector<std::vector<double>> A(sys, std::vector<double>(sys, 0.0));
  std::vector<double> bx(sys), by(sys);

  for (size_t i = 1; i < num - 1; ++i) {
    const int span = findSpan(static_cast<int>(n), p, u[i], candidate.knotslist);
    auto bf = basisFunctions(span, u[i], p, candidate.knotslist);

    const size_t row = i - 1;
    bx[row] = localFp[i].x;
    by[row] = localFp[i].y;

    const int first = span - p;
    for (int j = 0; j <= p; ++j) {
      const int idx = first + j;
      const double v = bf[j];
      if (v == 0.0) {
          continue;
      }

      if (idx == 0) {
        bx[row] -= v * localFp[0].x;
        by[row] -= v * localFp[0].y;
      } else if (idx == static_cast<int>(n)) {
        bx[row] -= v * localFp.back().x;
        by[row] -= v * localFp.back().y;
      } else {
          A[row][idx - 1] = v;
      }
    }
  }

  // Solve using file-local helper
  std::vector<double> px(sys), py(sys);
  const bool ok = solveSystem(A, bx, px) && solveSystem(A, by, py);

  if (!ok ||
      !std::all_of(px.begin(), px.end(),
                   [](const double value) { return std::isfinite(value); }) ||
      !std::all_of(py.begin(), py.end(),
                   [](const double value) { return std::isfinite(value); })) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: singular interpolation system");
    return false;
  }

  for (size_t i = 0; i < sys; ++i) {
      candidate.controlPoints[i + 1] =
          RS_Vector(px[i] + origin.x, py[i] + origin.y);
  }

  candidate.type = RS_SplineData::SplineType::ClampedOpen;
  if (closed) {
      prepared.setClosed(true);
  }

  if (!hasFiniteSplineData(candidate)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_Spline::setFitPoints: non-finite interpolation result");
    return false;
  }

  prepared.calculateBorders();
  prepared.bindFitDefinitionToCurrentData();
  prepared.update();
  publish();
  return true;
}

bool RS_Spline::setFitPointsWithTangents(
    const std::vector<RS_Vector> &fitPoints, const RS_Vector &startTangent,
    const RS_Vector &endTangent, const bool useCentripetal) {
  if (!RS_SplineFitBudget::allows(fitPoints.size(), 0)) {
    return false;
  }
  const auto finitePlanar = [](const RS_Vector &v) {
    return v.valid && std::isfinite(v.x) && std::isfinite(v.y) &&
           std::isfinite(v.z) && std::abs(v.z) <= RS_TOLERANCE;
  };
  const double startMagnitude = startTangent.magnitude();
  const double endMagnitude = endTangent.magnitude();
  if (!std::isfinite(startMagnitude) || !std::isfinite(endMagnitude)) {
    return false;
  }
  const bool hasStartTangent = startMagnitude > 0.0;
  const bool hasEndTangent = endMagnitude > 0.0;
  if (fitPoints.size() < 2 || !finitePlanar(startTangent) ||
      !finitePlanar(endTangent) ||
      (!hasStartTangent && !hasEndTangent) ||
      !std::all_of(fitPoints.begin(), fitPoints.end(), finitePlanar) ||
      fitPoints.front().distanceTo(fitPoints.back()) == 0.0) {
    return false;
  }

  const size_t count = fitPoints.size();
  // Keep interpolation arithmetic local; large drawing origins otherwise
  // contaminate small tangent handles and the linear solve.
  const RS_Vector origin = fitPoints.front();
  std::vector<RS_Vector> localFitPoints;
  localFitPoints.reserve(count);
  for (const RS_Vector& point : fitPoints) {
    const RS_Vector local = point - origin;
    if (!finitePlanar(local)) return false;
    localFitPoints.push_back(local);
  }

  std::vector<double> parameters(count, 0.0);
  for (size_t i = 1; i < count; ++i) {
    const double chord = fitPoints[i].distanceTo(fitPoints[i - 1]);
    if (!(chord > 0.0) || !std::isfinite(chord)) {
      return false;
    }
    const double step = useCentripetal ? std::sqrt(chord) : chord;
    if (!(step > 0.0) || !std::isfinite(step)) {
      return false;
    }
    parameters[i] = parameters[i - 1] + step;
  }
  const double total = parameters.back();
  if (!(total > 0.0) || !std::isfinite(total)) {
    return false;
  }
  for (double &parameter : parameters) {
    parameter /= total;
  }

  constexpr size_t degree = 3;
  const size_t controlCount = count + 2;
  const size_t n = controlCount - 1;
  std::vector<double> knots(controlCount + degree + 1, 0.0);
  std::fill(knots.begin(), knots.begin() + degree + 1, 0.0);
  for (size_t i = 1; i + 1 < count; ++i) {
    knots[degree + i] = parameters[i];
  }
  std::fill(knots.end() - degree - 1, knots.end(), 1.0);

  std::vector<RS_Vector> controls(controlCount, RS_Vector(false));
  controls.front() = localFitPoints.front();
  controls[n] = localFitPoints.back();
  if (hasStartTangent) {
    const RS_Vector direction = startTangent / startMagnitude;
    controls[1] = localFitPoints.front() +
                  direction * ((knots[degree + 1] - knots[degree]) / degree);
  }
  if (hasEndTangent) {
    const RS_Vector direction = endTangent / endMagnitude;
    controls[n - 1] = localFitPoints.back() -
                      direction * ((knots[n + 1] - knots[n]) / degree);
  }

  std::vector<int> controlColumns(controlCount, -1);
  std::vector<size_t> freeControls;
  size_t freeControlCount = 0;
  for (size_t i = 1; i < n; ++i) {
    if ((i == 1 && hasStartTangent) || (i == n - 1 && hasEndTangent))
      continue;
    controlColumns[i] = static_cast<int>(freeControlCount++);
    freeControls.push_back(i);
  }
  const bool hasNaturalStart = !hasStartTangent;
  const bool hasNaturalEnd = !hasEndTangent;
  const size_t systemSize = count - 2 + hasNaturalStart + hasNaturalEnd;
  if (freeControlCount != systemSize ||
      !RS_SplineFitBudget::allows(count, systemSize))
    return false;
  std::vector<std::vector<double>> matrix(
      systemSize, std::vector<double>(systemSize, 0.0));
  std::vector<double> rhsX(systemSize), rhsY(systemSize);
  const auto addCoefficient = [&](const size_t row, const size_t index,
                                  const double coefficient) {
    const int column = controlColumns[index];
    if (column >= 0) {
      matrix[row][static_cast<size_t>(column)] += coefficient;
    } else {
      rhsX[row] -= coefficient * controls[index].x;
      rhsY[row] -= coefficient * controls[index].y;
    }
  };
  for (size_t row = 0; row < systemSize; ++row) {
    if (row >= count - 2) break;
    const size_t fitIndex = row + 1;
    const size_t span = findSpan(n, degree, parameters[fitIndex], knots);
    const std::vector<double> basis =
        basisFunctions(span, parameters[fitIndex], degree, knots);
    rhsX[row] = localFitPoints[fitIndex].x;
    rhsY[row] = localFitPoints[fitIndex].y;
    for (size_t j = 0; j <= degree; ++j) {
      const size_t controlIndex = span - degree + j;
      addCoefficient(row, controlIndex, basis[j]);
    }
  }

  size_t constraintRow = count - 2;
  if (hasNaturalStart) {
    const double startSpan = knots[degree + 1] - knots[1];
    const double nextSpan = knots[degree + 2] - knots[2];
    if (!(startSpan > 0.0) || !(nextSpan > 0.0)) return false;
    addCoefficient(constraintRow, 0, 1.0 / startSpan);
    addCoefficient(constraintRow, 1, -(1.0 / startSpan + 1.0 / nextSpan));
    addCoefficient(constraintRow, 2, 1.0 / nextSpan);
    ++constraintRow;
  }
  if (hasNaturalEnd) {
    const double previousSpan = knots[n + degree - 1] - knots[n - 1];
    const double endSpan = knots[n + degree] - knots[n];
    if (!(previousSpan > 0.0) || !(endSpan > 0.0)) return false;
    addCoefficient(constraintRow, n - 2, 1.0 / previousSpan);
    addCoefficient(constraintRow, n - 1,
                   -(1.0 / previousSpan + 1.0 / endSpan));
    addCoefficient(constraintRow, n, 1.0 / endSpan);
  }

  std::vector<double> solutionX(systemSize), solutionY(systemSize);
  if (!solveSystem(matrix, rhsX, solutionX) ||
      !solveSystem(matrix, rhsY, solutionY)) {
    return false;
  }
  for (size_t i = 0; i < systemSize; ++i) {
    controls[freeControls[i]] = {solutionX[i], solutionY[i]};
    if (!finitePlanar(controls[freeControls[i]])) {
      return false;
    }
  }
  for (RS_Vector& control : controls) {
    control += origin;
    if (!finitePlanar(control)) return false;
  }

  m_data.clearFitTangents();
  m_data.degree = degree;
  m_data.type = RS_SplineData::SplineType::ClampedOpen;
  m_data.controlPoints = std::move(controls);
  m_data.knotslist = std::move(knots);
  m_data.weights.assign(controlCount, 1.0);
  m_data.fitPoints = fitPoints;
  m_data.fitTangentsConstrained = true;
  m_data.fitStartTangent = startTangent;
  m_data.fitEndTangent = endTangent;
  calculateBorders();
  bindFitDefinitionToCurrentData();
  update();
  return true;
}

/** B-spline basis */
std::vector<double> RS_Spline::getBSplineBasis(const double t,
                                               const std::vector<double> &knots, const int degree, const size_t numControls) const {
  const int order = degree + 1, np = static_cast<int>(numControls), c = order,
      nplusc = np + c;
  std::vector<double> bf(nplusc, 0.0);
  for (int i = 0; i < nplusc - 1; ++i) {
      if (t >= knots[i] - RS_TOLERANCE && t < knots[i + 1] + RS_TOLERANCE) {
          bf[i] = 1.0;
      }
  }
  for (int k = 2; k <= c; ++k) {
    for (int i = 0; i < nplusc - k; ++i) {
      const double d1 =
          bf[i] != 0.0 && std::abs(knots[i + k - 1] - knots[i]) > RS_TOLERANCE
              ? (t - knots[i]) * bf[i] / (knots[i + k - 1] - knots[i])
              : 0.0;
      const double d2 =
          bf[i + 1] != 0.0 &&
                  std::abs(knots[i + k] - knots[i + 1]) > RS_TOLERANCE
              ? (knots[i + k] - t) * bf[i + 1] / (knots[i + k] - knots[i + 1])
              : 0.0;
      bf[i] = d1 + d2;
    }
  }
  if (t + RS_TOLERANCE >= knots[nplusc - 1]) {
      bf[np - 1] = 1.0;
  }
  return {bf.begin(), bf.begin() + np};
}

/** Validate */
// rs_spline.cpp - only the changed part of validate() function (ClampedOpen
// block)

// rs_spline.cpp - only the changed validate() function (full function shown for
// clarity)

bool RS_Spline::validate() const {
  const size_t degree = m_data.degree;
  if (degree < 1 || degree > MaxSupportedDegree) return false;

  // Basic checks
  const size_t numControlPoints = m_data.controlPoints.size(); // total (wrapped if closed)
  if (numControlPoints < degree + 1) {
      return false;
  }

  const bool closed = isClosed(); // WrappedClosed
  const size_t extraControlPoints = closed ? degree : 0;
  const size_t unwrapped_cp = numControlPoints - extraControlPoints;

  if (unwrapped_cp < degree + 1) {
      return false;
  }

  const size_t expectedKnotsCount = numControlPoints + degree + 1; // works for open and wrapped closed
  if (m_data.knotslist.size() != expectedKnotsCount) {
      return false;
  }
  if (m_data.weights.size() != numControlPoints) {
      return false;
  }

  // Weights must be positive
  for (const double w : m_data.weights) {
      if (w <= 0.0) {
          return false;
      }
  }

  // Knots must be non-decreasing
  for (size_t i = 1; i < m_data.knotslist.size(); ++i) {
      if (m_data.knotslist[i] < m_data.knotslist[i - 1] - RS_TOLERANCE) {
          return false;
      }
  }

  // Maximum multiplicity anywhere ≤ degree+1
  {
    size_t mult = 1;
    for (size_t i = 1; i < m_data.knotslist.size(); ++i) {
      if (fabs(m_data.knotslist[i] - m_data.knotslist[i - 1]) < RS_TOLERANCE) {
        ++mult;
        if (mult > degree + 1) {
            return false;
        }
      } else {
        mult = 1;
      }
    }
  }

  // ---------------------- Type-specific validation ----------------------
  if (m_data.type == RS_SplineData::SplineType::ClampedOpen) {
    // Must have exactly degree+1 knots at start AND at end
    const double k_start = m_data.knotslist.front();
    const double k_end = m_data.knotslist.back();

    size_t mult_start = 0;
    for (size_t j = 0; j < m_data.knotslist.size(); ++j) {
      if (fabs(m_data.knotslist[j] - k_start) < RS_TOLERANCE) {
          ++mult_start;
      }
      else {
          break;
      }
    }

    size_t mult_end = 0;
    for (int j = static_cast<int>(m_data.knotslist.size()) - 1; j >= 0; --j) {
      if (fabs(m_data.knotslist[j] - k_end) < RS_TOLERANCE) {
          ++mult_end;
      }
      else {
          break;
      }
    }

    if (mult_start != degree + 1 || mult_end != degree + 1) {
        return false;
    }
  } else if (m_data.type == RS_SplineData::SplineType::Standard) {
    // Standard (non-clamped) must NOT have repeated knots at the ends
    const double k_start = m_data.knotslist.front();
    const double k_end = m_data.knotslist.back();

    if (fabs(m_data.knotslist[1] - k_start) < RS_TOLERANCE) {
        return false; // mult ≥ 2 at start
    }
    if (fabs(m_data.knotslist[m_data.knotslist.size() - 2] - k_end) < RS_TOLERANCE) {
        return false;
    }
  } else if (m_data.type == RS_SplineData::SplineType::WrappedClosed) {
    // Must really be wrapped (control points + weights)
    if (!hasWrappedControlPoints()) {
        return false;
    }

    // Periodic splines normally have multiplicity = 1 everywhere
    // (allow up to degree to be tolerant, but disallow clamping-style degree+1
    // at the artificial ends)
    const double k_start = m_data.knotslist.front();
    const double k_end = m_data.knotslist.back();

    if (std::abs(m_data.knotslist[1] - k_start) < RS_TOLERANCE) {
        return false;
    }
    if (std::abs(m_data.knotslist[m_data.knotslist.size() - 2] - k_end) <
        RS_TOLERANCE) {
        return false;
    }
  }

  return true;
}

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
    result = {ax / w, ay / w, ax1 / w, ay1 / w, ax2 / w, ay2 / w, {}, {}};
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

double RS_Spline::getDerivative(const double t, const bool isX) const {
  const auto d = evaluateWithDerivs(t);
  return isX ? d.der1.x : d.der1.y;
}

double RS_Spline::getSecondDerivative(const double t, const bool isX) const {
  const auto d = evaluateWithDerivs(t);
  return isX ? d.der2.x : d.der2.y;
}

double RS_Spline::getCurvature(const double t) const {
  const auto d = evaluateWithDerivs(t);
  const double vx = d.der1.x, vy = d.der1.y;
  const double ax = d.der2.x, ay = d.der2.y;
  const double speed2 = (vx * vx) + (vy * vy);
  if (speed2 < 1e-20) {
      return 0.0;
  }
  return std::abs((vx * ay) - (vy * ax)) / std::pow(speed2, 1.5);
}

double RS_Spline::getSignedCurvature(const double t) const {
  const auto d = evaluateWithDerivs(t);
  const double vx = d.der1.x, vy = d.der1.y;
  const double ax = d.der2.x, ay = d.der2.y;
  const double speed = std::hypot(vx, vy);
  if (speed < 1e-10) {
      return 0.0;
  }
  return (vx * ay - vy * ax) / (speed * speed * speed);
}

RS_Spline::SplineDerivs RS_Spline::evaluateWithDerivs(const double t) const {
  SplineDerivs res;
  LC_CurveJet jet;
  if (tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, jet)) {
    res.pos = jet.point;
    res.der1 = jet.first;
    res.der2 = jet.second;
  } else {
    // a failure is invalid, never a curve point at the origin
    res.pos = RS_Vector(false);
    res.der1 = RS_Vector(false);
    res.der2 = RS_Vector(false);
  }
  return res;
}

/**
 * Bisection for a root of one derivative component on [low, high], given its
 * values at both ends. Returns NaN unless the ends have opposite signs, so a
 * missing root is never reported as the midpoint.
 */
double RS_Spline::bisectDerivativeZero(double low, double high, double fLow, double fHigh,
                                       const bool isX) const {
  if (!std::isfinite(fLow) || !std::isfinite(fHigh) ||
      std::signbit(fLow) == std::signbit(fHigh)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  for (int iteration = 0; iteration < 200; ++iteration) {
    const double mid = low + ((high - low) * 0.5);
    if (!(mid > low && mid < high)) {
      break; // the bracket cannot shrink further
    }
    const double fMid = getDerivative(mid, isX);
    if (!std::isfinite(fMid)) {
      return std::numeric_limits<double>::quiet_NaN();
    }
    if (fMid == 0.0) {
      return mid;
    }
    if (std::signbit(fMid) == std::signbit(fLow)) {
      low = mid;
      fLow = fMid;
    } else {
      high = mid;
      fHigh = fMid;
    }
  }
  return std::abs(fLow) < std::abs(fHigh) ? low : high;
}

void RS_Spline::normalizeKnots() {
  m_data.knotslist = LC_SplineHelper::getNormalizedKnotVector(
      m_data.knotslist, m_data.knotslist.front(), {});
}

double RS_Spline::estimateParamAtIndex(const size_t index) const {
  if (m_data.knotslist.empty()) {
      return 0.0;
  }
  return m_data.knotslist[index + m_data.degree];
}

/** Knot span */
size_t RS_Spline::findSpan(const size_t n, const size_t p, const double u,
                           const std::vector<double> &U) {
  // Clamp to the valid parameter domain
  if (u >= U[n + 1]) {
      return n;
  }
  if (u <= U[p]) {
      return p;
  }

  // subtracting 1 gives the largest index i such that U[i] ≤ u < U[i+1]
  // preferring the right interval when u == knot
  const auto it = std::upper_bound(U.cbegin(), U.cend(), u);
  return std::distance(U.cbegin(), it) - 1;
}

/**
 * Compute non-zero B-spline basis functions N_{i-p,p} .. N_{i,p} at parameter u
 * using the stable de Boor / Cox–de Boor recurrence (Piegl & Tiller Algorithm
 * A2.2).
 *
 * This is the standard non-recursive implementation that avoids numerical
 * issues with the recursive formulation when p is large or knots are close.
 *
 * @param i  knot span index (from findSpan)
 * @param u parameter value
 * @param p degree
 * @param U knot vector
 * @return vector of size p+1 where return[j] = N_{i-p+j, p}(u)
 */
std::vector<double> RS_Spline::basisFunctions(const size_t i, const double u, const size_t p,
                                              const std::vector<double> &U) {
  std::vector<double> N(p + 1, 0.0);
  std::vector<double> left(p + 1, 0.0);
  std::vector<double> right(p + 1, 0.0);

  N[0] = 1.0;

  for (size_t j = 1; j <= p; ++j) {
    left[j] = u - U[i + 1 - j];
    right[j] = U[i + j] - u;
    double saved = 0.0;

    for (size_t r = 0; r < j; ++r) {
      // alpha = barycentric weight for current segment
      const double alpha = N[r] / (right[r + 1] + left[j - r]);

      N[r] = saved + (right[r + 1] * alpha);
      saved = left[j - r] * alpha;
    }
    // highest basis function for this j
    N[j] = saved;
  }

  // N[0] = N_{i-p,p}, ..., N[p] = N_{i,p}
  return N;
}

/** Insert a single knot u (Boehm's algorithm for NURBS) - concise modern
 * version */
/** Insert knot u – Boehm's algorithm (rational, open/closed) */
void RS_Spline::insertKnot(const double u) {
  if (!validate()) {
      return;
  }

  bool wasClosed = isClosed();

  // Temporarily convert closed splines to open form – safest for knot/control
  // consistency
  if (wasClosed) {
      setClosed(false);
  }

  // RAII style to restore closed splines
  std::shared_ptr<bool> raiiPtr{&wasClosed, [wasClosed, this](const bool *pointer) {
                                  if (pointer != nullptr) {
                                      setClosed(wasClosed);
                                  }
  }};

  const std::vector<double> &K = m_data.knotslist;
  const std::vector<RS_Vector> &P = m_data.controlPoints;
  std::vector<double> &W = m_data.weights;
  if (W.size() != P.size()) {
      W.assign(P.size(), 1.0);
  }

  const size_t p = m_data.degree, n = P.size();
  if (n <= p + 1) {
      return;
  }

  // Valid interior parameter range only – endpoint insertion has no effect
  const double umin = K[p], umax = K[n];
  if (u <= umin + RS_TOLERANCE || u >= umax - RS_TOLERANCE) {
      return;
  }

  // Find span and existing multiplicity s of u
  const size_t k = findSpan(n - 1, p, u, K);

  size_t s = 0;
  for (int j = k; j >= 0 && std::abs(K[j] - u) <= RS_TOLERANCE; --j) {
      ++s;
  }
  if (s >= p) {
      return;
  }

  // Homogeneous coordinates (handles rational case correctly)
  struct HW {
    double x, y, w;
    HW operator*(const double s) const { return {x * s, y * s, w * s}; }
    HW operator+(const HW o) const { return {x + o.x, y + o.y, w + o.w}; }
  };

  std::vector<HW> Pw(n), Qw(n + 1);
  for (size_t i = 0; i < n; ++i) {
      Pw[i] = {P[i].x * W[i], P[i].y * W[i], W[i]};
  }

  // Copy unchanged parts
  std::copy(Pw.begin(), Pw.begin() + k - p + 1, Qw.begin());
  std::copy(Pw.begin() + k - s, Pw.end(), Qw.begin() + k - s + 1);

  // Boehm's local modification for affected control points
  for (size_t i = k - s; i >= k - p + 1; --i) {
    const double alpha =
        (K[i + p] - K[i] > RS_TOLERANCE) ? (u - K[i]) / (K[i + p] - K[i]) : 0.5;
    Qw[i] = Pw[i] * alpha + Pw[i - 1] * (1 - alpha);
  }

  // Insert the new knot
  m_data.knotslist.insert(m_data.knotslist.begin() + k + 1, u);

  // Project back from homogeneous to Cartesian coordinates
  m_data.controlPoints.resize(n + 1);
  m_data.weights.resize(n + 1);
  for (size_t i = 0; i <= n; ++i) {
    const double iw = Qw[i].w > RS_TOLERANCE ? 1.0 / Qw[i].w : 1.0;
    m_data.controlPoints[i] = RS_Vector(Qw[i].x * iw, Qw[i].y * iw);
    m_data.weights[i] = Qw[i].w;
  }

  calculateBorders();
  update();
}
