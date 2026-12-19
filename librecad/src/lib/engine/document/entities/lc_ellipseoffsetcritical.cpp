/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Exact critical-point analysis of an ellipse offset and its refinement session.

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

namespace LC_EllipseOffsetGeometry {


bool ReferenceFrame::pointToWorld(const LC_Interval& localX, const LC_Interval& localY,
                                  LC_Interval& worldX, LC_Interval& worldY) const {
    const LC_Interval x = localX;
    const LC_Interval y = localY;
    worldX = {};
    worldY = {};
    if (!finiteInterval(x) || !finiteInterval(y)) { return false; }
    // Exact rational endpoint expressions avoid overflowing a product which centre addition cancels.
    const Rational scale = exactDouble(m_scale);
    LC_Interval candidateX, candidateY;
    if (!rationalBounds(exactDouble(m_centre.x) + scale * exactDouble(x.lo()),
                        exactDouble(m_centre.x) + scale * exactDouble(x.hi()), candidateX) ||
        !rationalBounds(exactDouble(m_centre.y) + scale * exactDouble(y.lo()),
                        exactDouble(m_centre.y) + scale * exactDouble(y.hi()), candidateY)) { return false; }
    worldX = candidateX;
    worldY = candidateY;
    return true;
}


struct CriticalRefinementSession::Impl {
    enum class Step { Ok, Unavailable, Contradiction };
    struct Record { CriticalOccurrence original; CriticalOccurrenceSnapshot current; };
    std::shared_ptr<const CriticalProvenance> provenance;
    std::shared_ptr<const void> issuer;
    std::weak_ptr<const void> budgetIdentity;
    LC_OffsetCheckLimits ceilings;
    std::vector<Record> records;
    CriticalCanonicalBounds canonical;
    unsigned depth = 0;
    CheckWork lastWork{};
    bool terminal = false;
    bool limited = false;

    bool matches(const std::weak_ptr<const void>& identity, const std::shared_ptr<const void>& owner) const {
        return !identity.expired() && owner && !identity.owner_before(owner) && !owner.owner_before(identity);
    }
    bool handle(const CriticalOccurrenceHandle& handle) const {
        return matches(handle.m_issuer, issuer) && handle.m_index < records.size();
    }
    Step scalar(CriticalCanonicalBounds& next) const {
        const auto& p = *provenance;
        const Rational low = exactDouble(canonical.variable.lo());
        const Rational high = exactDouble(canonical.variable.hi());
        if (p.residual(low) > 0 || p.residual(high) < 0) { return Step::Contradiction; }
        const Rational mid = (low + high) / 2;
        const Rational value = p.residual(mid);
        const Rational zLow = canonical.complement ? Rational{1 - high} : low;
        const Rational zHigh = canonical.complement ? Rational{1 - low} : high;
        // g(u)=-P(1-u) still has positive derivative P'(1-u); P' increases in z.
        const Rational dLow = p.kernel.derivative(zLow);
        const Rational dHigh = p.kernel.derivative(zHigh);
        if (dLow <= 0 || dHigh < dLow) { return Step::Contradiction; }
        const Rational a = mid - value / dLow;
        const Rational b = mid - value / dHigh;
        const Rational newLow = std::max(low, std::min(a, b));
        const Rational newHigh = std::min(high, std::max(a, b));
        if (newLow > newHigh) { return Step::Contradiction; }
        LC_Interval enclosure;
        if (!rationalBounds(newLow, newHigh, enclosure)) { return Step::Unavailable; }
        next.variable = intersect(canonical.variable, enclosure);
        return finiteInterval(next.variable) && p.residual(exactDouble(next.variable.lo())) <= 0 &&
            p.residual(exactDouble(next.variable.hi())) >= 0 ? Step::Ok : Step::Contradiction;
    }
    Step inverse(CriticalCanonicalBounds& next) const {
        const LC_Interval prior = canonical.inverseAngle;
        LC_Interval c, s, cm, sm;
        const double mid = prior.lo() + 0.5 * (prior.hi() - prior.lo());
        if (!referenceTrig(prior, c, s) || !referenceTrig(LC_Interval::point(mid), cm, sm)) { return Step::Unavailable; }
        const LC_Interval residual = sqr(sm) - next.variable;
        const LC_Interval derivative = LC_Interval::point(2.0) * s * c;
        if (!finiteInterval(residual) || !finiteInterval(derivative)) { return Step::Unavailable; }
        next.inverseAngle = prior;
        const LC_Interval newton = derivative.isPositive() ? LC_Interval::point(mid) - residual / derivative :
            LC_Interval{};
        if (finiteInterval(newton)) {
            next.inverseAngle = intersect(prior, newton);
            if (!finiteInterval(next.inverseAngle)) { return Step::Contradiction; }
        } else if (residual.hi() < 0.0) {
            next.inverseAngle = LC_Interval::hull(mid, prior.hi());
        } else if (residual.lo() > 0.0) {
            next.inverseAngle = LC_Interval::hull(prior.lo(), mid);
        }
        // Mean-value interval Newton encloses the SAME retained alpha; U is never replaced by its midpoint.
        return finiteInterval(next.inverseAngle) ? Step::Ok : Step::Unavailable;
    }
    Step consistent(const CriticalCanonicalBounds& next) const {
        LC_Interval c, s;
        // Existence/identity come from the factory and the two mean-value contractions, NOT this overlap test.
        if (!finiteInterval(next.variable) || !finiteInterval(next.inverseAngle)) { return Step::Unavailable; }
        if (next.variable.lo() < 0.0 || next.variable.hi() > 0.5 || next.inverseAngle.lo() <= 0.0 ||
            next.inverseAngle.hi() >= 0.5 * realPi().lo() || next.complement != provenance->initial.complement ||
            provenance->residual(exactDouble(next.variable.lo())) > 0 ||
            provenance->residual(exactDouble(next.variable.hi())) < 0) { return Step::Contradiction; }
        if (!referenceTrig(next.inverseAngle, c, s)) { return Step::Unavailable; }
        const LC_Interval values = sqr(s);
        if (!finiteInterval(values)) { return Step::Unavailable; }
        return finiteInterval(intersect(values, next.variable)) ? Step::Ok : Step::Contradiction;
    }
};

class CriticalBuilder {
public:
    CriticalBuilder(const RS_EllipseData& basis, const double distance, const ReferenceFrame& frame,
                    WorkBudget& budget)
        : m_basis{basis}, m_distance{distance}, m_frame{frame}, m_budget{budget}, m_kernel{basis, distance},
          m_piLow{exactDouble(realPi().lo())}, m_piHigh{exactDouble(realPi().hi())},
          m_duration{exactDouble(frame.parameterEnd())} {
        m_start = {exactDouble(frame.sourceSweep().start), 0};
        m_end = {exactDouble(frame.sourceSweep().whole ? frame.sourceSweep().start : basis.angle2), 0};
        if (frame.sourceSweep().whole || (!basis.reversed && basis.angle2 < basis.angle1) ||
            (basis.reversed && basis.angle2 > basis.angle1)) {
            m_end.pi = basis.reversed ? -2 : 2;
        }
        m_extent = {m_end.constant - m_start.constant, m_end.pi - m_start.pi};
    }

