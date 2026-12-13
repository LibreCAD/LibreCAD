/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_PARAMETRICCURVEINTERSECTION_FIXTURE_H
#define LC_PARAMETRICCURVEINTERSECTION_FIXTURE_H

// Shared fixtures of the lc_parametriccurveintersection_tests* test files.

/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

// Parameter-pair intersections of parametric branches, and noded offsets (T1).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "lc_curveoffset.h"
#include "lc_parametriccurveintersection.h"
#include "rs_spline.h"

using Catch::Approx;
using Kind = LC_ParametricIntersection::Kind;

namespace {

RS_Spline makeSpline(const size_t degree, const std::vector<RS_Vector>& controls, const std::vector<double>& knots) {
    RS_SplineData data(static_cast<int>(degree), false);
    data.controlPoints = controls;
    data.knotslist = knots;
    data.weights.assign(controls.size(), 1.0);
    return RS_Spline(nullptr, data);
}

RS_Spline line(const RS_Vector& a, const RS_Vector& b) {
    return makeSpline(1, {a, b}, {0, 0, 1, 1});
}

/**
 * How many piece ends of the output lie at @p p: an entity's own ends, and
 * twice every joint inside a spline that is one chain of pieces, where one
 * piece ends and the next starts (every control point of a degree-1 spline,
 * every third of a cubic one with triple knots).
 */
size_t endsAt(const std::vector<std::unique_ptr<RS_Entity>>& entities, const RS_Vector& p) {
    size_t ends = 0;
    for (const std::unique_ptr<RS_Entity>& e : entities) {
        ends += (e->getStartpoint() == p) ? 1 : 0;
        ends += (e->getEndpoint() == p) ? 1 : 0;
        if (const auto* spline = dynamic_cast<const RS_Spline*>(e.get())) {
            const std::vector<RS_Vector>& c = spline->getData().controlPoints;
            const size_t step = static_cast<size_t>(spline->getDegree());
            for (size_t k = step; k + step < c.size(); k += step) {
                ends += (c[k] == p) ? 2 : 0;
            }
        }
    }
    return ends;
}

/** Each spline one branch, each of its knot spans one segment. */
class SplineCurves final : public LC_ParametricCurves {
public:
    explicit SplineCurves(std::vector<const RS_Spline*> splines, const bool looseBounds = false)
        : m_splines{std::move(splines)}, m_looseBounds{looseBounds} {
        for (size_t b = 0; b < m_splines.size(); ++b) {
            const std::vector<double> breaks = m_splines[b]->getBreakParameters();
            for (size_t i = 0; i + 1 < breaks.size(); ++i) {
                m_segments.push_back({b, breaks[i], breaks[i + 1]});
            }
        }
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return m_splines.size();
    }

    std::ptrdiff_t next(const std::size_t branch) const override {
        return m_splines[branch]->isClosed() ? static_cast<std::ptrdiff_t>(branch) : -1;
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        const LC_ParametricSegment& s = m_segments[segment];
        const LC_CurveEvaluationSide side = (t == s.t0)   ? LC_CurveEvaluationSide::Right
                                            : (t == s.t1) ? LC_CurveEvaluationSide::Left
                                                          : LC_CurveEvaluationSide::Interior;
        LC_CurveJet jet;
        if (!m_splines[s.branch]->tryEvaluateJet(t, side, jet)) {
            return false;
        }
        point = jet.point;
        derivative = jet.first;
        return true;
    }

    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        LC_CurveJetBounds bounds;
        if (!m_splines[m_segments[segment].branch]->tryBoundJet(a, b, bounds)) {
            return false;
        }
        x = bounds.x;
        y = bounds.y;
        if (m_looseBounds) {
            x = LC_Interval::hull(x, LC_Interval::hull(-1e6, 1e6));
            y = LC_Interval::hull(y, LC_Interval::hull(-1e6, 1e6));
        }
        dx = bounds.dx;
        dy = bounds.dy;
        return true;
    }

private:
    std::vector<const RS_Spline*> m_splines;
    std::vector<LC_ParametricSegment> m_segments;
    bool m_looseBounds;
};

/** Two lines with exact bounds, independent of spline evaluation and normalization. */
class AnalyticLines final : public LC_ParametricCurves {
public:
    AnalyticLines(const RS_Vector& first, const RS_Vector& second, const double t0 = 0.0, const double t1 = 1.0)
        : m_directions{first, second}, m_segments{{0, t0, t1}, {1, t0, t1}}, m_middle{t0 + 0.5 * (t1 - t0)} {
    }

