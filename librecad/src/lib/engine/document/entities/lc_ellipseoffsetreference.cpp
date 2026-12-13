/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Reference providers, events and components of an ellipse offset.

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

namespace {
struct ReferenceCutter {
    LC_Interval x, y, nx, ny, tx, ty, distance;
    double orientation = 1.0;

    bool prepare(const ReferenceFrame& source, const double delta, const bool start) {
        const double t = start ? 0.0 : source.parameterEnd();
        LC_CurveJetBounds endpoint;
        if (!source.boundSourceJet(t, t, endpoint) || !finiteInterval(endpoint.speedSquaredProduct) ||
            !endpoint.speedSquaredProduct.isPositive()) { return false; }
        const LC_Interval speed = sqrt(endpoint.speedSquaredProduct);
        if (!finiteInterval(speed) || !speed.isPositive()) { return false; }
        const LC_Interval directedX = endpoint.dx / speed;
        const LC_Interval directedY = endpoint.dy / speed;
        const double direction = source.sourceSweep().signedSweep < 0.0 ? -1.0 : 1.0;
        const LC_Interval sign = LC_Interval::point(direction);
        const LC_Interval outward = LC_Interval::point(start ? -1.0 : 1.0);
        x = endpoint.x;
        y = endpoint.y;
        nx = sign * directedY;
        ny = -sign * directedX;
        tx = outward * directedX;
        ty = outward * directedY;
        distance = scaled(LC_Interval::point(std::abs(delta)), -std::ilogb(source.scale()));
        orientation = start ? -direction : direction;
        return finiteInterval(x) && finiteInterval(y) && finiteInterval(nx) && finiteInterval(ny) &&
            finiteInterval(tx) && finiteInterval(ty) && finiteInterval(distance) && distance.isPositive();
    }

    bool bound(const double a, const double b, LC_CurveJetBounds& out) const {
        out = {};
        if (!std::isfinite(a) || !std::isfinite(b) || !(0.0 <= a && a <= b && b <= 1.0)) {
            return false;
        }
        LC_Interval c, s;
        const LC_Interval zero = LC_Interval::point(0.0);
        const LC_Interval one = LC_Interval::point(1.0);
        if (a == b && a == 0.0) { c = one; s = zero; }
        else if (a == b && a == 0.5) { c = zero; s = one; }
        else if (a == b && a == 1.0) { c = -one; s = zero; }
        else if (!referenceTrig(realPi() * LC_Interval::hull(a, b), c, s)) { return false; }
        const LC_Interval radialX = nx * c + tx * s;
        const LC_Interval radialY = ny * c + ty * s;
        const LC_Interval pi = realPi();
        const LC_Interval piSquared = sqr(pi);
        LC_CurveJetBounds candidate;
        candidate.x = x + distance * radialX;
        candidate.y = y + distance * radialY;
        candidate.dx = distance * pi * (-nx * s + tx * c);
        candidate.dy = distance * pi * (-ny * s + ty * c);
        candidate.ddx = -distance * piSquared * radialX;
        candidate.ddy = -distance * piSquared * radialY;
        candidate.speedSquaredProduct = sqr(distance) * piSquared;
        candidate.crossProduct = LC_Interval::point(orientation) * candidate.speedSquaredProduct * pi;
        if (!finiteBounds(candidate) || !finiteInterval(candidate.speedSquaredProduct) ||
            !finiteInterval(candidate.crossProduct)) { return false; }
        out = candidate;
        return true;
    }
};

bool containsInterval(const LC_Interval& outer, const LC_Interval& inner) {
    return finiteInterval(outer) && finiteInterval(inner) && outer.lo() <= inner.lo() && inner.hi() <= outer.hi();
}
} // namespace

struct ReferenceProviders::Impl {
    struct Map { std::size_t part; std::size_t local; };
    struct Contact { LC_Interval parameter; double sourceEnd = 0.0; double capEnd = 0.0; };
    struct ContactLedger { std::array<std::array<std::optional<Contact>, 2>, 2> records; };
    std::array<std::unique_ptr<const CriticalAdapter>, 2> adapters;
    std::array<std::optional<ReferenceCutter>, 2> cutters;
    std::array<std::optional<std::size_t>, 4> branches;
    std::vector<LC_ParametricSegment> segments;
    std::vector<Map> maps;
    std::unique_ptr<const ContactLedger> contacts;
    // Only component preparation enables this exact major-radius contact family.
    std::shared_ptr<const CriticalProvenance> axisContacts;
    OppositeDisposition disposition;
    std::size_t count = 0;

    Impl(std::unique_ptr<const CriticalAdapter> own, std::unique_ptr<const CriticalAdapter> opposite,
         const OppositeDisposition value)
        : adapters{{std::move(own), std::move(opposite)}}, disposition{value} {}

    LC_ParametricSegment localSegment(const std::size_t part, const std::size_t local) const {
        return part < 2 ? adapters[part]->segments()[local] :
            LC_ParametricSegment{0, local == 0 ? 0.0 : 0.5, local == 0 ? 0.5 : 1.0};
    }
    bool contains(const std::size_t segment, const LC_Interval& parameter) const {
        return segment < segments.size() && finiteInterval(parameter) &&
            segments[segment].t0 <= parameter.lo() && parameter.hi() <= segments[segment].t1;
    }
    bool localContains(const std::size_t part, const std::size_t segment, const LC_Interval& parameter) const {
        const std::size_t size = part < 2 ? adapters[part]->segments().size() : 2;
        if (segment >= size || !finiteInterval(parameter)) { return false; }
        const auto piece = localSegment(part, segment);
        return piece.t0 <= parameter.lo() && parameter.hi() <= piece.t1;
    }
    bool axisParameter(const int q, LC_Interval& parameter) const {
        if (!axisContacts) { return false; }
        const auto& p = *axisContacts;
        const Rational low = p.extent.constant + p.extent.pi * p.piLow;
        const Rational high = p.extent.constant + p.extent.pi * p.piHigh;
        if (p.basis.reversed ? !(low < 0 && high < 0) : !(low > 0 && high > 0)) { return false; }
        std::array<Rational, 2> values;
        std::size_t index = 0;
        for (const auto* pi : {&p.piLow, &p.piHigh}) {
            const Rational denominator = p.extent.constant + p.extent.pi * *pi;
            if (denominator == 0) { return false; }
            values[index++] = p.duration * (-p.start.constant + (Rational{q} / 2 - p.start.pi) * *pi) /
                denominator;
        }
        return rationalBounds(std::min(values[0], values[1]), std::max(values[0], values[1]), parameter);
    }
    enum class AxisMembership { Unavailable, Absent, Present };
    struct AxisDomain {
        AxisMembership membership = AxisMembership::Unavailable;
        int index = 99;
        int cosSign = 0;
        LC_Interval parameter;
    };
    AxisDomain axisDomain(const LC_Interval& interval) const {
        if (!axisContacts) { return {}; }
        const auto& p = *axisContacts;
        const auto angle = [&](const double t) {
            const Rational fraction = exactDouble(t) / p.duration;
            return ExactAngle{p.start.constant + p.extent.constant * fraction,
                              p.start.pi + p.extent.pi * fraction};
        };
        LC_Interval first, last, c, s;
        if (!exactAngleBounds(angle(interval.lo()), p.piLow, p.piHigh, first) ||
            !exactAngleBounds(angle(interval.hi()), p.piLow, p.piHigh, last) ||
            !referenceTrig(LC_Interval::hull(std::min(first.lo(), last.lo()), std::max(first.hi(), last.hi())), c, s) ||
            !(c.lo() > 0 || c.hi() < 0)) { return {}; }
        AxisDomain out;
        out.cosSign = c.lo() > 0 ? 1 : -1;
        const auto sign = [&p](const ExactAngle& value) {
            const Rational low = value.constant + value.pi * (value.pi < 0 ? p.piHigh : p.piLow);
            const Rational high = value.constant + value.pi * (value.pi < 0 ? p.piLow : p.piHigh);
            if (value.constant == 0 && value.pi == 0) { return 0; }
            // A nonzero rational affine expression in irrational pi cannot equal zero.
            // This also resolves a dyadic boundary exactly equal to an enclosure endpoint.
            return low >= 0 ? 1 : high <= 0 ? -1 : 2;
        };
        bool uncertain = false;
        for (int q = -8; q <= 12; q += 2) {
            if ((q % 4 == 0 ? 1 : -1) != out.cosSign) { continue; }
            const auto lo = angle(p.basis.reversed ? interval.hi() : interval.lo());
            const auto hi = angle(p.basis.reversed ? interval.lo() : interval.hi());
            const int a = sign({lo.constant, lo.pi - Rational{q} / 2});
            const int b = sign({hi.constant, hi.pi - Rational{q} / 2});
            if (a == 1 || b == -1) { continue; }
            if (a == 2 || b == 2) { uncertain = true; continue; }
            LC_Interval candidate;
            if (!axisParameter(q, candidate)) { return {}; }
            out.parameter = intersect(interval, candidate);
            if (!finiteInterval(out.parameter)) { return {}; }
            out.index = q;
            out.membership = AxisMembership::Present;
            return out;
        }
        out.membership = uncertain ? AxisMembership::Unavailable : AxisMembership::Absent;
        return out;
    }
    int axisIn(const LC_Interval& interval, LC_Interval& parameter) const {
        const auto axis = axisDomain(interval);
        if (axis.membership != AxisMembership::Present) { return 99; }
        parameter = axis.parameter;
        return axis.index;
    }
    LC_AnalyticIntersectionCertificate axisContact(const LC_IntersectionDomain& box) const {
        if (!axisContacts) { return {}; }
        const auto a = maps[box.segmentA], b = maps[box.segmentB];
        const auto excluded = [&]() {
            return LC_AnalyticIntersectionCertificate{LC_AnalyticIntersectionCertificate::Outcome::Excluded,
                LC_IntersectionProof::AnalyticExclusion, box, {}, {}, LC_ParametricIntersection::Kind::Tangent};
        };
        if (a.part == 0 && b.part == 0) {
            const auto aa = axisDomain(box.parameterA), bb = axisDomain(box.parameterB);
            if (aa.cosSign == 0 || aa.cosSign == bb.cosSign || bb.cosSign == 0) { return {}; }
            // D=a: opposite strict major projections can agree only at the two major axes.
            // Absence is proved on the WHOLE box, even when numerical image boxes touch zero.
            if (aa.membership == AxisMembership::Absent || bb.membership == AxisMembership::Absent) {
                return excluded();
            }
            if (aa.membership != AxisMembership::Present || bb.membership != AxisMembership::Present) { return {}; }
            return {LC_AnalyticIntersectionCertificate::Outcome::Unique,
                LC_IntersectionProof::AnalyticTangency, box, aa.parameter, bb.parameter,
                LC_ParametricIntersection::Kind::Tangent};
        }
        const bool offsetFirst = a.part == 0 && b.part >= 2;
        if (!offsetFirst && !(b.part == 0 && a.part >= 2)) { return {}; }
        const auto cap = offsetFirst ? b.part : a.part;
        const auto& p = *axisContacts;
        const bool start = cap == 2;
        if ((start ? p.basis.angle1 : p.basis.angle2) != 0.0) { return {}; }
        const auto& interval = offsetFirst ? box.parameterA : box.parameterB;
        const auto& capInterval = offsetFirst ? box.parameterB : box.parameterA;
        const auto axis = axisDomain(interval);
        if (axis.cosSign != -1) { return {}; }
        // Enclose the unique opposite axis as well as the query before the radial proof.
        // It need not lie in the query: that case needs a certified exclusion, not endless bisection.
        LC_Interval anchor;
        int q = axis.index;
        if (q == 99) {
            for (int candidate = -6; candidate <= 10; candidate += 4) {
                LC_Interval value;
                if (axisParameter(candidate, value) && value.hi() >= 0 && value.lo() <= p.frame.parameterEnd()) {
                    const auto range = LC_Interval::hull(std::min(interval.lo(), value.lo()),
                                                         std::max(interval.hi(), value.hi()));
                    LC_Interval angleLo, angleHi;
                    const auto at = [&](const double t) {
                        const Rational fraction = exactDouble(t) / p.duration;
                        return ExactAngle{p.start.constant + p.extent.constant * fraction,
                                          p.start.pi + p.extent.pi * fraction};
                    };
                    if (!exactAngleBounds(at(range.lo()), p.piLow, p.piHigh, angleLo) ||
                        !exactAngleBounds(at(range.hi()), p.piLow, p.piHigh, angleHi) ||
                        std::max(angleLo.hi(), angleHi.hi()) - std::min(angleLo.lo(), angleHi.lo()) >= realPi().lo()) {
                        continue;
                    }
                    anchor = value; q = candidate; break;
                }
            }
        } else { anchor = axis.parameter; }
        if (q == 99 || !finiteInterval(anchor)) { return {}; }
        const auto proofRange = LC_Interval::hull(std::min(interval.lo(), anchor.lo()),
                                                  std::max(interval.hi(), anchor.hi()));
        LC_CurveJetBounds source, endpoint;
        LC_Interval factor, derivative;
        const double end = start ? 0.0 : p.frame.parameterEnd();
        if (!p.frame.boundSourceJet(proofRange.lo(), proofRange.hi(), source) ||
            !p.frame.boundSourceJet(end, end, endpoint) ||
            !p.frame.boundOffsetFactor(proofRange.lo(), proofRange.hi(), factor, derivative)) { return {}; }
        const auto radialDerivative = source.speedSquaredProduct + source.ddx * (source.x - endpoint.x) +
            source.ddy * (source.y - endpoint.y);
        if (!finiteInterval(radialDerivative) || radialDerivative.hi() >= 0 || factor.hi() >= 0) { return {}; }
        // The strict radial derivative proves a unique opposite-major-axis contact over this box.
        if (!capInterval.contains(1.0) || axis.membership == AxisMembership::Absent) { return excluded(); }
        if (axis.membership != AxisMembership::Present) { return {}; }
        return {LC_AnalyticIntersectionCertificate::Outcome::Unique, LC_IntersectionProof::AnalyticTangency,
            box, offsetFirst ? axis.parameter : LC_Interval::point(1),
            offsetFirst ? LC_Interval::point(1) : axis.parameter,
            LC_ParametricIntersection::Kind::Tangent};
    }
};