    CriticalAnalysis run() {
        if (!prepare()) { return result(); }
        CriticalAnalysis out;
        out.status = LC_IntersectionStatus::Ok;
        out.work = m_budget.consumed();
        out.adapter = std::move(m_adapter);
        return out;
    }

    CriticalRetainedAnalysis runRetained() {
        CriticalRetainedAnalysis out;
        const auto finish = [&]() {
            out.work = m_budget.consumed();
            if (m_budget.status() == BudgetStatus::LimitExceeded) {
                out.status = LC_IntersectionStatus::LimitExceeded;
                out.reason = CriticalAnalysis::Reason::None;
            }
            return std::move(out);
        };
        if (!prepare()) {
            const auto failed = result();
            out.status = failed.status;
            out.reason = failed.reason;
            return finish();
        }
        out.status = LC_IntersectionStatus::Ok;
        const auto& occurrences = m_adapter->criticalOccurrences();
        const bool canonical = m_adapter->regime() == CriticalRegime::IntermediateThresholds;
        const bool token = !m_budget.m_identity;
        const std::size_t fixed = 3 + std::size_t(canonical) + std::size_t(token);
        if (occurrences.size() > std::numeric_limits<std::size_t>::max() - fixed) {
            m_budget.latchLimitExceeded();
            return finish();
        }
        std::vector<CriticalRefinementSession::Impl::Record> records;
        if (fixed + occurrences.size() > m_budget.remainingVertices()) {
            m_budget.latchLimitExceeded();
            return finish();
        }
        if (!reserveAdditional(records, occurrences.size(), m_budget)) { return finish(); }
        // Extra retained records are admitted only after their publication capacity is prepared.
        if (!m_budget.adoptWork({0, fixed + occurrences.size(), 1})) {
            return finish();
        }
        out.status = LC_IntersectionStatus::AmbiguousTopology;
        out.reason = CriticalAnalysis::Reason::UnresolvedGeometry;
        auto provenance = std::make_shared<const CriticalProvenance>(m_basis, m_frame, m_kernel,
            m_piLow, m_piHigh, m_duration, m_start, m_extent, m_canonical, m_scalarDepth);
        auto impl = std::make_unique<CriticalRefinementSession::Impl>();
        impl->records = std::move(records);
        impl->provenance = provenance;
        impl->canonical = m_canonical;
        impl->depth = m_scalarDepth;
        impl->ceilings = m_budget.m_limits;
        if (canonical) {
            const auto common = impl->consistent(impl->canonical);
            if (common != CriticalRefinementSession::Impl::Step::Ok) {
                if (common == CriticalRefinementSession::Impl::Step::Contradiction) {
                    out.status = LC_IntersectionStatus::InvalidInput;
                    out.reason = CriticalAnalysis::Reason::None;
                }
                return finish();
            }
        }
        for (const auto& occurrence : occurrences) {
            if (!m_budget.consumePairs(1)) { return finish(); }
            CriticalOccurrenceSnapshot snapshot;
            snapshot.occurrence = occurrence;
            snapshot.admittedRounds = m_scalarDepth;
            if (canonical) {
                snapshot.canonical = m_canonical;
                LC_Interval parameter;
                if (!provenance->map(occurrence, m_canonical.inverseAngle, parameter, m_budget)) { return finish(); }
                snapshot.occurrence.parameter = intersect(occurrence.parameter, parameter);
                if (!finiteInterval(snapshot.occurrence.parameter)) { return finish(); }
            }
            if (!provenance->image(occurrence, m_canonical.variable, snapshot.imageX, snapshot.imageY, m_budget)) {
                return finish();
            }
            impl->records.push_back({occurrence, snapshot});
        }
        impl->issuer = std::make_shared<const unsigned char>(0);
        if (token) { m_budget.m_identity = std::make_shared<const unsigned char>(0); }
        impl->budgetIdentity = m_budget.m_identity;
        impl->lastWork = m_budget.consumed();
        // The adapter is immutable thereafter; the session owns independent mutable brackets/caches.
        m_adapter->m_provenance = std::move(provenance);
        out.refinement.reset(new CriticalRefinementSession{std::move(impl)});
        out.adapter = std::move(m_adapter);
        out.status = LC_IntersectionStatus::Ok;
        out.reason = CriticalAnalysis::Reason::None;
        return finish();
    }

private:
    struct Axis { int index; LC_Interval parameter; bool atStart; bool atEnd; };
    const RS_EllipseData& m_basis;
    double m_distance;
    ReferenceFrame m_frame;
    WorkBudget& m_budget;
    CriticalKernel m_kernel;
    Rational m_piLow;
    Rational m_piHigh;
    Rational m_duration;
    ExactAngle m_start;
    ExactAngle m_end;
    ExactAngle m_extent;
    std::unique_ptr<CriticalAdapter> m_adapter;
    std::vector<Axis> m_axes;
    LC_Interval m_beta;
    CriticalCanonicalBounds m_canonical;
    unsigned m_scalarDepth = 0;
    CriticalAnalysis::Reason m_reason = CriticalAnalysis::Reason::UnresolvedGeometry;