    const std::vector<LC_ParametricSegment>& segments() const override {
        return m_segments;
    }

    std::size_t branchCount() const override {
        return 2;
    }

    std::ptrdiff_t next(const std::size_t) const override {
        return -1;
    }

    bool evaluate(const std::size_t segment, const double t, RS_Vector& point, RS_Vector& derivative) const override {
        derivative = m_directions[segment];
        point = {(t - m_middle) * derivative.x, (t - m_middle) * derivative.y};
        return true;
    }

    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        const RS_Vector& direction = m_directions[segment];
        x = LC_Interval::hull((a - m_middle) * direction.x, (b - m_middle) * direction.x);
        y = LC_Interval::hull((a - m_middle) * direction.y, (b - m_middle) * direction.y);
        dx = LC_Interval::point(direction.x);
        dy = LC_Interval::point(direction.y);
        return true;
    }

private:
    RS_Vector m_directions[2];
    std::vector<LC_ParametricSegment> m_segments;
    double m_middle;
};

struct PolynomialPiece {
    LC_ParametricSegment segment;
    std::array<double, 4> x;
    std::array<double, 4> y;
};

PolynomialPiece polynomialLine(const std::size_t branch, const RS_Vector& origin, const RS_Vector& direction,
                               const double from = 0.0, const double to = 1.0) {
    return {{branch, from, to}, {origin.x, direction.x, 0.0, 0.0}, {origin.y, direction.y, 0.0, 0.0}};
}

/** Exact polynomial coefficients, independently enclosed by interval Horner arithmetic. */
class CertifiedPolynomials final : public LC_ParametricCurves {
public:
    explicit CertifiedPolynomials(std::vector<PolynomialPiece> pieces, const std::size_t branches = 0)
        : m_pieces{std::move(pieces)} {
        for (const auto& piece : m_pieces) {
            m_segments.push_back(piece.segment);
        }
        m_branches = branches != 0 ? branches : m_segments.empty() ? 0 : m_segments.back().branch + 1;
    }
    const std::vector<LC_ParametricSegment>& segments() const override { return m_segments; }
    std::size_t branchCount() const override { return m_branches; }
    std::ptrdiff_t next(const std::size_t branch) const override {
        return successor ? successor(branch) : closed ? static_cast<std::ptrdiff_t>(branch) : -1;
    }
    bool evaluate(const std::size_t segment, const double t, RS_Vector& p, RS_Vector& d) const override {
        const auto& piece = m_pieces[segment];
        const auto value = [t](const auto& c) { return c[0] + t * (c[1] + t * (c[2] + t * c[3])); };
        const auto derivative = [t](const auto& c) { return c[1] + t * (2.0 * c[2] + t * 3.0 * c[3]); };
        p = RS_Vector{value(piece.x) + seedShift, value(piece.y)};
        d = RS_Vector{derivative(piece.x), derivative(piece.y)};
        if (invalidSeed) {
            p.x = std::numeric_limits<double>::quiet_NaN();
        }
        if (outOfPlaneSeed) {
            p.z = 1.0;
        }
        return true;
    }
    bool bound(const std::size_t segment, const double from, const double to, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        if (missingPointBounds && from == to) {
            return false;
        }
        const auto& piece = m_pieces[segment];
        const LC_Interval t = LC_Interval::hull(from, to);
        const auto pt = [](const double value) { return LC_Interval::point(value); };
        const auto value = [&](const auto& c) { return pt(c[0]) + t * (pt(c[1]) + t * (pt(c[2]) + t * pt(c[3]))); };
        const auto derivative = [&](const auto& c) {
            return pt(c[1]) + t * (pt(2.0) * pt(c[2]) + t * pt(3.0) * pt(c[3]));
        };
        x = value(piece.x);
        y = value(piece.y);
        dx = derivative(piece.x);
        dy = derivative(piece.y);
        if (unbounded) {
            x = LC_Interval::entire();
        }
        return true;
    }
    LC_AnalyticLeafCertificate certifyInjective(const std::size_t segment, const LC_Interval& parameter) const override {
        return leafProof ? leafProof(segment, parameter) : LC_AnalyticLeafCertificate{};
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        return contactProof ? contactProof(box) : LC_AnalyticIntersectionCertificate{};
    }