ReferenceProviders::ReferenceProviders(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
ReferenceProviders::~ReferenceProviders() = default;
const ReferenceFrame& ReferenceProviders::frame() const noexcept { return m_impl->adapters[0]->frame(); }
std::optional<std::size_t> ReferenceProviders::branchFor(const ReferenceRole role) const noexcept {
    const auto index = static_cast<std::size_t>(role);
    return index < m_impl->branches.size() ? m_impl->branches[index] : std::nullopt;
}
OppositeDisposition ReferenceProviders::oppositeDisposition() const noexcept { return m_impl->disposition; }
std::optional<LC_Interval> ReferenceProviders::contactProofInterval(
    const ReferenceRole offset, const ReferenceRole cutter) const noexcept {
    const auto part = static_cast<std::size_t>(offset), cap = static_cast<std::size_t>(cutter);
    if (!m_impl->contacts || part >= 2 || cap < 2 || cap >= 4 ||
        !m_impl->branches[part] || !m_impl->branches[cap]) { return {}; }
    const auto& proof = m_impl->contacts->records[part][cap - 2];
    return proof ? std::optional<LC_Interval>{proof->parameter} : std::nullopt;
}
const std::vector<LC_ParametricSegment>& ReferenceProviders::segments() const { return m_impl->segments; }
std::size_t ReferenceProviders::branchCount() const { return m_impl->count; }
std::ptrdiff_t ReferenceProviders::next(const std::size_t branch) const {
    for (std::size_t part = 0; part < 2; ++part) {
        if (m_impl->branches[part] && *m_impl->branches[part] == branch) {
            return m_impl->adapters[part]->next(0) == 0 ? static_cast<std::ptrdiff_t>(branch) : -1;
        }
    }
    return -1;
}

bool ReferenceProviders::boundJet(const std::size_t segment, const double a, const double b,
                                 LC_CurveJetBounds& out) const {
    out = {};
    if (!std::isfinite(a) || !std::isfinite(b) || !(a <= b) ||
        !m_impl->contains(segment, LC_Interval::hull(a, b))) { return false; }
    const auto map = m_impl->maps[segment];
    return map.part < 2 ? m_impl->adapters[map.part]->frame().boundOffsetJet(a, b, out) :
        m_impl->cutters[map.part - 2]->bound(a, b, out);
}

bool ReferenceProviders::evaluate(const std::size_t segment, const double t,
                                  RS_Vector& point, RS_Vector& derivative) const {
    point = derivative = RS_Vector{false};
    LC_CurveJetBounds bounds;
    LC_CurveJet seed;
    if (!boundJet(segment, t, t, bounds) || !jetFromBounds(bounds, seed)) { return false; }
    point = seed.point;
    derivative = seed.first;
    return true;
}

bool ReferenceProviders::boundOwnProjectedDerivative(const double a, const double b,
    const LC_Interval& axisX, const LC_Interval& axisY, LC_Interval& out) const {
    out = {};
    if (!finiteInterval(axisX) || !finiteInterval(axisY) || !m_impl->adapters[0]) { return false; }
    const auto& adapter = *m_impl->adapters[0];
    LC_Interval factor, derivative, sourceProjection;
    if (!adapter.frame().boundSourceProjectedDerivative(a,b,axisX,axisY,sourceProjection) ||
        !adapter.frame().boundOffsetFactor(a,b,factor,derivative)) {
        return false;
    }
    const auto regime = adapter.regime();
    if (regime == CriticalRegime::PositiveFactor || regime == CriticalRegime::MinimumStationary) {
        if (factor.hi() < 0) { return false; }
        factor = LC_Interval::hull(std::max(0.0, factor.lo()), factor.hi());
    } else if (regime == CriticalRegime::NegativeFactor || regime == CriticalRegime::MaximumStationary) {
        if (factor.lo() > 0) { return false; }
        factor = LC_Interval::hull(factor.lo(), std::min(0.0, factor.hi()));
    }
    auto value = factor * sourceProjection;
    if (!finiteInterval(value)) { return false; }
    if ((factor.lo() >= 0 && sourceProjection.lo() >= 0) ||
        (factor.hi() <= 0 && sourceProjection.hi() <= 0)) {
        if (value.hi() < 0) { return false; }
        // Outward multiplication can round a mathematical zero to -denorm_min.
        value = LC_Interval::hull(std::max(0.0, value.lo()), value.hi());
    }
    out = value;
    return true;
}

bool ReferenceProviders::bound(const std::size_t segment, const double a, const double b,
                               LC_Interval& x, LC_Interval& y, LC_Interval& dx, LC_Interval& dy) const {
    x = y = dx = dy = {};
    LC_CurveJetBounds bounds;
    if (!boundJet(segment, a, b, bounds)) { return false; }
    x = bounds.x;
    y = bounds.y;
    dx = bounds.dx;
    dy = bounds.dy;
    return true;
}

LC_AnalyticLeafCertificate ReferenceProviders::certifyInjective(
    const std::size_t segment, const LC_Interval& parameter) const {
    if (!m_impl->contains(segment, parameter)) { return {}; }
    const auto map = m_impl->maps[segment];
    if (map.part >= 2) {
        // N.dot(Q-E) = D*cos(real_pi*u) is strictly decreasing on the whole cap.
        return {true, segment, parameter};
    }
    auto certificate = m_impl->adapters[map.part]->certifyInjective(map.local, parameter);
    if (!certificate.available || certificate.segment != map.local ||
        !m_impl->localContains(map.part, certificate.segment, certificate.parameter) ||
        !containsInterval(certificate.parameter, parameter)) { return {}; }
    certificate.segment = segment;
    return certificate;
}

LC_AnalyticIntersectionCertificate ReferenceProviders::certifyIntersection(const LC_IntersectionDomain& box) const {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    if (!m_impl->contains(box.segmentA, box.parameterA) ||
        !m_impl->contains(box.segmentB, box.parameterB)) { return {}; }
    const auto a = m_impl->maps[box.segmentA];
    const auto b = m_impl->maps[box.segmentB];
    const auto excluded = [&]() {
        LC_AnalyticIntersectionCertificate out;
        out.outcome = Outcome::Excluded;
        out.proof = LC_IntersectionProof::AnalyticExclusion;
        out.proofDomain = box;
        return out;
    };
    if (a.part < 2 && b.part < 2 && a.part != b.part) {
        // Same exact strictly convex source and equal/opposite D: support equality
        // would require both the same source point and opposite outward normals.
        return excluded();
    }
    if (m_impl->axisContacts) {
        const auto certificate = m_impl->axisContact(box);
        if (certificate.outcome != Outcome::Unavailable) { return certificate; }
    }
    if (m_impl->contacts && ((a.part < 2 && b.part >= 2) || (b.part < 2 && a.part >= 2))) {
        const bool offsetFirst = a.part < 2;
        const auto offset = offsetFirst ? a : b, cap = offsetFirst ? b : a;
        const auto& record = m_impl->contacts->records[offset.part][cap.part - 2];
        const auto& offsetParameter = offsetFirst ? box.parameterA : box.parameterB;
        const auto& capParameter = offsetFirst ? box.parameterB : box.parameterA;
        if (!record || !containsInterval(record->parameter, offsetParameter)) { return {}; }
        if (!offsetParameter.contains(record->sourceEnd) || !capParameter.contains(record->capEnd)) {
            return excluded();
        }
        LC_AnalyticIntersectionCertificate out;
        out.outcome = Outcome::Unique;
        out.proof = LC_IntersectionProof::AnalyticEndpoint;
        out.proofDomain = box;
        out.isolationA = LC_Interval::point(offsetFirst ? record->sourceEnd : record->capEnd);
        out.isolationB = LC_Interval::point(offsetFirst ? record->capEnd : record->sourceEnd);
        out.kind = LC_ParametricIntersection::Kind::Endpoint;
        return out;
    }
    if (a.part != b.part) { return {}; } // Endpoint-cap contacts belong to event isolation.
    if (a.part >= 2) {
        // Injectivity excludes all reportable contacts, including the sole shared
        // construction endpoint of adjacent pieces, but not a diagonal continuum.
        return box.parameterA.hi() <= box.parameterB.lo() || box.parameterB.hi() <= box.parameterA.lo() ?
            excluded() : LC_AnalyticIntersectionCertificate{};
    }
    const LC_IntersectionDomain local{a.local, b.local, box.parameterA, box.parameterB};
    auto certificate = m_impl->adapters[a.part]->certifyIntersection(local);
    if (certificate.outcome == Outcome::Unavailable) { return {}; }
    const auto& proof = certificate.proofDomain;
    if (proof.segmentA != a.local || proof.segmentB != b.local ||
        !m_impl->localContains(a.part, proof.segmentA, proof.parameterA) ||
        !m_impl->localContains(a.part, proof.segmentB, proof.parameterB) ||
        !containsInterval(proof.parameterA, box.parameterA) || !containsInterval(proof.parameterB, box.parameterB)) {
        return {};
    }
    if (certificate.outcome == Outcome::Excluded) {
        if (certificate.proof != LC_IntersectionProof::AnalyticExclusion) { return {}; }
    } else if (certificate.outcome == Outcome::Unique) {
        if ((certificate.proof != LC_IntersectionProof::AnalyticEndpoint &&
             certificate.proof != LC_IntersectionProof::AnalyticCusp &&
             certificate.proof != LC_IntersectionProof::AnalyticTangency) ||
            !containsInterval(proof.parameterA, certificate.isolationA) ||
            !containsInterval(proof.parameterB, certificate.isolationB) ||
            (certificate.kind != LC_ParametricIntersection::Kind::Endpoint &&
             certificate.kind != LC_ParametricIntersection::Kind::Transverse &&
             certificate.kind != LC_ParametricIntersection::Kind::Tangent)) { return {}; }
    } else { return {}; }
    certificate.proofDomain.segmentA = box.segmentA;
    certificate.proofDomain.segmentB = box.segmentB;
    return certificate;
}

LC_AnalyticOccurrenceIdentityCertificate ReferenceProviders::certifyOccurrenceIdentity(
    const LC_ParametricIntersection& first, const bool firstA,
    const LC_ParametricIntersection& second, const bool secondA) const {
    if (!m_impl->axisContacts) { return {}; }
    const auto branch = m_impl->branches[0];
    if (!branch || (firstA ? first.branchA : first.branchB) != *branch ||
        (secondA ? second.branchA : second.branchB) != *branch) { return {}; }
    const auto validEvent = [this](const LC_ParametricIntersection& event) {
        return event.proofDomain.segmentA < m_impl->segments.size() &&
            event.proofDomain.segmentB < m_impl->segments.size() &&
            m_impl->segments[event.proofDomain.segmentA].branch == event.branchA &&
            m_impl->segments[event.proofDomain.segmentB].branch == event.branchB &&
            event.isolation.segmentA == event.proofDomain.segmentA &&
            event.isolation.segmentB == event.proofDomain.segmentB;
    };
    if (!validEvent(first) || !validEvent(second)) { return {}; }
    // Re-establish the named isolated roots from this provider's exact provenance.
    // A matching q labels a real ANGLE/parameter occurrence, not the common centre image.
    const auto a = certifyIntersection(first.proofDomain), b = certifyIntersection(second.proofDomain);
    if (a.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique ||
        b.outcome != LC_AnalyticIntersectionCertificate::Outcome::Unique ||
        a.proof != first.proof || b.proof != second.proof) { return {}; }
    const auto aa = m_impl->axisDomain(firstA ? a.isolationA : a.isolationB);
    const auto bb = m_impl->axisDomain(secondA ? b.isolationA : b.isolationB);
    if (aa.membership != Impl::AxisMembership::Present || bb.membership != Impl::AxisMembership::Present ||
        aa.index != bb.index) { return {}; }
    const auto common = intersect(aa.parameter, bb.parameter);
    if (!finiteInterval(common)) { return {}; }
    return {true, first.proofDomain, second.proofDomain, common};
}

class ReferenceProviderBuilder {
public:
    static ReferenceProviderPreparation run(const RS_EllipseData& basis, double signedDistance,
                                            WorkBudget& budget, bool withContacts, bool componentContacts = false);
private:
    static LC_IntersectionStatus prepareContacts(ReferenceProviders::Impl& provider,
        CriticalRefinementSession& own, CriticalRefinementSession* opposite, double delta, WorkBudget& budget);
};

ReferenceProviderPreparation ReferenceProviderBuilder::run(
    const RS_EllipseData& basis, const double signedDistance, WorkBudget& budget, const bool withContacts,
    const bool componentContacts) {
    ReferenceProviderPreparation out;
    const auto finish = [&]() {
        out.work = budget.consumed();
        if (budget.status() == BudgetStatus::LimitExceeded) {
            out.status = LC_IntersectionStatus::LimitExceeded;
            out.reason = ReferencePreparationReason::None;
        }
        return std::move(out);
    };
    if (budget.status() != BudgetStatus::Ok || !std::isfinite(signedDistance) || signedDistance == 0.0) {
        return finish();
    }
    const auto propagate = [&](const CriticalRetainedAnalysis& failed) {
        out.status = failed.status;
        out.reason = failed.reason == CriticalAnalysis::Reason::CollapsedCircle ?
            ReferencePreparationReason::CollapsedCircle :
            failed.reason == CriticalAnalysis::Reason::UnresolvedGeometry ?
                ReferencePreparationReason::UnresolvedGeometry : ReferencePreparationReason::None;
    };
    auto own = analyseCriticalRetained(basis, signedDistance, budget);
    if (own.status != LC_IntersectionStatus::Ok) { propagate(own); return finish(); }
    auto opposite = analyseCriticalRetained(basis, -signedDistance, budget);
    const bool collapseCandidate = signedDistance > 0.0 && budget.status() == BudgetStatus::Ok &&
        opposite.status == LC_IntersectionStatus::AmbiguousTopology &&
        opposite.reason == CriticalAnalysis::Reason::CollapsedCircle && !opposite.adapter && !opposite.refinement;
    if (opposite.status != LC_IntersectionStatus::Ok && !collapseCandidate) {
        propagate(opposite);
        return finish();
    }
    if (!budget.adoptWork({0, 3, 1})) { return finish(); }
    const Rational mx = exactDouble(basis.majorP.x);
    const Rational my = exactDouble(basis.majorP.y);
    const Rational d = exactDouble(signedDistance);
    if (!own.adapter || !own.refinement || (!collapseCandidate && (!opposite.adapter || !opposite.refinement)) ||
        (collapseCandidate && !(basis.ratio == 1.0 && mx * mx + my * my == d * d)) ||
        (!collapseCandidate && own.adapter->frame().scale() != opposite.adapter->frame().scale())) {
        out.status = LC_IntersectionStatus::InvalidInput;
        return finish();
    }
    const auto disposition = collapseCandidate ? OppositeDisposition::ExcludedCollapsedCircle :
        OppositeDisposition::Present;
    auto impl = std::make_unique<ReferenceProviders::Impl>(std::move(own.adapter), std::move(opposite.adapter), disposition);
    if (componentContacts) {
        if (!budget.consumePairs(1)) { return finish(); }
        if (signedDistance < 0 && basis.ratio < 1 && mx * mx + my * my == d * d) {
            impl->axisContacts = impl->adapters[0]->m_provenance;
        }
    }
    const std::size_t capCount = impl->adapters[0]->frame().sourceSweep().whole ? 0 : 2;
    std::size_t size = impl->adapters[0]->segments().size();
    const std::size_t oppositeSize = impl->adapters[1] ? impl->adapters[1]->segments().size() : 0;
    if (oppositeSize > std::numeric_limits<std::size_t>::max() - size ||
        capCount * 2 > std::numeric_limits<std::size_t>::max() - size - oppositeSize) {
        budget.latchLimitExceeded();
        return finish();
    }
    size += oppositeSize + capCount * 2;
    if (size > impl->segments.max_size() || size > impl->maps.max_size()) {
        budget.latchLimitExceeded();
        return finish();
    }
    out.status = LC_IntersectionStatus::AmbiguousTopology;
    out.reason = ReferencePreparationReason::UnresolvedGeometry;
    for (std::size_t cap = 0; cap < capCount; ++cap) {
        if (!budget.adoptWork({0, 1, 1})) { return finish(); }
        impl->cutters[cap].emplace();
        if (!impl->cutters[cap]->prepare(impl->adapters[0]->frame(), signedDistance, cap == 0)) { return finish(); }
        for (const double t : {0.0, 0.5, 1.0}) {
            if (!budget.consumePairs(1)) { return finish(); }
            LC_CurveJetBounds bounds;
            LC_CurveJet seed;
            if (!impl->cutters[cap]->bound(t, t, bounds) || !jetFromBounds(bounds, seed)) { return finish(); }
        }
    }
    if (size > budget.remainingVertices()) { budget.latchLimitExceeded(); return finish(); }
    impl->segments.reserve(size);
    impl->maps.reserve(size);
    if (!budget.consumeVertices(size)) { return finish(); }
    for (std::size_t part = 0; part < 4; ++part) {
        const bool present = part < 2 ? bool(impl->adapters[part]) : bool(impl->cutters[part - 2]);
        if (!present) { continue; }
        const std::size_t branch = impl->count++;
        impl->branches[part] = branch;
        const std::size_t count = part < 2 ? impl->adapters[part]->segments().size() : 2;
        double previous = 0.0;
        if (count == 0) { return finish(); }
        for (std::size_t local = 0; local < count; ++local) {
            if (!budget.consumePairs(1)) { return finish(); }
            auto segment = impl->localSegment(part, local);
            if (segment.branch != 0 || !std::isfinite(segment.t0) || !std::isfinite(segment.t1) ||
                segment.t0 != previous || !(segment.t0 < segment.t1) ||
                (part < 2 && impl->adapters[part]->branchCount() != 1)) { return finish(); }
            previous = segment.t1;
            segment.branch = branch;
            impl->segments.push_back(segment);
            impl->maps.push_back({part, local});
        }
        const double expectedEnd = part < 2 ? impl->adapters[part]->frame().parameterEnd() : 1.0;
        if (previous != expectedEnd) { return finish(); }
        if (part < 2) {
            const auto next = impl->adapters[part]->next(0);
            if (next != (impl->adapters[part]->frame().sourceSweep().whole ? 0 : -1)) { return finish(); }
        }
    }
    if (withContacts) {
        out.status = prepareContacts(*impl, *own.refinement, opposite.refinement.get(), signedDistance, budget);
        if (out.status != LC_IntersectionStatus::Ok) {
            if (out.status != LC_IntersectionStatus::AmbiguousTopology) { out.reason = ReferencePreparationReason::None; }
            return finish();
        }
    }
    out.provider.reset(new ReferenceProviders{std::move(impl)});
    out.ownCritical = std::move(own.refinement);
    out.oppositeCritical = std::move(opposite.refinement);
    out.status = LC_IntersectionStatus::Ok;
    out.reason = ReferencePreparationReason::None;
    return finish();
}

LC_IntersectionStatus ReferenceProviderBuilder::prepareContacts(
    ReferenceProviders::Impl& provider, CriticalRefinementSession& own, CriticalRefinementSession* opposite,
    const double delta, WorkBudget& budget) {
    if (!budget.consumeVertices(1) || !budget.consumePairs(1)) { return LC_IntersectionStatus::LimitExceeded; }
    const std::array<CriticalRefinementSession*, 2> sessions{{&own, opposite}};
    for (std::size_t part = 0; part < 2; ++part) {
        const auto& adapter = provider.adapters[part];
        if (adapter && (!sessions[part] || !adapter->m_provenance ||
            adapter->criticalOccurrences().size() > 4 ||
            adapter->criticalOccurrences().size() != sessions[part]->occurrenceCount())) {
            return LC_IntersectionStatus::InvalidInput;
        }
    }
    auto ledger = std::make_unique<ReferenceProviders::Impl::ContactLedger>();
    for (std::size_t part = 0; part < 2; ++part) {
        if (!provider.adapters[part]) { continue; }
        const auto& adapter = *provider.adapters[part];
        const auto& source = adapter.frame();
        const double duration = source.parameterEnd();
        const bool outer = part == 0 ? delta > 0.0 : delta < 0.0;
        for (std::size_t cap = 0; cap < 2; ++cap) {
            if (!provider.cutters[cap]) { continue; }
            if (!budget.consumeVertices(1)) { return LC_IntersectionStatus::LimitExceeded; }
            auto& record = ledger->records[part][cap];
            record.emplace();
            if (!budget.consumePairs(1)) { return LC_IntersectionStatus::LimitExceeded; }
            const bool start = cap == 0;
            record->sourceEnd = start ? 0.0 : duration;
            record->capEnd = outer ? 0.0 : 1.0;
            if (outer) {
                // Strict support equality forces the same source endpoint and its outward normal.
                record->parameter = LC_Interval::hull(0.0, duration);
                continue;
            }
            const bool intermediate = adapter.regime() == CriticalRegime::IntermediateThresholds;
            int sign = intermediate ? adapter.m_provenance->factorSign(record->sourceEnd) :
                adapter.regime() == CriticalRegime::PositiveFactor ||
                adapter.regime() == CriticalRegime::MinimumStationary ? 1 : -1;
            const std::size_t count = adapter.criticalOccurrences().size();
            double boundary = start ? duration : 0.0;
            if (intermediate && count != 0) {
                // Factory inventory is complete and ordered; refinement preserves its identities/order.
                auto& session = *sessions[part];
                const auto handle = session.occurrenceHandle(start ? 0 : count - 1);
                auto snapshot = session.snapshot(handle);
                if (!snapshot) { return LC_IntersectionStatus::InvalidInput; }
                while (true) {
                    const auto parameter = snapshot->occurrence.parameter;
                    if (!finiteInterval(parameter) || parameter.lo() < 0.0 || parameter.hi() > duration ||
                        snapshot->occurrence.kind != CriticalKind::SimpleCusp) {
                        return LC_IntersectionStatus::InvalidInput;
                    }
                    boundary = start ? parameter.lo() : parameter.hi();
                    if (start ? boundary > 0.0 : boundary < duration) { break; }
                    const auto depth = snapshot->admittedRounds;
                    const auto contracted = session.contract(handle, budget); // Directly spent, never re-debit.
                    if (contracted.workSource != CriticalWorkSource::CurrentBudget) {
                        return LC_IntersectionStatus::InvalidInput;
                    }
                    if (contracted.status != LC_IntersectionStatus::Ok) { return contracted.status; }
                    if (!contracted.snapshot || contracted.snapshot->admittedRounds <= depth) {
                        return LC_IntersectionStatus::InvalidInput;
                    }
                    if (!budget.consumePairs(1)) { return LC_IntersectionStatus::LimitExceeded; }
                    snapshot = session.snapshot(handle);
                    if (!snapshot) { return LC_IntersectionStatus::InvalidInput; }
                }
            }
            double from = 0.0, to = duration;
            if (intermediate) {
                if (start) { to = 0.5 * boundary; }
                else { from = 0.5 * boundary + 0.5 * duration; }
                if (!(0.0 <= from && from < to && to <= duration) ||
                    (start ? !(to < boundary) : !(boundary < from))) {
                    return LC_IntersectionStatus::AmbiguousTopology;
                }
                if (sign == 2) {
                    // A certified point in the SAME complete zero-free gap transfers its sign by continuity.
                    const double inside = 0.5 * from + 0.5 * to;
                    if (!(from < inside && inside < to)) { return LC_IntersectionStatus::AmbiguousTopology; }
                    sign = adapter.m_provenance->factorSign(inside);
                    if (sign == 2) { return LC_IntersectionStatus::AmbiguousTopology; }
                }
            }
            LC_CurveJetBounds endpoint;
            if (!source.boundSourceJet(record->sourceEnd, record->sourceEnd, endpoint)) {
                return LC_IntersectionStatus::AmbiguousTopology;
            }
            for (unsigned depth = 0;; ++depth) {
                if (!budget.adoptWork({0, 1, 1})) { return LC_IntersectionStatus::LimitExceeded; }
                if (!budget.checkDepth(depth)) { return LC_IntersectionStatus::LimitExceeded; }
                LC_CurveJetBounds span;
                if (!source.boundSourceJet(from, to, span)) { return LC_IntersectionStatus::AmbiguousTopology; }
                const LC_Interval hPrime = span.speedSquaredProduct + span.ddx * (span.x - endpoint.x) +
                    span.ddy * (span.y - endpoint.y);
                if (!finiteInterval(hPrime)) { return LC_IntersectionStatus::AmbiguousTopology; }
                if (hPrime.isPositive()) {
                    // h(endpoint)=G(endpoint)=0. h'>0 and constant F sign (isolated stationary zeros allowed)
                    // imply strictly one-sided G'=2*F*h, hence only the known full-circle/cap contact.
                    record->parameter = LC_Interval::hull(from, to);
                    break;
                }
                if (depth >= budget.depthLimit()) {
                    budget.latchLimitExceeded();
                    return LC_IntersectionStatus::LimitExceeded;
                }
                const double mid = 0.5 * from + 0.5 * to;
                if (!(from < mid && mid < to)) { return LC_IntersectionStatus::AmbiguousTopology; }
                if (start) { to = mid; }
                else { from = mid; }
            }
        }
    }
    provider.contacts = std::move(ledger);
    return LC_IntersectionStatus::Ok;
}

ReferenceProviderPreparation prepareReferenceProviders(const RS_EllipseData& basis, const double signedDistance,
                                                       WorkBudget& budget) {
    return ReferenceProviderBuilder::run(basis, signedDistance, budget, false);
}

ReferenceProviderPreparation prepareReferenceContactProviders(const RS_EllipseData& basis, const double signedDistance,
                                                              WorkBudget& budget) {
    return ReferenceProviderBuilder::run(basis, signedDistance, budget, true);
}

struct ReferenceEventAnalysis::Impl {
    // providerView is valid exactly as long as core, its sole owner. No caller state is borrowed.
    std::unique_ptr<LC_CertifiedIntersectionSession> core;
    const ReferenceProviders* providerView = nullptr;
    double localTolerance = 0.0;
    std::unique_ptr<CriticalRefinementSession> ownCritical, oppositeCritical;
    std::vector<ReferenceOccurrence> occurrences;
    std::vector<ReferenceOccurrenceId> ownOccurrences;
    std::vector<ReferenceNode> nodes;
    std::vector<ReferencePairEvent> pairs;
    std::vector<ReferenceCriticalEvent> criticals;
    std::vector<ReferenceFreeEnd> freeEnds;
    std::optional<ReferenceSeam> seam;
};

struct ReferenceComponentAnalysis::Impl {
    std::unique_ptr<const ReferenceEventAnalysis> events;
    std::vector<ReferenceFringe> fringes;
    std::vector<ReferenceSpan> spans;
    std::vector<ReferenceEdge> edges;
    std::vector<ReferenceIncidence> incidence;
    std::vector<ReferenceOccurrenceIncidence> occurrenceIncidence;
    std::vector<std::array<std::optional<ReferenceTerminal>, 2>> terminals;
    std::vector<ReferenceComponent> components;
};

class ReferenceEventBuilder {
public:
    static ReferenceComponentResult components(const RS_EllipseData& basis, const double distance,
                                                const double tolerance, WorkBudget& budget) {
        ReferenceComponentResult out;
        const auto events = run(basis, distance, tolerance, budget, &out);
        out.status = events.status;
        out.eventReason = events.reason;
        out.work = budget.consumed();
        if (!out.analysis && out.reason == ReferenceComponentReason::None &&
            out.status != LC_IntersectionStatus::LimitExceeded) {
            out.reason = events.reason == ReferenceEventReason::ProofContradiction
                ? ReferenceComponentReason::ProofContradiction : ReferenceComponentReason::EventRefusal;
        }
        return out;
    }
    static ReferenceEventResult run(const RS_EllipseData& basis, const double distance,
                                    const double tolerance, WorkBudget& budget,
                                    ReferenceComponentResult* components = nullptr) {
        ReferenceEventResult out;
        const auto finish = [&]() { out.work = budget.consumed(); return std::move(out); };
        if (budget.status() != BudgetStatus::Ok) {
            out.status = budget.status() == BudgetStatus::LimitExceeded ? LC_IntersectionStatus::LimitExceeded
                                                                       : LC_IntersectionStatus::InvalidInput;
            return finish();
        }
        if (!(tolerance > 0.0) || !std::isfinite(tolerance) || !std::isfinite(distance) || distance == 0.0) {
            return finish();
        }
        const auto sourceSweep = sweep(basis);
        if (components && distance < 0.0 && basis.ratio > 0.0 && basis.ratio < 1.0 &&
            frame(basis) && sourceSweep && sourceSweep->whole) {
            if (!budget.adoptWork({0, 1, 1})) {
                out.status = LC_IntersectionStatus::LimitExceeded;
                return finish();
            }
            const Rational x = exactDouble(basis.majorP.x), y = exactDouble(basis.majorP.y);
            const Rational ratio = exactDouble(basis.ratio), d = exactDouble(distance);
            if (d * d == (x * x + y * y) * ratio * ratio) {
                out.status = LC_IntersectionStatus::AmbiguousTopology;
                components->reason = ReferenceComponentReason::UnresolvedVisibility;
                return finish();
            }
        }
        auto prepared = components ? ReferenceProviderBuilder::run(basis, distance, budget, true, true) :
            prepareReferenceContactProviders(basis, distance, budget);
        if (prepared.status != LC_IntersectionStatus::Ok) {
            out.status = prepared.status;
            if (prepared.status != LC_IntersectionStatus::LimitExceeded) {
                out.reason = prepared.reason == ReferencePreparationReason::CollapsedCircle
                    ? ReferenceEventReason::CollapsedCircle : ReferenceEventReason::UnresolvedGeometry;
            }
            return finish();
        }
        if (budget.remainingPairs() == 0 || budget.remainingVertices() == 0) {
            budget.latchLimitExceeded();
            out.status = LC_IntersectionStatus::LimitExceeded;
            return finish();
        }
        const auto* view = prepared.provider.get();
        if (!budget.consumePairs(1)) {
            out.status = LC_IntersectionStatus::LimitExceeded;
            return finish();
        }
        const double localTolerance = (exactDouble(tolerance) / exactDouble(view->frame().scale())).convert_to<double>();
        if (!(localTolerance > 0.0) || !std::isfinite(localTolerance)) {
            out.status = LC_IntersectionStatus::AmbiguousTopology;
            out.reason = ReferenceEventReason::NodeAccuracy;
            return finish();
        }
        LC_IntersectionOptions options;
        options.tolerance = localTolerance;
        options.strict = true;
        options.anchoredBranches = 1;
        options.maxDepth = options.maxLeafDepth = budget.depthLimit();
        options.maxBoxPairs = budget.remainingPairs();
        options.maxLeaves = options.maxGeneratedItems = budget.remainingVertices();
        options.maxOrderingComparisons = budget.remainingOrderingComparisons();
        options.analyticOccurrenceIdentity = components && bool(view->m_impl->axisContacts);
        LC_IntersectionWorkStats entered;
        LC_CertifiedQueryResult query;
        try {
            query = findCertifiedIntersections(std::move(prepared.provider), options, &entered);
        } catch (...) {
            adoptCoreWork(budget, {}, entered);
            throw;
        }
        if (!adoptCoreWork(budget, {}, entered) || query.status == LC_IntersectionStatus::LimitExceeded) {
            budget.latchLimitExceeded();
            out.status = LC_IntersectionStatus::LimitExceeded;
            return finish();
        }
        if (query.status != LC_IntersectionStatus::Ok || !query.session) {
            out.status = query.status;
            out.reason = query.status == LC_IntersectionStatus::InvalidInput
                ? ReferenceEventReason::ProofContradiction : ReferenceEventReason::UnresolvedGeometry;
            return finish();
        }
        if (!budget.adoptWork({0, 1, 1})) {
            out.status = LC_IntersectionStatus::LimitExceeded;
            return finish();
        }
        auto data = std::make_unique<ReferenceEventAnalysis::Impl>();
        data->core = std::move(query.session);
        data->providerView = view;
        data->localTolerance = options.tolerance;
        data->ownCritical = std::move(prepared.ownCritical);
        data->oppositeCritical = std::move(prepared.oppositeCritical);
        ReferenceEventBuilder builder{budget, tolerance, std::move(data)};
        if (builder.prepare() && builder.order() && builder.accuracy() &&
            (!components || builder.fringes()) && builder.publish()) {
            if (!components) {
                out.analysis.reset(new ReferenceEventAnalysis{std::move(builder.m_data)});
            } else if (builder.assemble(basis, distance)) {
                builder.m_components->events.reset(new ReferenceEventAnalysis{std::move(builder.m_data)});
                components->analysis.reset(new ReferenceComponentAnalysis{std::move(builder.m_components)});
            }
        }
        if (components) { components->reason = builder.m_componentReason; }
        out.status = builder.m_status;
        out.reason = builder.m_reason;
        return finish();
    }

private:
    static constexpr std::size_t none = std::size_t(-1);
    enum class Origin { Pair, Critical, Boundary };
    struct Witness {
        ReferenceRole role{};
        Origin origin{};
        std::size_t source = none;
        LC_Interval parameter, occurrenceParameter;
        std::size_t node = none, parent = none, head = none, tail = none;
        std::size_t nextOccurrence = none, nextNode = none, publicId = none;
        unsigned rank = 0;
        CriticalOccurrenceHandle criticalHandle;
        CriticalOccurrence critical{};
        int axis = 99;
    };
    struct Node {
        LC_Interval x, y;
        std::size_t parent = none, minimum = none, head = none, tail = none, publicId = none;
        unsigned rank = 0;
        ReferenceNode published;
    };
    struct Root {
        LC_CertifiedRootHandle handle;
        LC_CertifiedRootSnapshot snapshot;
        bool blocked = false;
    };
    ReferenceEventBuilder(WorkBudget& budget, const double tolerance,
                          std::unique_ptr<ReferenceEventAnalysis::Impl> data)
        : m_budget{budget}, m_errorSquared{exactDouble(tolerance) * exactDouble(tolerance) / 256},
          m_data{std::move(data)} {}

    bool fail(const LC_IntersectionStatus status, const ReferenceEventReason reason) {
        m_status = status;
        m_reason = reason;
        return false;
    }
    bool limit() {
        m_budget.latchLimitExceeded();
        return fail(LC_IntersectionStatus::LimitExceeded, ReferenceEventReason::None);
    }
    bool pair() { return m_budget.consumePairs(1) || limit(); }
    bool vertices(const std::size_t n) { return m_budget.consumeVertices(n) || limit(); }
    bool contradiction() { return fail(LC_IntersectionStatus::InvalidInput, ReferenceEventReason::ProofContradiction); }
    bool good() const { return m_status == LC_IntersectionStatus::Ok; }
    template<typename T> bool room(std::vector<T>& v) {
        return (m_budget.remainingVertices() != 0 && reserveAdditional(v, 1, m_budget)) || limit();
    }
    static double middle(const LC_Interval& value) {
        if (value.lo() == value.hi()) { return value.lo(); }
        const double difference = value.hi() - value.lo();
        const double result = std::isfinite(difference) ? value.lo() + difference / 2
                                                       : value.lo() / 2 + value.hi() / 2;
        return std::max(value.lo(), std::min(value.hi(), result));
    }
    const ReferenceProviders& provider() const { return *m_data->providerView; }
    std::optional<ReferenceRole> role(const std::size_t branch) {
        for (const auto candidate : {ReferenceRole::Own, ReferenceRole::Opposite,
                                     ReferenceRole::StartCutter, ReferenceRole::EndCutter}) {
            if (!pair()) { return {}; }
            if (provider().branchFor(candidate) == branch) { return candidate; }
        }
        return {};
    }
    std::size_t occurrence(std::size_t index) {
        while (m_witnesses[index].parent != index) {
            if (!pair()) { return none; }
            index = m_witnesses[index].parent;
        }
        return index;
    }
    std::size_t node(std::size_t index) {
        while (m_nodes[index].parent != index) {
            if (!pair()) { return none; }
            index = m_nodes[index].parent;
        }
        return index;
    }
    std::size_t addNode(const LC_Interval& x, const LC_Interval& y) {
        if (!room(m_nodes) || !vertices(1)) { return none; }
        if (!finiteInterval(x) || !finiteInterval(y)) { contradiction(); return none; }
        const std::size_t index = m_nodes.size();
        Node record;
        record.x = x; record.y = y;
        record.parent = record.minimum = index;
        m_nodes.push_back(record);
        return index;
    }
    bool addWitness(Witness witness, const std::size_t owner) {
        if (owner == none || !room(m_witnesses) || !vertices(1) || !pair()) { return false; }
        if (!finiteInterval(witness.parameter)) { return contradiction(); }
        const std::size_t index = m_witnesses.size();
        witness.parent = witness.head = witness.tail = index;
        witness.node = owner;
        witness.occurrenceParameter = witness.parameter;
        m_witnesses.push_back(witness);
        auto& n = m_nodes[owner];
        if (n.head == none) { n.head = index; }
        else { m_witnesses[n.tail].nextNode = index; }
        n.tail = index;
        return true;
    }
    bool prepare() {
        const std::size_t count = m_data->core->rootCount();
        if (!m_data->ownCritical) { return contradiction(); }
        if (count > (m_witnesses.max_size() - 6) / 2) { return limit(); }
        for (std::size_t i = 0; i < count; ++i) {
            if (!room(m_roots) || !vertices(1) || !pair()) { return false; }
            const auto handle = m_data->core->rootHandle(i);
            const auto snapshot = m_data->core->snapshot(handle);
            if (!snapshot) { return contradiction(); }
            m_roots.push_back({handle, *snapshot, false});
            const auto a = role(snapshot->event.branchA), b = role(snapshot->event.branchB);
            if (!good()) { return false; }
            if (!a || !b || (*a != ReferenceRole::Own && *b != ReferenceRole::Own)) { return contradiction(); }
            const auto n = addNode(snapshot->imageX, snapshot->imageY);
            Witness wa, wb;
            wa.role = *a; wb.role = *b;
            wa.origin = wb.origin = Origin::Pair;
            wa.source = wb.source = i;
            wa.parameter = snapshot->event.isolation.parameterA;
            wb.parameter = snapshot->event.isolation.parameterB;
            if (provider().m_impl->axisContacts) {
                if (!pair()) { return false; }
                // Reissue the qualified provider proof on the original domain, never infer identity
                // merely from overlapping public isolations or a copied analytic proof flag.
                const auto certificate = provider().certifyIntersection(snapshot->event.proofDomain);
                if (certificate.outcome == LC_AnalyticIntersectionCertificate::Outcome::Unique) {
                    LC_Interval unused;
                    if (wa.role == ReferenceRole::Own) {
                        wa.axis = provider().m_impl->axisIn(certificate.isolationA, unused);
                    }
                    if (wb.role == ReferenceRole::Own) {
                        wb.axis = provider().m_impl->axisIn(certificate.isolationB, unused);
                    }
                }
            }
            if (!addWitness(wa, n) || !addWitness(wb, n)) { return false; }
        }
        m_criticalStart = m_witnesses.size();
        m_criticalCount = m_data->ownCritical->occurrenceCount();
        if (m_criticalCount > 4) { return contradiction(); }
        if (m_criticalCount && (!vertices(1) || !pair())) { return false; }
        for (std::size_t i = 0; i < m_criticalCount; ++i) {
            if (!pair()) { return false; }
            const auto handle = m_data->ownCritical->occurrenceHandle(i);
            const auto snapshot = m_data->ownCritical->snapshot(handle);
            if (!snapshot) { return contradiction(); }
            Witness w;
            w.role = ReferenceRole::Own; w.origin = Origin::Critical; w.source = i;
            w.criticalHandle = handle; w.critical = snapshot->occurrence;
            w.parameter = criticalParameter(*snapshot);
            if (!addWitness(w, addNode(snapshot->imageX, snapshot->imageY))) { return false; }
        }
        m_boundaryStart = m_witnesses.size();
        for (const double t : {0.0, provider().frame().parameterEnd()}) {
            if (!pair()) { return false; }
            LC_CurveJetBounds bounds;
            if (!provider().frame().boundOffsetJet(t, t, bounds)) {
                return fail(LC_IntersectionStatus::AmbiguousTopology, ReferenceEventReason::UnresolvedGeometry);
            }
            Witness w;
            w.role = ReferenceRole::Own; w.origin = Origin::Boundary;
            w.parameter = LC_Interval::point(t);
            if (provider().m_impl->axisContacts) {
                LC_Interval unused;
                w.axis = provider().m_impl->axisIn(w.parameter, unused);
            }
            if (!addWitness(w, addNode(bounds.x, bounds.y))) { return false; }
        }
        if (provider().frame().sourceSweep().whole &&
            !joinNodes(m_witnesses[m_boundaryStart].node, m_witnesses[m_boundaryStart + 1].node)) { return false; }
        if (m_witnesses.size() > m_budget.remainingVertices() ||
            !reserveAdditional(m_order, m_witnesses.size(), m_budget) ||
            !vertices(m_witnesses.size())) { return limit(); }
        return true;
    }
    LC_Interval criticalParameter(const CriticalOccurrenceSnapshot& snapshot) const {
        if (snapshot.occurrence.atStart) { return LC_Interval::point(0); }
        if (snapshot.occurrence.atEnd) { return LC_Interval::point(provider().frame().parameterEnd()); }
        return snapshot.occurrence.parameter;
    }
    bool joinNodes(std::size_t a, std::size_t b) {
        a = node(a); if (a == none) { return false; }
        b = node(b); if (b == none || !pair()) { return false; }
        if (a == b) { return true; }
        if (!pair()) { return false; }
        const auto x = intersect(m_nodes[a].x, m_nodes[b].x);
        const auto y = intersect(m_nodes[a].y, m_nodes[b].y);
        if (!finiteInterval(x) || !finiteInterval(y)) { return contradiction(); }
        if (m_nodes[a].rank < m_nodes[b].rank) { std::swap(a, b); }
        auto& into = m_nodes[a];
        auto& from = m_nodes[b];
        into.x = x; into.y = y;
        into.minimum = std::min(into.minimum, from.minimum);
        if (into.rank == from.rank) { ++into.rank; }
        from.parent = a;
        m_witnesses[into.tail].nextNode = from.head;
        into.tail = from.tail;
        return true;
    }
    bool joinOccurrences(std::size_t a, std::size_t b) {
        if (!pair()) { return false; }
        const auto parameter = intersect(m_witnesses[a].occurrenceParameter, m_witnesses[b].occurrenceParameter);
        if (!finiteInterval(parameter)) { return contradiction(); }
        if (!joinNodes(m_witnesses[a].node, m_witnesses[b].node)) { return false; }
        if (m_witnesses[a].rank < m_witnesses[b].rank) { std::swap(a, b); }
        auto& into = m_witnesses[a];
        auto& from = m_witnesses[b];
        into.occurrenceParameter = parameter;
        if (into.axis == 99) { into.axis = from.axis; }
        if (into.rank == from.rank) { ++into.rank; }
        from.parent = a;
        m_witnesses[into.tail].nextOccurrence = from.head;
        into.tail = from.tail;
        return true;
    }
    bool refresh(const std::size_t index, const LC_Interval& parameter,
                 const LC_Interval& x, const LC_Interval& y) {
        if (!pair()) { return false; }
        const auto o = occurrence(index); if (o == none) { return false; }
        const auto n = node(m_witnesses[index].node); if (n == none || !pair()) { return false; }
        const auto p = intersect(m_witnesses[o].occurrenceParameter, parameter);
        const auto ix = intersect(m_nodes[n].x, x), iy = intersect(m_nodes[n].y, y);
        if (!finiteInterval(p) || !finiteInterval(ix) || !finiteInterval(iy)) { return contradiction(); }
        m_witnesses[index].parameter = parameter;
        m_witnesses[o].occurrenceParameter = p;
        m_nodes[n].x = ix; m_nodes[n].y = iy;
        return true;
    }
    bool refineWitness(const std::size_t index) {
        auto& w = m_witnesses[index];
        if (w.origin == Origin::Boundary) { return false; }
        if (w.origin == Origin::Pair) {
            auto& root = m_roots[w.source];
            if (root.blocked) { return false; }
            LC_CertifiedContractionAllowance allowance;
            allowance.remainingItems = m_budget.remainingVertices();
            allowance.remainingPairs = m_budget.remainingPairs();
            allowance.remainingOrderingComparisons = m_budget.remainingOrderingComparisons();
            allowance.absoluteRootDepth = m_budget.depthLimit();
            const auto before = m_data->core->cumulativeWork();
            LC_CertifiedContractionResult result;
            try {
                result = m_data->core->contract(root.handle, allowance);
            } catch (...) {
                adoptCoreWork(m_budget, before, m_data->core->cumulativeWork());
                throw;
            }
            if (!adoptCoreWork(m_budget, before, m_data->core->cumulativeWork())) { return limit(); }
            if (result.status == LC_IntersectionStatus::LimitExceeded) { return limit(); }
            if (result.status == LC_IntersectionStatus::InvalidInput) { return contradiction(); }
            if (result.status != LC_IntersectionStatus::Ok) { root.blocked = true; return false; }
            if (!result.snapshot) { return contradiction(); }
            root.snapshot = *result.snapshot;
            const auto first = 2 * w.source;
            return refresh(first, root.snapshot.event.isolation.parameterA, root.snapshot.imageX, root.snapshot.imageY) &&
                refresh(first + 1, root.snapshot.event.isolation.parameterB, root.snapshot.imageX, root.snapshot.imageY);
        }
        if (m_criticalBlocked[w.source]) { return false; }
        const auto result = m_data->ownCritical->contract(w.criticalHandle, m_budget);
        // This session directly charged m_budget; neither result ledger is an additional debit.
        if (result.workSource != CriticalWorkSource::CurrentBudget) { return contradiction(); }
        if (result.status == LC_IntersectionStatus::LimitExceeded) { return limit(); }
        if (result.status == LC_IntersectionStatus::InvalidInput) { return contradiction(); }
        if (result.status != LC_IntersectionStatus::Ok) { m_criticalBlocked[w.source] = true; return false; }
        for (std::size_t i = 0; i < m_criticalCount; ++i) {
            if (!pair()) { return false; }
            const auto wi = m_criticalStart + i;
            const auto snapshot = m_data->ownCritical->snapshot(m_witnesses[wi].criticalHandle);
            if (!snapshot) { return contradiction(); }
            if (!refresh(wi, criticalParameter(*snapshot), snapshot->imageX, snapshot->imageY)) { return false; }
        }
        return true;
    }
    bool refineOccurrence(const std::size_t index) {
        for (auto i = m_witnesses[index].head; i != none; i = m_witnesses[i].nextOccurrence) {
            if (!pair()) { return false; }
            if (refineWitness(i)) { return true; }
            if (!good()) { return false; }
        }
        return false;
    }
    bool order() {
        // Insertion comparisons are proofs, not mutable-key sort predicates. Narrowing preserves proved order.
        for (std::size_t i = 0; i < m_witnesses.size(); ++i) {
            std::size_t position = 0;
            bool merged = false;
            while (position < m_order.size()) {
                const auto a = occurrence(i); if (a == none) { return false; }
                const auto b = occurrence(m_order[position].value); if (b == none || !pair()) { return false; }
                if (a == b) { merged = true; break; }
                const auto ar = m_witnesses[a].role, br = m_witnesses[b].role;
                if (ar != br) {
                    if (ar < br) { break; }
                    ++position;
                    continue;
                }
                const auto pa = m_witnesses[a].occurrenceParameter, pb = m_witnesses[b].occurrenceParameter;
                if (pa.hi() < pb.lo()) { break; }
                if (pb.hi() < pa.lo()) { ++position; continue; }
                if (!pair()) { return false; } // Identity examination is separate from the order comparison.
                if ((pa.lo() == pa.hi() && pb.lo() == pb.hi() && pa.lo() == pb.lo()) ||
                    (ar == ReferenceRole::Own && m_witnesses[a].axis != 99 &&
                     m_witnesses[a].axis == m_witnesses[b].axis)) {
                    if (!joinOccurrences(a, b)) { return false; }
                    merged = true;
                    break;
                }
                if (refineOccurrence(a)) { continue; }
                if (!good()) { return false; }
                if (refineOccurrence(b)) { continue; }
                if (!good()) { return false; }
                return fail(LC_IntersectionStatus::AmbiguousTopology, ReferenceEventReason::UnresolvedIdentity);
            }
            if (!merged) {
                m_order.push_back({i}); // Capacity and records were admitted above; moves are separately examined.
                for (std::size_t j = m_order.size() - 1; j > position; --j) {
                    if (!pair()) { return false; }
                    m_order[j] = m_order[j - 1];
                }
                m_order[position] = {i};
            }
        }
        return true;
    }
    bool refineNode(const std::size_t index) {
        for (auto i = m_nodes[index].head; i != none; i = m_witnesses[i].nextNode) {
            if (!pair()) { return false; }
            if (refineWitness(i)) { return true; }
            if (!good()) { return false; }
        }
        return false;
    }
    bool accurate(const std::size_t index) {
        auto& record = m_nodes[index];
        LC_Interval x, y;
        if (!provider().frame().pointToWorld(record.x, record.y, x, y)) { return false; }
        if (!finiteInterval(x) || !finiteInterval(y)) { return false; }
        const RS_Vector point{middle(x), middle(y)};
        if (!isFinite2D(point)) { return false; }
        // Finiteness precedes exactDouble. This includes rounding of the actual published double node.
        const auto maximumError = [](const LC_Interval& interval, const double value) -> Rational {
            const Rational p = exactDouble(value);
            const Rational lo = p - exactDouble(interval.lo()), hi = exactDouble(interval.hi()) - p;
            return std::max(lo, hi);
        };
        const Rational ex = maximumError(x, point.x), ey = maximumError(y, point.y);
        if (ex * ex + ey * ey > m_errorSquared) { return false; }
        record.published = {point, record.x, record.y, x, y};
        return true;
    }
    bool accuracy() {
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            if (!pair()) { return false; }
            if (m_nodes[i].parent != i) { continue; }
            for (;;) {
                if (!pair()) { return false; }
                if (accurate(i)) { break; }
                if (refineNode(i)) { continue; }
                if (!good()) { return false; }
                return fail(LC_IntersectionStatus::AmbiguousTopology, ReferenceEventReason::NodeAccuracy);
            }
        }
        return true;
    }
    bool componentFailure(const ReferenceComponentReason reason) {
        m_componentReason = reason;
        return fail(LC_IntersectionStatus::AmbiguousTopology, ReferenceEventReason::None);
    }
    bool errorBound(const LC_Interval& x, const LC_Interval& y, const RS_Vector& point) const {
        if (!finiteInterval(x) || !finiteInterval(y) || !isFinite2D(point)) { return false; }
        const Rational px = exactDouble(point.x), py = exactDouble(point.y);
        const Rational dx = std::max(Rational{px - exactDouble(x.lo())}, Rational{exactDouble(x.hi()) - px});
        const Rational dy = std::max(Rational{py - exactDouble(y.lo())}, Rational{exactDouble(y.hi()) - py});
        return dx * dx + dy * dy <= m_errorSquared;
    }
    bool fringeBounds(const std::size_t witness, LC_CurveJetBounds& bounds) {
        if (!pair()) { return false; }
        const auto o = occurrence(witness); if (o == none) { return false; }
        const auto p = m_witnesses[o].occurrenceParameter;
        return provider().frame().boundOffsetJet(p.lo(), p.hi(), bounds) ||
            componentFailure(ReferenceComponentReason::UnresolvedFringe);
    }
    bool fringes() {
        if (!vertices(1) || !pair()) { return false; }
        m_components = std::make_unique<ReferenceComponentAnalysis::Impl>();
        // A root-image intersection is not a bound on a curve's full root enclosure.
        // Bound the UNION of all incident own fringes, then choose one rounded node for that union.
        for (std::size_t n = 0; n < m_nodes.size(); ++n) {
            if (!pair()) { return false; }
            if (m_nodes[n].parent != n) { continue; }
            for (;;) {
                LC_Interval x, y;
                for (auto i = m_nodes[n].head; i != none; i = m_witnesses[i].nextNode) {
                    if (!pair()) { return false; }
                    if (m_witnesses[i].role != ReferenceRole::Own) { continue; }
                    LC_CurveJetBounds b;
                    if (!fringeBounds(i, b) || !pair()) { return false; }
                    x = x.isValid() ? LC_Interval::hull(std::min(x.lo(), b.x.lo()), std::max(x.hi(), b.x.hi())) : b.x;
                    y = y.isValid() ? LC_Interval::hull(std::min(y.lo(), b.y.lo()), std::max(y.hi(), b.y.hi())) : b.y;
                }
                if (!pair()) { return false; }
                LC_Interval wx, wy;
                if (finiteInterval(x) && finiteInterval(y) && provider().frame().pointToWorld(x, y, wx, wy) &&
                    errorBound(wx, wy, RS_Vector{middle(wx), middle(wy)})) {
                    auto& target = m_nodes[n];
                    target.x = intersect(target.x, x); target.y = intersect(target.y, y);
                    if (!finiteInterval(target.x) || !finiteInterval(target.y)) { return contradiction(); }
                    target.published = {RS_Vector{middle(wx), middle(wy)}, target.x, target.y, wx, wy};
                    break;
                }
                if (refineNode(n)) { continue; }
                return good() ? componentFailure(ReferenceComponentReason::UnresolvedFringe) : false;
            }
            for (auto i = m_nodes[n].head; i != none; i = m_witnesses[i].nextNode) {
                if (!pair()) { return false; }
                if (m_witnesses[i].role != ReferenceRole::Own || m_witnesses[i].parent != i) { continue; }
                if (!room(m_components->fringes) || !vertices(1)) { return false; }
                LC_CurveJetBounds b;
                if (!fringeBounds(i, b)) { return false; }
                ReferenceFringe fringe;
                fringe.occurrence = {i}; // Private witness index until the publication map is established.
                fringe.parameter = m_witnesses[i].occurrenceParameter;
                fringe.localX = b.x; fringe.localY = b.y;
                if (!provider().frame().pointToWorld(b.x, b.y, fringe.worldX, fringe.worldY)) {
                    return componentFailure(ReferenceComponentReason::UnresolvedFringe);
                }
                m_components->fringes.push_back(fringe);
            }
        }
        return true;
    }
    struct VisibilityBasis {
        CriticalKernel kernel;
        Rational piLow, piHigh, duration;
        ExactAngle start, extent;
        bool reversed, whole;
        VisibilityBasis(const RS_EllipseData& basis, const double distance, const ReferenceFrame& frame)
            : kernel{basis, distance}, piLow{exactDouble(realPi().lo())}, piHigh{exactDouble(realPi().hi())},
              duration{exactDouble(frame.parameterEnd())}, start{exactDouble(frame.sourceSweep().start), 0},
              reversed{basis.reversed}, whole{frame.sourceSweep().whole} {
            extent = whole ? ExactAngle{0, reversed ? -2 : 2} :
                ExactAngle{exactDouble(basis.angle2) - start.constant, 0};
            if (!whole && reversed && extent.constant > 0) { extent.pi = -2; }
            if (!whole && !reversed && extent.constant < 0) { extent.pi = 2; }
        }
        ExactAngle angle(const Rational& t) const {
            return {start.constant + extent.constant * t / duration, start.pi + extent.pi * t / duration};
        }
        bool hSquared(const ExactAngle& angle, RationalRange& out) const {
            LC_Interval a, c, s;
            if (!exactAngleBounds(angle, piLow, piHigh, a) || !referenceTrig(a, c, s)) { return false; }
            const auto squared = sqr(s);
            if (!finiteInterval(squared)) { return false; }
            out = {kernel.r2 + kernel.difference * exactDouble(std::max(0.0, squared.lo())),
                   kernel.r2 + kernel.difference * exactDouble(std::min(1.0, squared.hi()))};
            return true;
        }
        int compare(const ExactAngle& a, const ExactAngle& b) const {
            const Rational constant = a.constant - b.constant, p = a.pi - b.pi;
            const Rational low = constant + p * (p < 0 ? piHigh : piLow);
            const Rational high = constant + p * (p < 0 ? piLow : piHigh);
            return low > 0 ? 1 : high < 0 ? -1 : low == 0 && high == 0 ? 0 : 2;
        }
    };
    int visibilitySign(const VisibilityBasis& basis, const Rational& t) {
        if (!pair()) { return 2; }
        const auto theta = basis.angle(t);
        RationalRange h;
        if (!basis.hSquared(theta, h)) { return 2; }
        RationalRange minimum{basis.kernel.r2, basis.kernel.r2};
        if (!basis.whole) {
            const auto last = basis.angle(basis.duration);
            const auto first = basis.reversed ? last : basis.start;
            const auto end = basis.reversed ? basis.start : last;
            const ExactAngle lo{(theta.constant + first.constant) / 2, (theta.pi + first.pi) / 2};
            const ExactAngle hi{(theta.constant + end.constant) / 2, (theta.pi + end.pi) / 2};
            RationalRange left, right;
            if (!basis.hSquared(lo, left) || !basis.hSquared(hi, right)) { return 2; }
            bool contained = false, uncertain = false;
            // Input phases and a single directed turn place every possible mirror in this fixed range.
            for (int k = -4; k <= 6; ++k) {
                if (!pair()) { return 2; }
                const ExactAngle mirror{0, k};
                const int a = basis.compare(lo, mirror), b = basis.compare(hi, mirror);
                if ((a == -1 || a == 0) && (b == 1 || b == 0)) { contained = true; break; }
                if (a == 2 || b == 2) { uncertain = true; }
            }
            if (!contained) {
                minimum = {uncertain ? basis.kernel.r2 : std::min(left.lo, right.lo),
                           std::min(left.hi, right.hi)};
            }
        }
        const Rational low = basis.kernel.axisSquared * minimum.lo * minimum.lo * h.lo -
            basis.kernel.distanceSquared * basis.kernel.r2;
        const Rational high = basis.kernel.axisSquared * minimum.hi * minimum.hi * h.hi -
            basis.kernel.distanceSquared * basis.kernel.r2;
        return low > 0 ? 1 : high < 0 ? -1 : low == 0 && high == 0 ? 0 : 2;
    }
    bool classify(const VisibilityBasis& basis, const LC_Interval& interval, ReferenceVisibility& visibility) {
        struct Box { double a, b; unsigned depth; };
        std::vector<Box> pending;
        if (m_budget.remainingVertices() == 0) { return limit(); }
        const auto splits = std::min<std::size_t>(m_budget.depthLimit(), (m_budget.remainingVertices() - 1) / 2);
        if (!reserveAdditional(pending, splits + 1, m_budget) || !vertices(1)) { return limit(); }
        pending.push_back({interval.lo(), interval.hi(), 0});
        while (!pending.empty()) {
            if (!pair()) { return false; }
            const Box box = std::move(pending.back()); pending.pop_back();
            if (!m_budget.checkDepth(box.depth)) { return limit(); }
            const auto sign = visibilitySign(basis, Rational{(exactDouble(box.a) + exactDouble(box.b)) / 2});
            if (!good()) { return false; }
            if (sign == 0) { return componentFailure(ReferenceComponentReason::UnresolvedVisibility); }
            if (sign != 2) {
                // Complete strict events exclude a change of nearest-foot visibility inside this gap:
                // another interior foot gives an own/opposite root, an endpoint a cap root, and a
                // loss at the generating foot F=0 is in the complete critical inventory.
                visibility = sign < 0 ? ReferenceVisibility::Hidden : ReferenceVisibility::Visible;
                return true;
            }
            if (box.depth >= m_budget.depthLimit()) { return limit(); }
            const double mid = middle(LC_Interval::hull(box.a, box.b));
            if (!(box.a < mid && mid < box.b)) {
                return componentFailure(ReferenceComponentReason::UnresolvedVisibility);
            }
            if (std::size_t{2} > pending.max_size() - pending.size() ||
                pending.size() + 2 > pending.capacity() || !vertices(2)) { return limit(); }
            pending.push_back({mid, box.b, box.depth + 1});
            pending.push_back({box.a, mid, box.depth + 1});
        }
        return componentFailure(ReferenceComponentReason::UnresolvedVisibility);
    }
    bool assemble(const RS_EllipseData& basis, const double distance) {
        for (auto& fringe : m_components->fringes) {
            if (!pair()) { return false; }
            const auto witness = fringe.occurrence.value;
            fringe.occurrence = publicOccurrence(witness);
            if (!good()) { return false; }
            fringe.parameter = m_data->occurrences[fringe.occurrence.value].parameter;
        }
        if (!vertices(1) || !pair()) { return false; }
        const VisibilityBasis exact{basis, distance, provider().frame()};
        if (distance < 0.0 && exact.whole && exact.kernel.r2 < 1 &&
            exact.kernel.distanceSquared == exact.kernel.axisSquared * exact.kernel.r2) {
            return componentFailure(ReferenceComponentReason::UnresolvedVisibility);
        }
        const auto& own = m_data->ownOccurrences;
        for (std::size_t i = 1; i < own.size(); ++i) {
            if (!room(m_components->spans) || !vertices(1) || !pair()) { return false; }
            const auto a = own[i - 1], b = own[i];
            const auto& from = m_data->occurrences[a.value];
            const auto& to = m_data->occurrences[b.value];
            if (!(from.parameter.hi() < to.parameter.lo())) { return contradiction(); }
            ReferenceSpan span;
            span.start = a; span.end = b;
            span.interior = LC_Interval::hull(from.parameter.hi(), to.parameter.lo());
            span.proof = distance > 0 ? ReferenceVisibilityProof::ConvexSupport :
                ReferenceVisibilityProof::CompleteEventClearance;
            span.visibility = ReferenceVisibility::Visible;
            if (distance < 0 && !classify(exact, span.interior, span.visibility)) { return false; }
            span.clearance = span.visibility == ReferenceVisibility::Visible ? LC_Interval::point(std::abs(distance)) :
                LC_Interval::hull(0.0, std::abs(distance));
            const auto index = m_components->spans.size();
            m_components->spans.push_back(span);
            if (span.visibility == ReferenceVisibility::Visible) {
                if (!room(m_components->edges) || !vertices(1) || !pair()) { return false; }
                m_components->edges.push_back({index, from.node, to.node});
            }
        }
        return graph(exact, distance);
    }
    bool hiddenEventPoint(const VisibilityBasis& basis, const double distance, const std::size_t index) {
        const auto& n = m_nodes[index];
        const Rational d = exactDouble(std::abs(distance)) / exactDouble(provider().frame().scale());
        const auto sourceWitness = [&](const LC_Interval& parameter) {
            if (!pair()) { return false; }
            if (!finiteInterval(parameter) || parameter.lo() < 0 || parameter.hi() > provider().frame().parameterEnd()) {
                return false;
            }
            LC_CurveJetBounds source;
            if (!provider().frame().boundSourceJet(parameter.lo(), parameter.hi(), source) ||
                !finiteInterval(source.x) || !finiteInterval(source.y)) { return false; }
            const auto separation = [](const LC_Interval& a, const LC_Interval& b) -> Rational {
                const Rational first = abs(Rational{exactDouble(a.lo()) - exactDouble(b.hi())});
                const Rational last = abs(Rational{exactDouble(a.hi()) - exactDouble(b.lo())});
                return std::max(first, last);
            };
            const Rational x = separation(n.x, source.x), y = separation(n.y, source.y);
            // One actual admitted source point suffices. Bounding every point in its enclosure
            // against the whole event enclosure also covers a root not representable as a double.
            return x * x + y * y < d * d;
        };
        for (auto i = n.head; i != none; i = m_witnesses[i].nextNode) {
            if (!pair()) { return false; }
            if (m_witnesses[i].role != ReferenceRole::Own) { continue; }
            const auto o = occurrence(i); if (o == none) { return false; }
            const auto& interval = m_witnesses[o].occurrenceParameter;
            const auto theta = basis.angle((exactDouble(interval.lo()) + exactDouble(interval.hi())) / 2);
            // Mirror-foot candidates are only witness selection, never an identity/nearest-foot
            // assumption. Their entire mapped enclosure must belong to the restricted source.
            for (int k = -4; k <= 6; ++k) {
                if (!pair()) { return false; }
                std::array<Rational, 2> values;
                std::size_t j = 0;
                const Rational low = basis.extent.constant + basis.extent.pi * basis.piLow;
                const Rational high = basis.extent.constant + basis.extent.pi * basis.piHigh;
                bool valid = basis.reversed ? low < 0 && high < 0 : low > 0 && high > 0;
                if (!valid) { continue; }
                for (const auto* pi : {&basis.piLow, &basis.piHigh}) {
                    const Rational denominator = basis.extent.constant + basis.extent.pi * *pi;
                    if (denominator == 0) { valid = false; break; }
                    values[j++] = basis.duration * (-theta.constant - basis.start.constant +
                        (2 * k - theta.pi - basis.start.pi) * *pi) / denominator;
                }
                LC_Interval parameter;
                if (valid && rationalBounds(std::min(values[0], values[1]), std::max(values[0], values[1]), parameter) &&
                    sourceWitness(parameter)) { return true; }
                if (!good()) { return false; }
            }
        }
        // A fixed finite set also covers hidden centre contacts whose mirror foot is the
        // generating point. Failure to find a witness is not a claim that the event is retained.
        for (unsigned i = 0; i <= 8; ++i) {
            if (!pair()) { return false; }
            LC_Interval parameter;
            const Rational t = basis.duration * i / 8;
            if (rationalBounds(t, t, parameter) && sourceWitness(parameter)) { return true; }
            if (!good()) { return false; }
        }
        return componentFailure(ReferenceComponentReason::UnresolvedEventPoint);
    }
    bool graph(const VisibilityBasis& basis, const double distance) {
        const auto count = m_data->nodes.size();
        struct Parent {
            std::size_t parent, component = none, privateNode = none;
            unsigned rank = 0;
            bool own = false;
        };
        std::vector<Parent> parents;
        if (count > m_budget.remainingVertices() / 2 ||
            !reserveAdditional(parents, count, m_budget) ||
            !reserveAdditional(m_components->incidence, count, m_budget) || !vertices(2 * count)) { return limit(); }
        for (std::size_t i = 0; i < count; ++i) {
            if (!pair()) { return false; }
            parents.push_back({i});
            ReferenceIncidence incidence; incidence.node = {i};
            m_components->incidence.push_back(std::move(incidence));
        }
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            if (!pair()) { return false; }
            if (m_nodes[i].parent != i) { continue; }
            auto& target = parents[m_nodes[i].publicId];
            target.privateNode = i;
            for (auto w = m_nodes[i].head; w != none; w = m_witnesses[w].nextNode) {
                if (!pair()) { return false; }
                target.own = target.own || m_witnesses[w].role == ReferenceRole::Own;
            }
        }
        const auto find = [&](std::size_t i) {
            while (parents[i].parent != i) {
                if (!pair()) { return none; }
                i = parents[i].parent;
            }
            return i;
        };
        for (std::size_t e = 0; e < m_components->edges.size(); ++e) {
            if (!pair()) { return false; }
            const auto& edge = m_components->edges[e];
            auto a = find(edge.start.value); if (a == none) { return false; }
            auto b = find(edge.end.value); if (b == none) { return false; }
            if (a != b) {
                if (parents[a].rank < parents[b].rank) { std::swap(a, b); }
                if (parents[a].rank == parents[b].rank) { ++parents[a].rank; }
                parents[b].parent = a;
            }
            auto& outgoing = m_components->incidence[edge.start.value].outgoing;
            auto& incoming = m_components->incidence[edge.end.value].incoming;
            if (m_budget.remainingVertices() < 2) { return limit(); }
            if (!room(outgoing) || !room(incoming) || !vertices(2)) { return false; }
            outgoing.push_back(e); incoming.push_back(e);
        }
        for (const auto& f : m_data->freeEnds) {
            if (!pair()) { return false; }
            auto& n = m_components->incidence[m_data->occurrences[f.occurrence.value].node.value];
            (f.atStart ? n.sourceStart : n.sourceEnd) = true;
        }
        for (const auto& c : m_data->criticals) {
            if (!pair()) { return false; }
            auto& n = m_components->incidence[m_data->occurrences[c.occurrence.value].node.value];
            (c.kind == CriticalKind::SimpleCusp ? n.cusp : n.stationary) = true;
        }
        for (const auto& p : m_data->pairs) {
            if (!pair()) { return false; }
            auto& n = m_components->incidence[m_data->occurrences[p.first.value].node.value];
            if (p.kind == LC_ParametricIntersection::Kind::Transverse) { n.crossing = true; }
            else if (p.kind == LC_ParametricIntersection::Kind::Tangent) { n.tangency = true; }
            else { n.construction = true; }
        }
        if (m_data->seam) {
            if (!pair()) { return false; }
            m_components->incidence[m_data->occurrences[m_data->seam->start.value].node.value].seam = true;
        }
        for (std::size_t e = 0; e < m_components->edges.size(); ++e) {
            if (!pair()) { return false; }
            const auto root = find(m_components->edges[e].start.value); if (root == none) { return false; }
            auto& index = parents[root].component;
            if (index == none) {
                if (!room(m_components->components) || !vertices(1)) { return false; }
                index = m_components->components.size();
                ReferenceComponent component; component.endpointFree = true;
                m_components->components.push_back(std::move(component));
            }
            auto& list = m_components->components[index].edges;
            if (!room(list) || !vertices(1)) { return false; }
            list.push_back(e);
        }
        for (auto& n : m_components->incidence) {
            if (!pair()) { return false; }
            if (n.incoming.empty() && n.outgoing.empty()) {
                // Other roles are cutters only; they do not belong to the retained own graph.
                if (!parents[n.node.value].own) { continue; }
                const auto privateNode = parents[n.node.value].privateNode;
                if (privateNode == none) { return contradiction(); }
                if (!hiddenEventPoint(basis, distance, privateNode)) { return false; }
                n.hiddenPoint = true;
                continue;
            }
            const auto root = find(n.node.value); if (root == none) { return false; }
            auto& c = m_components->components[parents[root].component];
            const bool end = n.incoming.empty() || n.outgoing.empty();
            c.endpointFree = c.endpointFree && !end;
            c.branching = c.branching || n.incoming.size() > 1 || n.outgoing.size() > 1;
            n.trimBoundary = end && !n.sourceStart && !n.sourceEnd;
        }
        return terminals();
    }
    bool terminals() {
        const auto occurrenceCount = m_data->occurrences.size();
        const auto edgeCount = m_components->edges.size();
        if (occurrenceCount > m_budget.remainingVertices() ||
            edgeCount > (m_budget.remainingVertices() - occurrenceCount) / 2 ||
            !reserveAdditional(m_components->occurrenceIncidence, occurrenceCount, m_budget) ||
            !reserveAdditional(m_components->terminals, edgeCount, m_budget) ||
            !vertices(occurrenceCount + 2 * edgeCount)) { return limit(); }
        m_components->occurrenceIncidence.resize(occurrenceCount);
        m_components->terminals.resize(edgeCount);
        for (std::size_t e = 0; e < edgeCount; ++e) {
            if (!pair()) { return false; }
            const auto& edge = m_components->edges[e];
            if (edge.span >= m_components->spans.size()) { return contradiction(); }
            const auto& span = m_components->spans[edge.span];
            for (const auto side : {ReferenceEdgeSide::Start, ReferenceEdgeSide::End}) {
                if (!pair()) { return false; }
                const bool start = side == ReferenceEdgeSide::Start;
                const auto occurrence = start ? span.start : span.end;
                const auto node = start ? edge.start : edge.end;
                if (occurrence.value >= occurrenceCount || node.value >= m_data->nodes.size() ||
                    m_data->occurrences[occurrence.value].role != ReferenceRole::Own ||
                    m_data->occurrences[occurrence.value].node.value != node.value) { return contradiction(); }
                auto& incidence = m_components->occurrenceIncidence[occurrence.value];
                auto& slot = start ? incidence.outgoing : incidence.incoming;
                if (slot != none) { return contradiction(); }
                slot = e;
            }
        }
        for (std::size_t e = 0; e < edgeCount; ++e) {
            if (!pair()) { return false; }
            const auto& edge = m_components->edges[e];
            const auto& span = m_components->spans[edge.span];
            for (const auto side : {ReferenceEdgeSide::Start, ReferenceEdgeSide::End}) {
                if (!pair()) { return false; }
                const bool start = side == ReferenceEdgeSide::Start;
                const auto occurrence = start ? span.start : span.end;
                ReferenceTerminal terminal;
                terminal.occurrence = occurrence;
                terminal.node = start ? edge.start : edge.end;
                terminal.edge = e; terminal.side = side;
                auto& output = m_components->terminals[e][start ? 0 : 1];
                for (std::size_t f = 0; f < m_data->freeEnds.size(); ++f) {
                    if (!pair()) { return false; }
                    const auto& freeEnd = m_data->freeEnds[f];
                    if (freeEnd.occurrence.value != occurrence.value || freeEnd.atStart != start) { continue; }
                    const auto& parameter = m_data->occurrences[occurrence.value].parameter;
                    const double endpoint = start ? 0.0 : provider().frame().parameterEnd();
                    if (parameter.lo() != endpoint || parameter.hi() != endpoint) { return contradiction(); }
                    terminal.kind = start ? ReferenceTerminalKind::SourceStart : ReferenceTerminalKind::SourceEnd;
                    terminal.freeEnd = f;
                    output = terminal;
                }
                if (output) { continue; }
                const auto& own = m_components->occurrenceIncidence[occurrence.value];
                // Retained source continuation is occurrence-specific, even at a multiway physical node.
                if ((start ? own.incoming : own.outgoing) != none) { continue; }
                if (m_data->seam) {
                    if (!pair()) { return false; }
                    const auto& seam = *m_data->seam;
                    const auto other = start ? seam.end : seam.start;
                    const auto atSeam = start ? seam.start : seam.end;
                    if (occurrence.value == atSeam.value && other.value < occurrenceCount) {
                        const auto& continuation = m_components->occurrenceIncidence[other.value];
                        if ((start ? continuation.incoming : continuation.outgoing) != none) { continue; }
                    }
                }
                bool continuation = false;
                for (std::size_t p = 0; p < m_data->pairs.size(); ++p) {
                    if (!pair()) { return false; }
                    const auto& event = m_data->pairs[p];
                    const bool first = event.first.value == occurrence.value;
                    const bool second = event.second.value == occurrence.value;
                    if (!first && !second) { continue; }
                    const auto partner = first ? event.second : event.first;
                    if ((first && second) || partner.value >= occurrenceCount ||
                        m_data->occurrences[partner.value].node.value != terminal.node.value) { return contradiction(); }
                    if (terminal.pairEvent == none) {
                        terminal.pairEvent = p; terminal.partner = partner;
                    }
                    if (m_data->occurrences[partner.value].role == ReferenceRole::Own) {
                        const auto& other = m_components->occurrenceIncidence[partner.value];
                        continuation = continuation || (start ? other.incoming : other.outgoing) != none;
                    }
                }
                if (terminal.pairEvent != none && !continuation) {
                    terminal.kind = ReferenceTerminalKind::PairTrim;
                    output = terminal;
                }
            }
        }
        return true;
    }
    ReferenceOccurrenceId publicOccurrence(const std::size_t witness) {
        const auto o = occurrence(witness);
        return {o == none ? none : m_witnesses[o].publicId};
    }
    bool publish() {
        std::size_t nodeCount = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            if (!pair()) { return false; }
            if (m_nodes[i].parent == i) { ++nodeCount; }
        }
        if (nodeCount > m_budget.remainingVertices() || m_order.size() > m_budget.remainingVertices() - nodeCount ||
            !reserveAdditional(m_data->nodes, nodeCount, m_budget) ||
            !reserveAdditional(m_data->occurrences, m_order.size(), m_budget) ||
            !vertices(nodeCount + m_order.size())) { return limit(); }
        // Assign stable physical IDs by the first issued node, independent of union-tree rank.
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            if (!pair()) { return false; }
            const auto n = node(i); if (n == none) { return false; }
            if (m_nodes[n].minimum != i) { continue; }
            m_nodes[n].publicId = m_data->nodes.size();
            m_nodes[n].published.localX = m_nodes[n].x;
            m_nodes[n].published.localY = m_nodes[n].y;
            m_data->nodes.push_back(m_nodes[n].published);
        }
        std::size_t ownCount = 0;
        for (std::size_t i = 0; i < m_order.size(); ++i) {
            if (!pair()) { return false; }
            const auto o = occurrence(m_order[i].value); if (o == none) { return false; }
            const auto n = node(m_witnesses[o].node); if (n == none) { return false; }
            auto& w = m_witnesses[o];
            w.publicId = m_data->occurrences.size();
            m_data->occurrences.push_back({w.role, w.occurrenceParameter, {m_nodes[n].publicId}});
            if (w.role == ReferenceRole::Own) { m_order[ownCount++] = {w.publicId}; }
        }
        m_order.resize(ownCount);
        m_data->ownOccurrences = std::move(m_order); // Reuse the already charged ordering slots.
        for (std::size_t i = 0; i < m_roots.size(); ++i) {
            if (!room(m_data->pairs) || !vertices(1) || !pair()) { return false; }
            const auto a = publicOccurrence(2 * i), b = publicOccurrence(2 * i + 1);
            if (!good()) { return false; }
            m_data->pairs.push_back({a, b, m_roots[i].snapshot.event.kind, m_roots[i].snapshot.event.proof});
        }
        for (std::size_t i = 0; i < m_criticalCount; ++i) {
            if (!room(m_data->criticals) || !vertices(1) || !pair()) { return false; }
            const auto wi = m_criticalStart + i;
            const auto id = publicOccurrence(wi); if (!good()) { return false; }
            m_data->criticals.push_back({id, m_witnesses[wi].critical.kind, m_witnesses[wi].critical.proof});
        }
        if (provider().frame().sourceSweep().whole) {
            if (!vertices(1) || !pair()) { return false; }
            const auto a = publicOccurrence(m_boundaryStart), b = publicOccurrence(m_boundaryStart + 1);
            if (!good()) { return false; }
            m_data->seam = ReferenceSeam{a, b};
        } else {
            for (std::size_t i = 0; i < 2; ++i) {
                if (!room(m_data->freeEnds) || !vertices(1) || !pair()) { return false; }
                const auto id = publicOccurrence(m_boundaryStart + i); if (!good()) { return false; }
                m_data->freeEnds.push_back({id, i == 0});
            }
        }
        return true;
    }

    WorkBudget& m_budget;
    Rational m_errorSquared;
    std::unique_ptr<ReferenceEventAnalysis::Impl> m_data;
    std::unique_ptr<ReferenceComponentAnalysis::Impl> m_components;
    std::vector<Root> m_roots;
    std::vector<Witness> m_witnesses;
    std::vector<Node> m_nodes;
    std::vector<ReferenceOccurrenceId> m_order;
    std::size_t m_criticalStart = 0, m_criticalCount = 0, m_boundaryStart = 0;
    std::array<bool, 4> m_criticalBlocked{};
    LC_IntersectionStatus m_status = LC_IntersectionStatus::Ok;
    ReferenceEventReason m_reason = ReferenceEventReason::None;
    ReferenceComponentReason m_componentReason = ReferenceComponentReason::None;
};