    bool prepare() {
        const auto regime = classify();
        if (!regime) { return false; }
        m_adapter.reset(new CriticalAdapter{m_frame, *regime});
        return axes() && occurrences() && regions() && joins() && preflight();
    }
    int direction() const { return m_basis.reversed ? -1 : 1; }
    bool unresolved() {
        m_reason = CriticalAnalysis::Reason::UnresolvedGeometry;
        return false;
    }
    CriticalAnalysis result() const {
        CriticalAnalysis out;
        out.work = m_budget.consumed();
        out.status = m_budget.status() == BudgetStatus::LimitExceeded ? LC_IntersectionStatus::LimitExceeded :
            m_budget.status() == BudgetStatus::InvalidInput ? LC_IntersectionStatus::InvalidInput :
            LC_IntersectionStatus::AmbiguousTopology;
        out.reason = out.status == LC_IntersectionStatus::AmbiguousTopology ? m_reason : CriticalAnalysis::Reason::None;
        return out;
    }
    bool generated(const std::size_t count, const unsigned depth) {
        if (depth > m_budget.depthLimit()) {
            m_budget.latchLimitExceeded();
            return false;
        }
        return m_budget.consumeVertices(count);
    }
    bool split(const unsigned depth) {
        if (depth >= m_budget.depthLimit()) {
            m_budget.latchLimitExceeded();
            return false;
        }
        return m_budget.admitSubdivision(SubdivisionKind::Proof);
    }
    std::optional<CriticalRegime> classify() {
        if (m_distance >= 0.0) {
            return CriticalRegime::PositiveFactor;
        }
        if (m_basis.ratio == 1.0 && m_kernel.distanceSquared == m_kernel.axisSquared) {
            m_reason = CriticalAnalysis::Reason::CollapsedCircle;
            return {};
        }
        const Rational minimum = m_kernel.axisSquared * m_kernel.r2 * m_kernel.r2;
        if (m_kernel.distanceSquared < minimum) {
            return CriticalRegime::PositiveFactor;
        }
        if (m_kernel.distanceSquared == minimum) {
            return CriticalRegime::MinimumStationary;
        }
        const Rational maximum = m_kernel.distanceSquared * m_kernel.r2;
        if (maximum > m_kernel.axisSquared) {
            return CriticalRegime::NegativeFactor;
        }
        return maximum == m_kernel.axisSquared ? CriticalRegime::MaximumStationary :
            CriticalRegime::IntermediateThresholds;
    }
    ExactAngle angle(const double t) const {
        const Rational fraction = exactDouble(t) / m_duration;
        return {m_start.constant + m_extent.constant * fraction, m_start.pi + m_extent.pi * fraction};
    }
    bool angleBounds(const ExactAngle& a, LC_Interval& out) const {
        return exactAngleBounds(a, m_piLow, m_piHigh, out);
    }
    int compareAxis(const int index, const ExactAngle& endpoint) const {
        const Rational coefficient = Rational{index} / 2 - endpoint.pi;
        if (coefficient == 0) {
            return endpoint.constant == 0 ? 0 : endpoint.constant < 0 ? 1 : -1;
        }
        const Rational low = coefficient * (coefficient < 0 ? m_piHigh : m_piLow) - endpoint.constant;
        const Rational high = coefficient * (coefficient < 0 ? m_piLow : m_piHigh) - endpoint.constant;
        // Pi is STRICTLY between these rational constants; equality to a bracket edge is not axis membership.
        if (low >= 0) { return 1; }
        if (high <= 0) { return -1; }
        return 2;
    }
    bool mapAngle(const ExactAngle& low, const ExactAngle& high, LC_Interval& out) const {
        std::array<Rational, 4> values;
        std::size_t i = 0;
        for (const ExactAngle* endpoint : {&low, &high}) {
            for (const Rational* pi : {&m_piLow, &m_piHigh}) {
                const Rational denominator = m_extent.constant + m_extent.pi * *pi;
                if (denominator == 0 || (denominator < 0) != m_basis.reversed) {
                    return false;
                }
                values[i++] = m_duration * (endpoint->constant - m_start.constant +
                    (endpoint->pi - m_start.pi) * *pi) / denominator;
            }
        }
        // A linear-fractional function of pi has constant derivative sign on this nonzero denominator.
        std::size_t lowIndex, highIndex;
        return rangeOfFour(values, lowIndex, highIndex, m_budget) &&
            rationalBounds(values[lowIndex], values[highIndex], out);
    }
    bool axes() {
        for (int index = -8; index <= 12; ++index) {
            if (!m_budget.consumePairs(1)) { return false; }
            const int a = compareAxis(index, m_start);
            const int b = compareAxis(index, m_end);
            if ((a != 2 && direction() * a < 0) || (b != 2 && direction() * b > 0)) { continue; }
            if (a == 2 || b == 2) { return unresolved(); }
            if (m_budget.remainingVertices() == 0) { m_budget.latchLimitExceeded(); return false; }
            if (!reserveAdditional(m_axes, 1, m_budget) || !generated(1, 0)) { return false; }
            LC_Interval parameter;
            const ExactAngle axis{0, Rational{index} / 2};
            if (a == 0) { parameter = LC_Interval::point(0.0); }
            else if (b == 0) { parameter = LC_Interval::point(m_frame.parameterEnd()); }
            else if (!mapAngle(axis, axis, parameter)) { return unresolved(); }
            const double lo = std::max(0.0, parameter.lo());
            const double hi = std::min(m_frame.parameterEnd(), parameter.hi());
            if (!(lo <= hi)) { return unresolved(); }
            m_axes.push_back({index, LC_Interval::hull(lo, hi), a == 0, b == 0});
        }
        if (!orderByParameter(m_axes, m_budget)) { return false; }
        for (std::size_t i = 1; i < m_axes.size(); ++i) {
            if (!m_budget.consumePairs(1)) { return false; }
            if (m_axes[i - 1].parameter.hi() > m_axes[i].parameter.lo()) { return unresolved(); }
        }
        return true;
    }
    int sign(const ExactAngle& first, const ExactAngle& last) const {
        return exactFactorSign(m_kernel, m_piLow, m_piHigh, first, last);
    }
    bool cuspAngle() {
        if (!generated(1, 0) || !m_budget.consumePairs(1)) { return false; }
        const auto& k = m_kernel;
        const Rational positive = k.polynomial(Rational{1});
        Rational zHigh = std::min(Rational{1}, Rational{-k.coefficient[0] / k.coefficient[1]});
        const Rational squareUpper = dyadicRootUpper(-k.coefficient[0] / k.coefficient[2], 2);
        const Rational cubeUpper = dyadicRootUpper(-k.coefficient[0] / k.coefficient[3], 3);
        if (!(squareUpper > 0 && cubeUpper > 0)) { return unresolved(); }
        zHigh = std::min(zHigh, std::min(squareUpper, cubeUpper));
        const Rational zLow = -k.coefficient[0] /
            (k.coefficient[1] + k.coefficient[2] * zHigh + k.coefficient[3] * zHigh * zHigh);
        const Rational wLow = positive / (3 * k.axisSquared * k.difference);
        const Rational wHigh = std::min(Rational{1}, Rational{positive /
            (k.axisSquared * k.difference * (3 - 3 * k.difference + k.difference * k.difference))});
        // Select the SMALL variable by the exact root location, not by competing loose upper bounds.
        const Rational half = Rational{1} / 2;
        const bool complement = k.polynomial(half) < 0;
        const Rational selectedHigh = std::min(half, complement ? wHigh : zHigh);
        LC_Interval variable;
        if (!rationalBounds(complement ? wLow : zLow, selectedHigh, variable)) { return unresolved(); }
        double lo = std::max(0.0, variable.lo());
        double hi = std::min(1.0, variable.hi());
        const auto residual = [&k, complement](const double t) -> Rational {
            return complement ? Rational{-k.polynomial(1 - exactDouble(t))} : k.polynomial(exactDouble(t));
        };
        for (unsigned depth = 0;; ++depth) {
            if (depth != 0 && !m_budget.consumePairs(1)) { return false; }
            if (depth == 8 || lo == hi) { break; }
            const double mid = lo + 0.5 * (hi - lo);
            if (!(lo < mid && mid < hi)) {
                // Adjacent doubles can already enclose the unique monotone scalar root completely.
                if (residual(lo) <= 0 && residual(hi) >= 0) { break; }
                return unresolved();
            }
            if (!split(depth) || !m_budget.checkDepth(depth + 1)) { return false; }
            m_scalarDepth = depth + 1;
            const Rational value = residual(mid);
            if (value == 0) { lo = hi = mid; }
            else if (value < 0) { lo = mid; }
            else { hi = mid; }
        }
        variable = LC_Interval::hull(lo, hi);
        const LC_Interval root = sqrt(variable);
        const LC_Interval denominator = sqrt(LC_Interval::point(1.0) - variable);
        if (!finiteInterval(root) || !finiteInterval(denominator) || !denominator.isPositive()) { return unresolved(); }
        // x <= asin(x) <= x/sqrt(1-x^2), proved by integrating its increasing derivative.
        const LC_Interval upper = root / denominator;
        if (!finiteInterval(upper)) { return unresolved(); }
        const LC_Interval inverse = LC_Interval::hull(root.lo(), upper.hi());
        m_canonical = {variable, inverse, complement};
        m_beta = complement ? scaled(realPi(), -1) - inverse : inverse;
        return finiteInterval(m_beta) && m_beta.lo() > 0.0 && m_beta.hi() < realPi().lo() * 0.5;
    }
    int compareCusp(const int quadrant, const ExactAngle& endpoint) const {
        const int first = compareAxis(quadrant, endpoint);
        const int last = compareAxis(quadrant + 1, endpoint);
        if (first != 2 && first >= 0) { return 1; }
        if (last != 2 && last <= 0) { return -1; }
        if (first == 2 || last == 2) { return 2; }
        const int value = sign(endpoint, endpoint);
        return value == 2 ? 2 : (quadrant % 2 == 0 ? -value : value);
    }
    bool appendOccurrence(const LC_Interval& parameter, const CriticalKind kind, const int index,
                          const bool atStart, const bool atEnd) {
        if (m_budget.remainingVertices() == 0) { m_budget.latchLimitExceeded(); return false; }
        if (!reserveAdditional(m_adapter->m_occurrences, 1, m_budget) || !generated(1, 0)) { return false; }
        const int quadrant = (index % 4 + 4) % 4;
        m_adapter->m_occurrences.push_back({parameter, kind,
            kind == CriticalKind::SimpleCusp ? CriticalProof::MonotonePolynomial : CriticalProof::ExactAxisThreshold,
            quadrant, (index - quadrant) / 4, atStart, atEnd});
        return true;
    }
    bool occurrences() {
        const auto regime = m_adapter->m_regime;
        if (regime == CriticalRegime::MinimumStationary || regime == CriticalRegime::MaximumStationary) {
            for (const auto& axis : m_axes) {
                if (!m_budget.consumePairs(1)) { return false; }
                const bool major = axis.index % 2 == 0;
                if (major == (regime == CriticalRegime::MinimumStationary) &&
                    !appendOccurrence(axis.parameter, CriticalKind::CriticalStationary, axis.index,
                                      axis.atStart, axis.atEnd)) { return false; }
            }
        } else if (regime == CriticalRegime::IntermediateThresholds) {
            if (!cuspAngle()) { return false; }
            for (int quadrant = -8; quadrant < 12; ++quadrant) {
                if (!m_budget.consumePairs(1)) { return false; }
                const int a = compareCusp(quadrant, m_start);
                const int b = compareCusp(quadrant, m_end);
                if ((a != 2 && direction() * a < 0) || (b != 2 && direction() * b > 0)) { continue; }
                if (a == 2 || b == 2) { return unresolved(); }
                const bool even = quadrant % 2 == 0;
                const ExactAngle low{exactDouble(even ? m_beta.lo() : -m_beta.hi()),
                                     Rational{even ? quadrant : quadrant + 1} / 2};
                const ExactAngle high{exactDouble(even ? m_beta.hi() : -m_beta.lo()), low.pi};
                LC_Interval parameter;
                if (!mapAngle(low, high, parameter)) { return unresolved(); }
                const double lo = std::max(0.0, parameter.lo());
                const double hi = std::min(m_frame.parameterEnd(), parameter.hi());
                if (!(lo <= hi) || !appendOccurrence(LC_Interval::hull(lo, hi), CriticalKind::SimpleCusp,
                                                    quadrant, false, false)) { return false; }
            }
        }
        auto& occurrences = m_adapter->m_occurrences;
        if (!orderByParameter(occurrences, m_budget)) { return false; }
        for (std::size_t i = 1; i < occurrences.size(); ++i) {
            if (!m_budget.consumePairs(1)) { return false; }
            if (!(occurrences[i - 1].parameter.hi() < occurrences[i].parameter.lo())) { return unresolved(); }
        }
        return true;
    }
    std::optional<InjectivityProof> prove(const double from, const double to) const {
        const ExactAngle first = angle(m_basis.reversed ? to : from);
        const ExactAngle last = angle(m_basis.reversed ? from : to);
        LC_Interval a;
        LC_Interval b;
        if (!angleBounds(first, a) || !angleBounds(last, b)) { return {}; }
        const LC_Interval width = LC_Interval::point(b.hi()) - LC_Interval::point(a.lo());
        if (!finiteInterval(width) || !(width.hi() < realPi().lo())) { return {}; }
        const auto regime = m_adapter->m_regime;
        if (regime != CriticalRegime::IntermediateThresholds) {
            return regime == CriticalRegime::MinimumStationary || regime == CriticalRegime::MaximumStationary ?
                InjectivityProof::StationaryProjection : InjectivityProof::RegularProjection;
        }
        for (int q = -8; q < 12; ++q) {
            if (!m_budget.consumePairs(1)) { return {}; }
            const int left = compareAxis(q, first);
            const int right = compareAxis(q + 1, last);
            if (left != 2 && right != 2 && left <= 0 && right >= 0) {
                // On one true quadrant F and sin(eta_c-eta) change sign together.
                // Their product has one sign, with only an isolated zero: its integral is strictly monotone.
                return InjectivityProof::SingleCuspProjection;
            }
        }
        if (sign(first, last) != 2) { return InjectivityProof::RegularProjection; }
        if (from < 0.0 || to > m_frame.parameterEnd()) { return {}; }
        std::size_t roots = 0;
        for (const auto& occurrence : m_adapter->m_occurrences) {
            if (!m_budget.consumePairs(1)) { return {}; }
            if (occurrence.parameter.hi() < from || occurrence.parameter.lo() > to) { continue; }
            if (!(from < occurrence.parameter.lo() && occurrence.parameter.hi() < to)) { return {}; }
            ++roots;
        }
        return roots == 1 ? std::optional<InjectivityProof>{InjectivityProof::SingleCuspProjection} :
            std::optional<InjectivityProof>{};
    }
    bool addRegions(const double from, const double to, const bool band) {
        if (from == to) { return true; }
        struct Box { double from; double to; unsigned depth; };
        std::vector<Box> pending;
        if (m_budget.remainingVertices() == 0) { m_budget.latchLimitExceeded(); return false; }
        const auto splits = std::min<std::size_t>(m_budget.depthLimit(), (m_budget.remainingVertices() - 1) / 2);
        if (splits == std::numeric_limits<std::size_t>::max() ||
            !reserveAdditional(pending, splits + 1, m_budget) || !generated(1, 0)) { return false; }
        pending.push_back({from, to, 0});
        while (!pending.empty()) {
            if (!m_budget.consumePairs(1)) { return false; }
            const Box box = pending.back();
            pending.pop_back();
            if (!m_budget.checkDepth(box.depth)) { return false; }
            const auto proof = prove(box.from, box.to);
            if (proof) {
                if (!reserveAdditional(m_adapter->m_regions, 1, m_budget) ||
                    !reserveAdditional(m_adapter->m_segments, 1, m_budget)) { return false; }
                const LC_ParametricSegment segment{0, box.from, box.to};
                m_adapter->m_regions.push_back({segment, band, *proof});
                m_adapter->m_segments.push_back(segment);
                continue;
            }
            const double mid = box.from + 0.5 * (box.to - box.from);
            if (!(box.from < mid && mid < box.to)) { return unresolved(); }
            if (std::size_t{2} > pending.max_size() - pending.size() || pending.size() + 2 > pending.capacity()) {
                m_budget.latchLimitExceeded();
                return false;
            }
            if (!split(box.depth)) { return false; }
            pending.push_back({mid, box.to, box.depth + 1});
            pending.push_back({box.from, mid, box.depth + 1});
        }
        return true;
    }
    bool regions() {
        double cursor = 0.0;
        for (const auto& axis : m_axes) {
            if (!m_budget.consumePairs(1)) { return false; }
            if (!addRegions(cursor, axis.parameter.lo(), false) ||
                !addRegions(axis.parameter.lo(), axis.parameter.hi(), true)) { return false; }
            cursor = axis.parameter.hi();
        }
        return addRegions(cursor, m_frame.parameterEnd(), false) && !m_adapter->m_segments.empty();
    }
    bool joins() {
        const auto& segments = m_adapter->m_segments;
        for (std::size_t i = 1; i < segments.size(); ++i) {
            if (m_budget.remainingVertices() == 0) { m_budget.latchLimitExceeded(); return false; }
            if (!reserveAdditional(m_adapter->m_joins, 1, m_budget) || !generated(1, 0) ||
                !m_budget.consumePairs(1)) { return false; }
            const double join = segments[i].t0;
            double from = segments[i - 1].t0 + 0.5 * (join - segments[i - 1].t0);
            double to = join + 0.5 * (segments[i].t1 - join);
            if (from == join) { from = segments[i - 1].t0; }
            if (to == join) { to = segments[i].t1; }
            for (unsigned depth = 0;; ++depth) {
                if ((depth != 0 && !m_budget.consumePairs(1)) || !m_budget.checkDepth(depth)) { return false; }
                if (prove(from, to)) { break; }
                const double left = from + 0.5 * (join - from);
                const double right = join + 0.5 * (to - join);
                const bool leftMoves = from < left && left < join;
                const bool rightMoves = join < right && right < to;
                if (!leftMoves && !rightMoves) { return unresolved(); }
                if (!split(depth)) { return false; }
                // An adjacent-double side stays intact; the next examination proves the WHOLE narrowed span.
                if (leftMoves) { from = left; }
                if (rightMoves) { to = right; }
            }
            m_adapter->m_joins.push_back({from, to});
        }
        if (m_frame.sourceSweep().whole) {
            if (!generated(1, 0) || !m_budget.consumePairs(1)) { return false; }
            const double extent = m_frame.parameterEnd();
            const double width = 0.125 * std::min(segments.front().t1, extent - segments.back().t0);
            const double last = extent - width;
            // last and extent are within a factor two, so this subtraction is exact (Sterbenz).
            if (!(width > 0.0 && last < extent) || !prove(last - extent, width)) { return unresolved(); }
            m_adapter->m_seam = CriticalAdapter::JoinProof{last, width};
        }
        return true;
    }
    bool preflight() {
        for (const auto& segment : m_adapter->m_segments) {
            if (!m_budget.consumePairs(1)) { return false; }
            LC_CurveJetBounds bounds;
            if (!m_frame.boundOffsetJet(segment.t0, segment.t1, bounds)) { return unresolved(); }
            for (const double t : {segment.t0, segment.t0 + 0.5 * (segment.t1 - segment.t0), segment.t1}) {
                if (!m_budget.consumePairs(1)) { return false; }
                LC_CurveJet seed;
                if (!m_frame.boundOffsetJet(t, t, bounds) || !m_frame.offsetJet(t, seed) ||
                    !isFinite2D(seed.point) || !isFinite2D(seed.first)) { return unresolved(); }
            }
        }
        return true;
    }
};

CriticalAnalysis analyseCritical(const RS_EllipseData& basis, const double signedDistance, WorkBudget& budget) {
    CriticalAnalysis out;
    const auto snapshot = [&]() {
        out.work = budget.consumed();
        if (budget.status() == BudgetStatus::LimitExceeded) { out.status = LC_IntersectionStatus::LimitExceeded; }
        return std::move(out);
    };
    if (budget.status() != BudgetStatus::Ok) { return snapshot(); }
    const auto domain = sweep(basis);
    if (!isFinite2D(basis.center) || !isFinite2D(basis.majorP) ||
        !(basis.majorP.x != 0.0 || basis.majorP.y != 0.0) || !std::isfinite(basis.ratio) ||
        !(basis.ratio > 0.0 && basis.ratio <= 1.0) || !std::isfinite(signedDistance) || !domain ||
        (!domain->whole && (!(basis.angle1 >= 0.0 && basis.angle1 < turn) ||
                            !(basis.angle2 >= 0.0 && basis.angle2 < turn)))) { return snapshot(); }
    if (!budget.adoptWork({0, 1, 1})) { return snapshot(); }
    const auto reference = ReferenceFrame::create(basis, signedDistance);
    if (!reference) {
        out.status = LC_IntersectionStatus::AmbiguousTopology;
        out.reason = CriticalAnalysis::Reason::UnresolvedGeometry;
        return snapshot();
    }
    return CriticalBuilder{basis, signedDistance, *reference, budget}.run();
}

CriticalRetainedAnalysis analyseCriticalRetained(const RS_EllipseData& basis, const double signedDistance,
                                               WorkBudget& budget) {
    CriticalRetainedAnalysis out;
    const auto finish = [&]() {
        out.work = budget.consumed();
        if (budget.status() == BudgetStatus::LimitExceeded) { out.status = LC_IntersectionStatus::LimitExceeded; }
        return std::move(out);
    };
    if (budget.status() != BudgetStatus::Ok) { return finish(); }
    const auto domain = sweep(basis);
    if (!isFinite2D(basis.center) || !isFinite2D(basis.majorP) ||
        !(basis.majorP.x != 0.0 || basis.majorP.y != 0.0) || !std::isfinite(basis.ratio) ||
        !(basis.ratio > 0.0 && basis.ratio <= 1.0) || !std::isfinite(signedDistance) || !domain ||
        (!domain->whole && (!(basis.angle1 >= 0.0 && basis.angle1 < turn) ||
                            !(basis.angle2 >= 0.0 && basis.angle2 < turn)))) { return finish(); }
    if (!budget.adoptWork({0, 1, 1})) { return finish(); }
    const auto reference = ReferenceFrame::create(basis, signedDistance);
    if (!reference) {
        out.status = LC_IntersectionStatus::AmbiguousTopology;
        out.reason = CriticalAnalysis::Reason::UnresolvedGeometry;
        return finish();
    }
    return CriticalBuilder{basis, signedDistance, *reference, budget}.runRetained();
}

CriticalRefinementSession::CriticalRefinementSession(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
CriticalRefinementSession::~CriticalRefinementSession() = default;
CriticalRefinementSession::CriticalRefinementSession(CriticalRefinementSession&&) noexcept = default;
CriticalRefinementSession& CriticalRefinementSession::operator=(CriticalRefinementSession&&) noexcept = default;

std::size_t CriticalRefinementSession::occurrenceCount() const {
    return m_impl && !m_impl->terminal ? m_impl->records.size() : 0;
}

CriticalOccurrenceHandle CriticalRefinementSession::occurrenceHandle(const std::size_t index) const {
    CriticalOccurrenceHandle handle;
    if (index < occurrenceCount()) {
        handle.m_issuer = m_impl->issuer;
        handle.m_index = index;
    }
    return handle;
}

std::optional<CriticalOccurrenceSnapshot> CriticalRefinementSession::snapshot(const CriticalOccurrenceHandle& handle) const {
    if (!m_impl || m_impl->terminal || !m_impl->handle(handle)) { return {}; }
    auto out = m_impl->records[handle.m_index].current;
    // Geometry is atomically staged; admitted failed work still belongs to ALL symmetric occurrences.
    out.admittedRounds = m_impl->depth;
    return out;
}

CheckWork CriticalRefinementSession::lastMatchingWork() const { return m_impl ? m_impl->lastWork : CheckWork{}; }

CriticalContractionResult CriticalRefinementSession::contract(const CriticalOccurrenceHandle& handle,
                                                            WorkBudget& budget) {
    CriticalContractionResult out;
    if (!m_impl) { return out; }
    auto& state = *m_impl;
    out.work = state.lastWork;
    if (!state.matches(state.budgetIdentity, budget.m_identity)) { return out; }
    out.workSource = CriticalWorkSource::CurrentBudget;
    out.work = budget.consumed();
    if (!state.handle(handle)) { return out; }
    const auto finish = [&]() {
        state.lastWork = budget.consumed();
        out.work = state.lastWork;
        if (budget.status() == BudgetStatus::LimitExceeded) {
            state.limited = true;
            out.status = LC_IntersectionStatus::LimitExceeded;
            out.snapshot.reset();
        }
        return out;
    };
    if (state.terminal) { return finish(); }
    if (state.limited || budget.status() == BudgetStatus::LimitExceeded) {
        state.limited = true;
        out.status = LC_IntersectionStatus::LimitExceeded;
        return finish();
    }
    if (budget.status() != BudgetStatus::Ok) {
        state.terminal = true;
        return finish();
    }
    if (state.records[handle.m_index].original.kind == CriticalKind::CriticalStationary) {
        out.status = LC_IntersectionStatus::AmbiguousTopology;
        return finish();
    }
    const auto limit = [&]() {
        budget.latchLimitExceeded();
        state.limited = true;
        out.status = LC_IntersectionStatus::LimitExceeded;
        return finish();
    };
    if (state.depth >= state.ceilings.maxDepth || state.depth >= budget.depthLimit()) { return limit(); }
    const auto vertices = [&](const std::size_t count) {
        if (!budget.consumeVertices(count)) { return false; }
        out.entered.vertices += count;
        return true;
    };
    const auto pair = [&]() {
        if (!budget.consumePairs(1)) { return false; }
        ++out.entered.distancePairs;
        return true;
    };
    try {
        if (!vertices(1) || !pair()) { return limit(); }
        ++state.depth; // Admitted level; failed later work must never reset this history.
        if (!budget.checkDepth(state.depth)) { return limit(); }
        out.entered.deepest = state.depth;
        CriticalCanonicalBounds next = state.canonical;
        const auto scalar = state.scalar(next);
        if (scalar != Impl::Step::Ok) {
            state.terminal = scalar == Impl::Step::Contradiction;
            out.status = state.terminal ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology;
            return finish();
        }
        if (!pair()) { return limit(); }
        const auto inverse = state.inverse(next);
        if (inverse != Impl::Step::Ok) {
            state.terminal = inverse == Impl::Step::Contradiction;
            out.status = state.terminal ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology;
            return finish();
        }
        if (!pair()) { return limit(); }
        const auto common = state.consistent(next);
        if (common != Impl::Step::Ok) {
            state.terminal = common == Impl::Step::Contradiction;
            out.status = state.terminal ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::AmbiguousTopology;
            return finish();
        }
        if (next.variable.lo() == state.canonical.variable.lo() &&
            next.variable.hi() == state.canonical.variable.hi() &&
            next.inverseAngle.lo() == state.canonical.inverseAngle.lo() &&
            next.inverseAngle.hi() == state.canonical.inverseAngle.hi()) {
            out.status = LC_IntersectionStatus::AmbiguousTopology;
            return finish();
        }
        std::vector<CriticalOccurrenceSnapshot> staged;
        if (state.records.size() > budget.remainingVertices() ||
            !reserveAdditional(staged, state.records.size(), budget) || !vertices(state.records.size())) { return limit(); }
        for (const auto& record : state.records) {
            if (!pair()) { return limit(); }
            CriticalOccurrenceSnapshot candidate = record.current;
            LC_Interval parameter, x, y;
            const auto beforeOrdering = budget.consumed().orderingComparisons;
            const bool mapped = state.provenance->map(record.original, next.inverseAngle, parameter, budget);
            const bool projected = mapped && state.provenance->image(record.original, next.variable, x, y, budget);
            out.entered.orderingComparisons += budget.consumed().orderingComparisons - beforeOrdering;
            if (!projected) {
                out.status = LC_IntersectionStatus::AmbiguousTopology;
                return finish();
            }
            candidate.occurrence.parameter = intersect(record.current.occurrence.parameter, parameter);
            candidate.imageX = intersect(record.current.imageX, x);
            candidate.imageY = intersect(record.current.imageY, y);
            if (!finiteInterval(candidate.occurrence.parameter) || !finiteInterval(candidate.imageX) ||
                !finiteInterval(candidate.imageY)) {
                state.terminal = true;
                return finish();
            }
            candidate.canonical = next;
            candidate.admittedRounds = state.depth;
            staged.push_back(candidate);
        }
        for (std::size_t i = 0; i < staged.size(); ++i) { state.records[i].current = staged[i]; }
        state.canonical = next;
        out.status = LC_IntersectionStatus::Ok;
        out.snapshot = snapshot(handle);
        return finish();
    } catch (...) {
        state.terminal = true;
        state.lastWork = budget.consumed();
        throw;
    }
}

} // namespace LC_EllipseOffsetGeometry