    bool missingPointBounds{false};
    bool unbounded{false};
    bool invalidSeed{false};
    bool outOfPlaneSeed{false};
    bool closed{false};
    double seedShift{0.0};
    std::function<std::ptrdiff_t(std::size_t)> successor;
    std::function<LC_AnalyticLeafCertificate(std::size_t, const LC_Interval&)> leafProof;
    std::function<LC_AnalyticIntersectionCertificate(const LC_IntersectionDomain&)> contactProof;

private:
    std::vector<PolynomialPiece> m_pieces;
    std::vector<LC_ParametricSegment> m_segments;
    std::size_t m_branches{0};
};

/** Records actual bound requests; hooks may loosen valid bounds or refuse a query. */
class AccountingCurves final : public LC_ParametricCurves {
public:
    struct BoundCall {
        std::size_t segment;
        double from;
        double to;
    };

    explicit AccountingCurves(std::vector<PolynomialPiece> pieces) : curves{std::move(pieces)} {}
    const std::vector<LC_ParametricSegment>& segments() const override { return curves.segments(); }
    std::size_t branchCount() const override { return curves.branchCount(); }
    std::ptrdiff_t next(const std::size_t branch) const override { return curves.next(branch); }
    bool evaluate(const std::size_t segment, const double t, RS_Vector& p, RS_Vector& d) const override {
        return curves.evaluate(segment, t, p, d);
    }
    bool bound(const std::size_t segment, const double from, const double to, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        calls.push_back({segment, from, to});
        return curves.bound(segment, from, to, x, y, dx, dy) &&
               (!derivativeBounds || derivativeBounds(segment, from, to, dx, dy));
    }
    LC_AnalyticLeafCertificate certifyInjective(const std::size_t segment, const LC_Interval& parameter) const override {
        return curves.certifyInjective(segment, parameter);
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        return curves.certifyIntersection(box);
    }

    CertifiedPolynomials curves;
    mutable std::vector<BoundCall> calls;
    std::function<bool(std::size_t, double, double, LC_Interval&, LC_Interval&)> derivativeBounds;
};

// Recognize exact dyadic cells from the adapter's domain, not from solver depth/statistics.
bool examinedDepth(const AccountingCurves::BoundCall& call, const LC_ParametricSegment& domain, unsigned& depth) {
    if (!(call.from < call.to)) {
        return false;
    }
    double lo = domain.t0;
    double hi = domain.t1;
    for (depth = 0; depth <= 32; ++depth) {
        if (call.from == lo && call.to == hi) {
            return true;
        }
        const double middle = lo + 0.5 * (hi - lo);
        if (!(lo < middle && middle < hi)) {
            return false;
        }
        if (call.to <= middle) {
            hi = middle;
        } else if (call.from >= middle) {
            lo = middle;
        } else {
            return false;
        }
    }
    return false;
}

unsigned preparationTraceDepth(const AccountingCurves& curves) {
    unsigned deepest = 0;
    for (const auto& call : curves.calls) {
        unsigned depth = 0;
        if (examinedDepth(call, curves.segments()[call.segment], depth)) {
            deepest = std::max(deepest, depth);
        }
    }
    return deepest;
}

unsigned pairTraceDepth(const AccountingCurves& curves) {
    unsigned deepest = 0;
    for (std::size_t i = 1; i < curves.calls.size(); ++i) {
        const auto& a = curves.calls[i - 1];
        const auto& b = curves.calls[i];
        unsigned da = 0;
        unsigned db = 0;
        if (a.segment == 0 && b.segment == 1 && examinedDepth(a, curves.segments()[0], da) &&
            examinedDepth(b, curves.segments()[1], db)) {
            deepest = std::max(deepest, da + db);
        }
    }
    return deepest;
}

std::size_t orderingPointCalls(const AccountingCurves& curves) {
    // The endpoint-certificate fixture contracts at 3/8, never a preparation endpoint/midpoint.
    return static_cast<std::size_t>(std::count_if(curves.calls.begin(), curves.calls.end(), [](const auto& call) {
        return call.segment == 0 && call.from == 0.375 && call.to == call.from;
    }));
}

struct RefineProbe {
    std::size_t destroyed{0};
    std::size_t bounds{0};
    std::size_t evaluations{0};
    bool invalidBounds{false};
    bool throwBounds{false};
    bool translated{false};
    bool unavailable{false};
    bool wrongUniqueCategory{false};
    bool wrongExcludedCategory{false};
    std::size_t certificates{0};
    std::exception_ptr certificateException;
};