ReferenceEventAnalysis::ReferenceEventAnalysis(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
ReferenceEventAnalysis::~ReferenceEventAnalysis() = default;
const ReferenceProviders& ReferenceEventAnalysis::providers() const noexcept { return *m_impl->providerView; }
double ReferenceEventAnalysis::localTolerance() const noexcept { return m_impl->localTolerance; }
const std::vector<ReferenceOccurrence>& ReferenceEventAnalysis::occurrences() const noexcept { return m_impl->occurrences; }
const std::vector<ReferenceOccurrenceId>& ReferenceEventAnalysis::ownOccurrences() const noexcept { return m_impl->ownOccurrences; }
const std::vector<ReferenceNode>& ReferenceEventAnalysis::nodes() const noexcept { return m_impl->nodes; }
const std::vector<ReferencePairEvent>& ReferenceEventAnalysis::pairs() const noexcept { return m_impl->pairs; }
const std::vector<ReferenceCriticalEvent>& ReferenceEventAnalysis::criticals() const noexcept { return m_impl->criticals; }
const std::vector<ReferenceFreeEnd>& ReferenceEventAnalysis::freeEnds() const noexcept { return m_impl->freeEnds; }
const std::optional<ReferenceSeam>& ReferenceEventAnalysis::seam() const noexcept { return m_impl->seam; }

ReferenceEventResult analyseReferenceEvents(const RS_EllipseData& basis, const double signedDistance,
                                          const double worldTolerance, WorkBudget& budget) {
    return ReferenceEventBuilder::run(basis, signedDistance, worldTolerance, budget);
}

ReferenceComponentAnalysis::ReferenceComponentAnalysis(std::unique_ptr<Impl> impl) : m_impl{std::move(impl)} {}
ReferenceComponentAnalysis::~ReferenceComponentAnalysis() = default;
const ReferenceEventAnalysis& ReferenceComponentAnalysis::events() const noexcept { return *m_impl->events; }
const std::vector<ReferenceFringe>& ReferenceComponentAnalysis::fringes() const noexcept { return m_impl->fringes; }
const std::vector<ReferenceSpan>& ReferenceComponentAnalysis::spans() const noexcept { return m_impl->spans; }
const std::vector<ReferenceEdge>& ReferenceComponentAnalysis::edges() const noexcept { return m_impl->edges; }
const std::vector<ReferenceIncidence>& ReferenceComponentAnalysis::incidence() const noexcept { return m_impl->incidence; }
const std::vector<ReferenceOccurrenceIncidence>& ReferenceComponentAnalysis::occurrenceIncidence() const noexcept {
    return m_impl->occurrenceIncidence;
}
const ReferenceTerminal* ReferenceComponentAnalysis::terminal(const std::size_t edge, const ReferenceEdgeSide side) const noexcept {
    if (edge >= m_impl->terminals.size() ||
        (side != ReferenceEdgeSide::Start && side != ReferenceEdgeSide::End)) { return nullptr; }
    const auto& result = m_impl->terminals[edge][side == ReferenceEdgeSide::Start ? 0 : 1];
    return result ? &*result : nullptr;
}
const std::vector<ReferenceComponent>& ReferenceComponentAnalysis::components() const noexcept { return m_impl->components; }
ReferenceComponentResult analyseReferenceComponents(const RS_EllipseData& basis, const double signedDistance,
                                                  const double worldTolerance, WorkBudget& budget) {
    return ReferenceEventBuilder::components(basis, signedDistance, worldTolerance, budget);
}

} // namespace LC_EllipseOffsetGeometry