/** Owns all callback dependencies. Fault switches intentionally violate immutability to test fail-closed behavior. */
class RefineCurves final : public LC_ParametricCurves {
public:
    RefineCurves(std::vector<PolynomialPiece> pieces, std::shared_ptr<RefineProbe> probe)
        : curves{std::move(pieces)}, m_probe{std::move(probe)} {}
    ~RefineCurves() override { ++m_probe->destroyed; }
    const std::vector<LC_ParametricSegment>& segments() const override { return curves.segments(); }
    std::size_t branchCount() const override { return curves.branchCount(); }
    std::ptrdiff_t next(const std::size_t branch) const override { return curves.next(branch); }
    bool evaluate(const std::size_t segment, const double t, RS_Vector& p, RS_Vector& d) const override {
        ++m_probe->evaluations;
        if (!curves.evaluate(segment, t, p, d)) { return false; }
        if (m_probe->translated) { p.x += 100.0; }
        return true;
    }
    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        ++m_probe->bounds;
        if (m_probe->throwBounds) { throw std::runtime_error("test provider failure"); }
        if (!curves.bound(segment, a, b, x, y, dx, dy)) { return false; }
        if (m_probe->invalidBounds) { x = LC_Interval::entire(); }
        if (m_probe->translated) { x = x + LC_Interval::point(100.0); }
        return true;
    }
    LC_AnalyticLeafCertificate certifyInjective(const std::size_t segment, const LC_Interval& parameter) const override {
        return curves.certifyInjective(segment, parameter);
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        ++m_probe->certificates;
        if (m_probe->certificateException) { std::rethrow_exception(m_probe->certificateException); }
        if (m_probe->unavailable) { return {}; }
        auto result = curves.certifyIntersection(box);
        if (m_probe->wrongUniqueCategory) {
            result.proof = LC_IntersectionProof::Uncertified;
        }
        if (m_probe->wrongExcludedCategory) {
            result.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            result.proof = LC_IntersectionProof::AnalyticTangency;
        }
        return result;
    }
    CertifiedPolynomials curves;

private:
    std::shared_ptr<RefineProbe> m_probe;
};

std::unique_ptr<RefineCurves> endpointRefineCurves(
    const std::vector<double>& roots = {0.25}, std::shared_ptr<RefineProbe> probe = std::make_shared<RefineProbe>()) {
    std::vector<PolynomialPiece> pieces{polynomialLine(0, {0, 0}, {1, 0})};
    for (std::size_t i = 0; i < roots.size(); ++i) {
        pieces.push_back(polynomialLine(i + 1, {roots[i], 0}, {0, 1}));
    }
    auto curves = std::make_unique<RefineCurves>(std::move(pieces), std::move(probe));
    curves->curves.contactProof = [roots](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate proof;
        if (box.segmentA != 0 || box.segmentB == 0 || box.segmentB > roots.size()) { return proof; }
        proof.proofDomain = box;
        const double root = roots[box.segmentB - 1];
        if (!box.parameterA.contains(root) || !box.parameterB.contains(0.0)) {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            proof.proof = LC_IntersectionProof::AnalyticExclusion;
        } else {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            proof.proof = LC_IntersectionProof::AnalyticEndpoint;
            proof.kind = Kind::Endpoint;
            proof.isolationA = box.parameterA;
            proof.isolationB = LC_Interval::point(0.0);
        }
        return proof;
    };
    return curves;
}

std::unique_ptr<RefineCurves> singularRefineCurves(
    const bool cusp, std::shared_ptr<RefineProbe> probe = std::make_shared<RefineProbe>()) {
    PolynomialPiece other{{1, 0, 1}, cusp ? std::array<double, 4>{0.375, 0.75, -1.5, 1.0} :
                                                         std::array<double, 4>{0, 1, 0, 0},
                           {0.25, -1, 1, 0}};
    auto curves = std::make_unique<RefineCurves>(
        std::vector<PolynomialPiece>{polynomialLine(0, {0, 0}, {1, 0}), other}, std::move(probe));
    curves->curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
        // x=t or x=(t-.5)^3+.5 is strictly increasing, including the cusp's stationary point.
        return LC_AnalyticLeafCertificate{true, segment, parameter};
    };
    curves->curves.contactProof = [cusp](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate proof;
        if (box.segmentA != 0 || box.segmentB != 1) { return proof; }
        proof.proofDomain = box;
        if (!box.parameterA.contains(0.5) || !box.parameterB.contains(0.5)) {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            proof.proof = LC_IntersectionProof::AnalyticExclusion;
        } else {
            // y=(u-.5)^2 proves the only root is t=u=.5; deliberately return a qualified enclosure, not its point.
            const auto inner = [](const LC_Interval& interval) {
                const double radius = 0.25 * interval.width();
                return LC_Interval::hull(std::max(interval.lo(), 0.5 - radius),
                                         std::min(interval.hi(), 0.5 + radius));
            };
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            proof.proof = cusp ? LC_IntersectionProof::AnalyticCusp : LC_IntersectionProof::AnalyticTangency;
            proof.kind = Kind::Tangent;
            proof.isolationA = inner(box.parameterA);
            proof.isolationB = inner(box.parameterB);
        }
        return proof;
    };
    return curves;
}

LC_CertifiedContractionAllowance refineAllowance(const unsigned depth = 48) {
    return {std::numeric_limits<std::size_t>::max(), std::numeric_limits<std::size_t>::max(), depth};
}

void checkSameInterval(const LC_Interval& a, const LC_Interval& b) {
    CHECK(a.lo() == b.lo());
    CHECK(a.hi() == b.hi());
}

void checkSameDomain(const LC_IntersectionDomain& a, const LC_IntersectionDomain& b) {
    CHECK(a.segmentA == b.segmentA);
    CHECK(a.segmentB == b.segmentB);
    checkSameInterval(a.parameterA, b.parameterA);
    checkSameInterval(a.parameterB, b.parameterB);
}

LC_IntersectionOptions strictOptions() {
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.strict = true;
    return options;
}

void checkStrictWork(const LC_IntersectionResult& result, const LC_IntersectionOptions& options) {
    CHECK(result.work.totalBoxPairs == result.work.candidateBoxPairs + result.work.refinementBoxPairs +
                                      result.work.certificateBoxPairs);
    CHECK(result.work.totalBoxPairs <= options.maxBoxPairs);
    CHECK(result.work.generatedItems <= options.maxGeneratedItems);
    CHECK(result.work.generatedLeaves <= options.maxLeaves);
    CHECK(result.work.orderingComparisons <= options.maxOrderingComparisons);
    CHECK(result.work.validationSegmentVisits <= options.maxGeneratedItems);
    CHECK(result.work.validationNextCalls <= result.work.validationSegmentVisits);
    if (result.status != LC_IntersectionStatus::Ok) {
        CHECK(result.intersections.empty());
    }
    for (const auto& event : result.intersections) {
        CHECK(event.proof != LC_IntersectionProof::Uncertified);
        CHECK(event.isolation.parameterA.isValid());
        CHECK(event.isolation.parameterB.isValid());
        CHECK(event.proofDomain.parameterA.contains(event.isolation.parameterA.lo()));
        CHECK(event.proofDomain.parameterA.contains(event.isolation.parameterA.hi()));
        CHECK(event.proofDomain.parameterB.contains(event.isolation.parameterB.lo()));
        CHECK(event.proofDomain.parameterB.contains(event.isolation.parameterB.hi()));
    }
}

struct StrictBudgetProbe {
    std::size_t segments{0}, branches{0}, next{0}, evaluations{0}, bounds{0};
    std::size_t leaves{0}, certificates{0}, identities{0};
    bool unavailable{false}, identityUnavailable{false};
    bool malformed{false}, oversizedBranches{false};
    std::exception_ptr exception;
    enum class ThrowAt { None, Segments, Branches, Next, Bound, Evaluate, Leaf, Certificate, Identity };
    ThrowAt throwAt{ThrowAt::None};
    void check(const ThrowAt at) const { if (throwAt == at) { std::rethrow_exception(exception); } }
};

/** Exact lines, with optional conservative derivative bounds; no spline or solver dependencies. */
class StrictBudgetCurves final : public LC_ParametricCurves {
public:
    enum class Shape { Straight, LeafSplit, PairSplit, Triple };
    StrictBudgetCurves(const Shape shape, std::shared_ptr<StrictBudgetProbe> probe, const std::size_t count = 2)
        : m_shape{shape}, m_probe{std::move(probe)} {
        const auto n = shape == Shape::Triple ? 3 : count;
        for (std::size_t i = 0; i < n; ++i) {
            const bool branch = shape == Shape::Triple || shape == Shape::PairSplit;
            m_segments.push_back({branch ? i : 0, shape == Shape::Triple ? 0.5 : branch ? 0.0 : double(i),
                                  branch ? 1.0 : double(i + 1)});
        }
        if (m_probe->malformed && m_segments.size() > 1) { m_segments[1].t1 = m_segments[1].t0; }
    }
    const std::vector<LC_ParametricSegment>& segments() const override {
        ++m_probe->segments; m_probe->check(StrictBudgetProbe::ThrowAt::Segments); return m_segments;
    }
    std::size_t branchCount() const override {
        ++m_probe->branches; m_probe->check(StrictBudgetProbe::ThrowAt::Branches);
        if (m_probe->oversizedBranches) { return std::numeric_limits<std::size_t>::max(); }
        return m_shape == Shape::Triple || m_shape == Shape::PairSplit ? m_segments.size() : 1;
    }
    std::ptrdiff_t next(std::size_t) const override {
        ++m_probe->next; m_probe->check(StrictBudgetProbe::ThrowAt::Next); return -1;
    }
    bool evaluate(const std::size_t segment, const double t, RS_Vector& p, RS_Vector& d) const override {
        ++m_probe->evaluations; m_probe->check(StrictBudgetProbe::ThrowAt::Evaluate);
        const auto slope = m_shape == Shape::Triple ? double(segment) - 1 : 0.0;
        p = {t, slope * (t - 0.5)}; d = {1, slope}; return true;
    }
    bool bound(const std::size_t segment, const double a, const double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        ++m_probe->bounds; m_probe->check(StrictBudgetProbe::ThrowAt::Bound);
        const auto slope = m_shape == Shape::Triple ? double(segment) - 1 : 0.0;
        x = LC_Interval::hull(a, b); y = LC_Interval::hull(slope * (a - 0.5), slope * (b - 0.5));
        dx = LC_Interval::point(1); dy = LC_Interval::point(slope);
        if (m_shape == Shape::LeafSplit && b - a > 0.5) { dx = dy = LC_Interval::hull(-1, 1); }
        return true;
    }
    LC_AnalyticLeafCertificate certifyInjective(std::size_t, const LC_Interval&) const override {
        ++m_probe->leaves; m_probe->check(StrictBudgetProbe::ThrowAt::Leaf); return {};
    }
    LC_AnalyticIntersectionCertificate certifyIntersection(const LC_IntersectionDomain& box) const override {
        ++m_probe->certificates; m_probe->check(StrictBudgetProbe::ThrowAt::Certificate);
        if (m_shape != Shape::Triple || m_probe->unavailable) { return {}; }
        LC_AnalyticIntersectionCertificate result;
        // Distinct slopes meet only at the three free starts t=u=.5, even in these wide isolations.
        result.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
        result.proof = LC_IntersectionProof::AnalyticEndpoint; result.kind = Kind::Endpoint;
        result.proofDomain = box;
        result.isolationA = result.isolationB = LC_Interval::hull(0.5, 0.75);
        return result;
    }
    LC_AnalyticOccurrenceIdentityCertificate certifyOccurrenceIdentity(
        const LC_ParametricIntersection& a, const bool firstA,
        const LC_ParametricIntersection& b, const bool firstB) const override {
        ++m_probe->identities; m_probe->check(StrictBudgetProbe::ThrowAt::Identity);
        // These two provider-internal proofs belong to the one solver-dispatched identity callback.
        const auto ca = certifyIntersection(a.isolation);
        const auto cb = certifyIntersection(b.isolation);
        if (m_probe->identityUnavailable || ca.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique ||
            cb.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique ||
            (firstA ? a.branchA : a.branchB) != (firstB ? b.branchA : b.branchB)) { return {}; }
        return {true, a.isolation, b.isolation, LC_Interval::point(0.5)};
    }
private:
    Shape m_shape;
    std::shared_ptr<StrictBudgetProbe> m_probe;
    std::vector<LC_ParametricSegment> m_segments;
};

void checkSameStrictWork(const LC_IntersectionWorkStats& a, const LC_IntersectionWorkStats& b) {
    CHECK(a.candidateBoxPairs == b.candidateBoxPairs);
    CHECK(a.refinementBoxPairs == b.refinementBoxPairs);
    CHECK(a.certificateBoxPairs == b.certificateBoxPairs);
    CHECK(a.totalBoxPairs == b.totalBoxPairs);
    CHECK(a.generatedLeaves == b.generatedLeaves);
    CHECK(a.generatedItems == b.generatedItems);
    CHECK(a.deepestPreparation == b.deepestPreparation);
    CHECK(a.deepestPairRefinement == b.deepestPairRefinement);
    CHECK(a.deepestOrderingRefinement == b.deepestOrderingRefinement);
    CHECK(a.deepestRootRefinement == b.deepestRootRefinement);
    CHECK(a.orderingComparisons == b.orderingComparisons);
    CHECK(a.validationSegmentVisits == b.validationSegmentVisits);
    CHECK(a.validationNextCalls == b.validationNextCalls);
}

LC_IntersectionResult intersect(std::vector<const RS_Spline*> splines, const double tolerance = 1e-9) {
    LC_IntersectionOptions options;
    options.tolerance = tolerance;
    return findIntersections(SplineCurves{std::move(splines)}, options);
}

void checkWork(const LC_IntersectionResult& result, const LC_IntersectionOptions& options) {
    REQUIRE(result.work.candidateBoxPairs <= options.maxBoxPairs);
    REQUIRE(result.work.refinementBoxPairs <= options.maxBoxPairs - result.work.candidateBoxPairs);
    REQUIRE(result.work.certificateBoxPairs <=
            options.maxBoxPairs - result.work.candidateBoxPairs - result.work.refinementBoxPairs);
    CHECK(result.work.totalBoxPairs == result.work.candidateBoxPairs + result.work.refinementBoxPairs +
                                           result.work.certificateBoxPairs);
    CHECK(result.work.totalBoxPairs <= options.maxBoxPairs);
    CHECK(result.work.generatedLeaves <= options.maxLeaves);
}

/** Crossings of polylines through dense samples of each spline: an independent count. */
size_t sampledCrossings(const std::vector<const RS_Spline*>& splines) {
    std::vector<std::vector<RS_Vector>> polylines;
    for (const RS_Spline* s : splines) {
        double t0 = 0.0;
        double t1 = 0.0;
        REQUIRE(s->getParameterDomain(t0, t1));
        std::vector<RS_Vector> points;
        for (int i = 0; i <= 1000; ++i) {
            points.push_back(s->getPointAt(t0 + (t1 - t0) * i / 1000.0));
        }
        polylines.push_back(points);
    }
    auto cross = [](const RS_Vector& a, const RS_Vector& b) { return a.x * b.y - a.y * b.x; };
    size_t count = 0;
    for (size_t p = 0; p < polylines.size(); ++p) {
        for (size_t q = p; q < polylines.size(); ++q) {
            for (size_t i = 0; i + 1 < polylines[p].size(); ++i) {
                for (size_t j = (p == q) ? i + 2 : 0; j + 1 < polylines[q].size(); ++j) {
                    if (p == q && splines[p]->isClosed() && i == 0 && j + 2 == polylines[q].size()) {
                        continue; // the seam joins them
                    }
                    const RS_Vector a = polylines[p][i];
                    const RS_Vector r = polylines[p][i + 1] - a;
                    const RS_Vector c = polylines[q][j];
                    const RS_Vector s = polylines[q][j + 1] - c;
                    const double d = cross(r, s);
                    if (d == 0.0) {
                        continue;
                    }
                    const double u = cross(c - a, s) / d;
                    const double v = cross(c - a, r) / d;
                    count += (u >= 0.0 && u < 1.0 && v >= 0.0 && v < 1.0) ? 1 : 0;
                }
            }
        }
    }
    return count;
}

} // namespace

static_assert(!std::is_default_constructible_v<LC_CertifiedIntersectionSession>);
static_assert(!std::is_copy_constructible_v<LC_CertifiedIntersectionSession>);
static_assert(!std::is_copy_assignable_v<LC_CertifiedIntersectionSession>);
static_assert(std::is_nothrow_move_constructible_v<LC_CertifiedIntersectionSession>);
static_assert(std::is_nothrow_move_assignable_v<LC_CertifiedIntersectionSession>);
static_assert(!std::is_constructible_v<LC_CertifiedRootHandle, LC_ParametricIntersection>);
static_assert(!std::is_constructible_v<LC_CertifiedRootHandle, LC_CertifiedRootSnapshot>);
static_assert(!std::is_constructible_v<LC_CertifiedRootHandle, std::size_t>);

#endif
