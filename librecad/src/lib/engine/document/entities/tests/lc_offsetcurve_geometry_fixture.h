/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCURVE_GEOMETRY_FIXTURE_H
#define LC_OFFSETCURVE_GEOMETRY_FIXTURE_H

// Shared fixtures of the lc_offsetcurve_geometry_tests* test files.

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

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include "lc_curveoffset.h"
#include "lc_ellipseoffsetgeometry.h"
#include "rs_line.h"
#include "rs_spline.h"

namespace geo = LC_EllipseOffsetGeometry;

namespace {
RS_EllipseData basis(const double a = 10.0, const double ratio = 0.5,
                     const double from = 0.0, const double to = 0.0, const bool reversed = false) {
    return {RS_Vector{0.0, 0.0}, RS_Vector{a, 0.0}, ratio, from, to, reversed};
}

double dot(const RS_Vector& a, const RS_Vector& b) {
    return a.x * b.x + a.y * b.y;
}

void checkSameFields(const RS_EllipseData& a, const RS_EllipseData& b) {
    CHECK(a.center.x == b.center.x);
    CHECK(a.center.y == b.center.y);
    CHECK(a.majorP.x == b.majorP.x);
    CHECK(a.majorP.y == b.majorP.y);
    CHECK(a.ratio == b.ratio);
    CHECK(a.angle1 == b.angle1);
    CHECK(a.angle2 == b.angle2);
    CHECK(a.reversed == b.reversed);
    CHECK(a.angleDegrees == b.angleDegrees);
}

using Quad = boost::multiprecision::cpp_bin_float_quad;
using QuadJet = std::array<Quad, 6>;

Quad idealDirectedSweep(const RS_EllipseData& data, const bool whole) {
    const Quad period = 2 * boost::math::constants::pi<Quad>();
    if (whole) {
        return data.reversed ? -period : period;
    }
    Quad directed = Quad(data.angle2) - Quad(data.angle1);
    if (data.reversed && directed > 0) {
        directed -= period;
    } else if (!data.reversed && directed < 0) {
        directed += period;
    }
    return directed;
}

/** Independent 113-bit evaluation of exact input doubles, including axis normalization. */
QuadJet referenceOracle(const RS_EllipseData& data, const geo::ReferenceFrame& frame, const double delta,
                        const double t, const bool offset, const bool canonicalEndpoint = true,
                        const bool unitRate = false) {
    const bool whole = frame.sourceSweep().whole;
    const Quad directed = idealDirectedSweep(data, whole);
    const Quad sign = data.reversed ? -1 : 1;
    const Quad rate = unitRate ? Quad(1) : abs(directed) / Quad(frame.parameterEnd());
    const Quad signedRate = sign * rate;
    const Quad start = whole ? Quad(M_PI_4) : Quad(data.angle1);
    Quad angle = start + signedRate * Quad(t);
    if (!unitRate) {
        const Quad endpoint = whole ? start : Quad(data.angle2);
        if (canonicalEndpoint && t == frame.parameterEnd()) {
            angle = endpoint;
        } else if (t > 0.5 * frame.parameterEnd()) {
            // Periodically equivalent over the entire last half, not an endpoint patch.
            // This avoids treating finite-precision sin(2*pi) residue as exact zero's oracle.
            angle = endpoint - signedRate * (Quad(frame.parameterEnd()) - Quad(t));
        }
    }
    const Quad c = cos(angle);
    const Quad s = sin(angle);
    const Quad mx = Quad(data.majorP.x) / Quad(frame.scale());
    const Quad my = Quad(data.majorP.y) / Quad(frame.scale());
    const Quad r = data.ratio;
    const Quad a = sqrt(mx * mx + my * my);
    const Quad h2 = s * s + r * r * c * c;
    const Quad h = sqrt(h2);
    QuadJet jet{{mx * c - my * r * s, my * c + mx * r * s,
                 signedRate * (-mx * s - my * r * c), signedRate * (-my * s + mx * r * c), 0, 0}};
    jet[4] = -rate * rate * jet[0];
    jet[5] = -rate * rate * jet[1];
    if (offset) {
        const Quad d = Quad(delta) / Quad(frame.scale());
        const Quad factor = 1 + d * r / (a * h2 * h);
        const Quad factorDerivative = -3 * signedRate * d * r * (1 - r * r) * s * c / (a * h2 * h2 * h);
        jet[0] += d * (r * c * mx - s * my) / (a * h);
        jet[1] += d * (r * c * my + s * mx) / (a * h);
        jet[4] = factor * jet[4] + factorDerivative * jet[2];
        jet[5] = factor * jet[5] + factorDerivative * jet[3];
        jet[2] *= factor;
        jet[3] *= factor;
    }
    return jet;
}

void checkEnclosure(const LC_Interval& interval, const Quad& value) {
    REQUIRE(interval.isValid());
    REQUIRE(std::isfinite(interval.lo()));
    REQUIRE(std::isfinite(interval.hi()));
    CHECK(Quad(interval.lo()) <= value);
    CHECK(value <= Quad(interval.hi()));
}

void checkEnclosure(const LC_CurveJetBounds& bounds, const QuadJet& jet) {
    const std::array<LC_Interval, 6> intervals{{bounds.x, bounds.y, bounds.dx, bounds.dy, bounds.ddx, bounds.ddy}};
    for (std::size_t k = 0; k < intervals.size(); ++k) {
        CAPTURE(k);
        checkEnclosure(intervals[k], jet[k]);
    }
    checkEnclosure(bounds.speedSquaredProduct, jet[2] * jet[2] + jet[3] * jet[3]);
    checkEnclosure(bounds.crossProduct, jet[2] * jet[5] - jet[3] * jet[4]);
}

void checkCleared(const LC_CurveJetBounds& bounds) {
    CHECK_FALSE(bounds.x.isValid());
    CHECK_FALSE(bounds.y.isValid());
    CHECK_FALSE(bounds.dx.isValid());
    CHECK_FALSE(bounds.dy.isValid());
    CHECK_FALSE(bounds.ddx.isValid());
    CHECK_FALSE(bounds.ddy.isValid());
    CHECK_FALSE(bounds.speedSquaredProduct.isValid());
    CHECK_FALSE(bounds.crossProduct.isValid());
}

void checkSameJet(const LC_CurveJet& first, const LC_CurveJet& last) {
    CHECK(first.point.x == last.point.x);
    CHECK(first.point.y == last.point.y);
    CHECK(first.first.x == last.first.x);
    CHECK(first.first.y == last.first.y);
    CHECK(first.second.x == last.second.x);
    CHECK(first.second.y == last.second.y);
}

std::array<RS_EllipseData, 18> rateSources() {
    const double period = 2.0 * M_PI;
    const double tiny = 2.0 * RS_TOLERANCE_ANGLE;
    return {{basis(100.0, 0.5), basis(100.0, 0.5, 0.0, 0.0, true),
             basis(100.0, 0.5, 0.7, 0.7 + period), basis(100.0, 0.5, 0.7, 0.7 - period, true),
             basis(100.0, 0.5, 0.2, 6.0), basis(100.0, 0.5, 6.0, 0.2, true),
             basis(100.0, 0.5, 6.0, 0.2), basis(100.0, 0.5, 0.2, 6.0, true),
             basis(100.0, 0.5, 0.7, 0.7 + tiny), basis(100.0, 0.5, 0.7 + tiny, 0.7, true),
             basis(100.0, 0.5, period - tiny, tiny), basis(100.0, 0.5, tiny, period - tiny, true),
             basis(100.0, 0.5, tiny, period - tiny), basis(100.0, 0.5, period - tiny, tiny, true),
             basis(100.0, 0.5, 0.1, 0.8), basis(100.0, 0.5, 0.8, 0.1, true),
             basis(100.0, 0.5, period - tiny, 0.0), basis(100.0, 0.5, 0.0, period - tiny, true)}};
}

std::array<Quad, 2> factorOracle(const RS_EllipseData& data, const geo::ReferenceFrame& frame,
                                const double delta, const double t) {
    const bool whole = frame.sourceSweep().whole;
    const Quad directed = idealDirectedSweep(data, whole);
    const Quad rate = directed / Quad(frame.parameterEnd());
    const Quad start = whole ? Quad(M_PI_4) : Quad(data.angle1);
    const Quad end = whole ? start : Quad(data.angle2);
    const Quad angle = t > 0.5 * frame.parameterEnd() ?
        end - rate * (Quad(frame.parameterEnd()) - Quad(t)) : start + rate * Quad(t);
    const Quad s = sin(angle);
    const Quad c = cos(angle);
    const Quad r = data.ratio;
    const Quad a = sqrt(Quad(data.majorP.x) * Quad(data.majorP.x) + Quad(data.majorP.y) * Quad(data.majorP.y));
    const Quad h2 = r * r * c * c + s * s;
    return {{1 + Quad(delta) * r / (a * h2 * sqrt(h2)),
        -3 * rate * Quad(delta) * r * (1 - r * r) * s * c / (a * h2 * h2 * sqrt(h2))}};
}

void checkCriticalCoverage(const geo::CriticalAdapter& adapter) {
    const auto& segments = adapter.segments();
    REQUIRE_FALSE(segments.empty());
    REQUIRE(adapter.regions().size() == segments.size());
    CHECK(segments.front().t0 == 0.0);
    CHECK(segments.back().t1 == adapter.frame().parameterEnd());
    CHECK(adapter.branchCount() == 1);
    CHECK(adapter.next(0) == (adapter.frame().sourceSweep().whole ? 0 : -1));
    for (std::size_t i = 0; i < segments.size(); ++i) {
        CAPTURE(i);
        const auto& segment = segments[i];
        CHECK(segment.branch == 0);
        REQUIRE(segment.t0 < segment.t1);
        if (i != 0) { CHECK(segments[i - 1].t1 == segment.t0); }
        const auto proof = adapter.certifyInjective(i, LC_Interval::hull(segment.t0, segment.t1));
        REQUIRE(proof.available);
        CHECK(proof.segment == i);
        CHECK(proof.parameter.lo() == segment.t0);
        CHECK(proof.parameter.hi() == segment.t1);
        for (const double t : {segment.t0, segment.t0 + 0.5 * (segment.t1 - segment.t0), segment.t1}) {
            RS_Vector p;
            RS_Vector d;
            REQUIRE(adapter.evaluate(i, t, p, d));
            CHECK(geo::isFinite2D(p));
            CHECK(geo::isFinite2D(d));
            LC_Interval x, y, dx, dy;
            REQUIRE(adapter.bound(i, t, t, x, y, dx, dy));
            CHECK(x.contains(p.x));
            CHECK(y.contains(p.y));
            CHECK(dx.contains(d.x));
            CHECK(dy.contains(d.y));
        }
    }
}

void checkCriticalOccurrences(const RS_EllipseData& data, const double delta,
                              const geo::CriticalAdapter& adapter) {
    const Quad pi = boost::math::constants::pi<Quad>();
    const Quad directed = idealDirectedSweep(data, adapter.frame().sourceSweep().whole);
    const Quad start = adapter.frame().sourceSweep().whole ? Quad(M_PI_4) : Quad(data.angle1);
    const Quad a = sqrt(Quad(data.majorP.x) * Quad(data.majorP.x) + Quad(data.majorP.y) * Quad(data.majorP.y));
    const Quad r = data.ratio;
    Quad beta = 0;
    if (adapter.regime() == geo::CriticalRegime::IntermediateThresholds) {
        const Quad h2 = pow(Quad(-delta) * r / a, Quad(2) / 3);
        beta = asin(sqrt((h2 - r * r) / (1 - r * r)));
    }
    const auto& occurrences = adapter.criticalOccurrences();
    for (std::size_t i = 0; i < occurrences.size(); ++i) {
        const auto& occurrence = occurrences[i];
        CAPTURE(i, occurrence.quadrant, occurrence.winding);
        const int index = occurrence.quadrant + 4 * occurrence.winding;
        Quad angle = Quad(index) * pi / 2;
        if (occurrence.kind == geo::CriticalKind::SimpleCusp) {
            angle = index % 2 == 0 ? angle + beta : angle + pi / 2 - beta;
        }
        const Quad parameter = occurrence.atStart ? Quad(0) : occurrence.atEnd ? Quad(adapter.frame().parameterEnd()) :
            (angle - start) * Quad(adapter.frame().parameterEnd()) / directed;
        checkEnclosure(occurrence.parameter, parameter);
        CHECK(occurrence.parameter.lo() >= 0.0);
        CHECK(occurrence.parameter.hi() <= adapter.frame().parameterEnd());
        if (i != 0) { CHECK(occurrences[i - 1].parameter.hi() < occurrence.parameter.lo()); }
        CHECK(occurrence.proof == (occurrence.kind == geo::CriticalKind::SimpleCusp ?
            geo::CriticalProof::MonotonePolynomial : geo::CriticalProof::ExactAxisThreshold));
    }
}

using CriticalFloat = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<256>>;

void checkCriticalEnclosure(const LC_Interval& interval, const CriticalFloat& value) {
    REQUIRE(interval.isValid());
    REQUIRE(std::isfinite(interval.lo()));
    REQUIRE(std::isfinite(interval.hi()));
    CHECK(CriticalFloat(interval.lo()) <= value);
    CHECK(value <= CriticalFloat(interval.hi()));
}

void checkNested(const LC_Interval& inner, const LC_Interval& outer) {
    REQUIRE(inner.isValid());
    REQUIRE(outer.isValid());
    CHECK(outer.lo() <= inner.lo());
    CHECK(inner.hi() <= outer.hi());
}

void checkWork(const geo::CheckWork& actual, const geo::CheckWork& expected) {
    CHECK(actual.cacheSpans == expected.cacheSpans);
    CHECK(actual.vertices == expected.vertices);
    CHECK(actual.distancePairs == expected.distancePairs);
    CHECK(actual.deepest == expected.deepest);
    CHECK(actual.orderingComparisons == expected.orderingComparisons);
}

void checkCriticalSnapshot(const RS_EllipseData& data, const double distance, const geo::ReferenceFrame& frame,
                           const geo::CriticalOccurrenceSnapshot& snapshot) {
    const CriticalFloat pi = boost::math::constants::pi<CriticalFloat>();
    const CriticalFloat r = data.ratio;
    const CriticalFloat mx = data.majorP.x, my = data.majorP.y;
    const CriticalFloat c = 1 - r * r;
    const auto& occurrence = snapshot.occurrence;
    const int q = occurrence.quadrant + 4 * occurrence.winding;
    CriticalFloat angle = CriticalFloat(q) * pi / 2;
    CriticalFloat x, y;
    if (occurrence.kind == geo::CriticalKind::SimpleCusp) {
        const CriticalFloat norm = sqrt(mx * mx + my * my);
        const CriticalFloat h2 = pow(CriticalFloat(-distance) * r / norm, CriticalFloat(2) / 3);
        const CriticalFloat z = (h2 - r * r) / c;
        const CriticalFloat beta = asin(sqrt(z));
        angle += q % 2 == 0 ? beta : pi / 2 - beta;
        const CriticalFloat cosPower = (1 - z) * sqrt(1 - z);
        const CriticalFloat sinPower = z * sqrt(z);
        const int cosSign = occurrence.quadrant == 0 || occurrence.quadrant == 3 ? 1 : -1;
        const int sinSign = occurrence.quadrant < 2 ? 1 : -1;
        x = c * (cosSign * cosPower * mx + sinSign * sinPower * my / r);
        y = c * (cosSign * cosPower * my - sinSign * sinPower * mx / r);
        // Also qualify the cancellation-free image against the independent E + distance*N formula.
        const CriticalFloat cosine = cosSign * sqrt(1 - z);
        const CriticalFloat sine = sinSign * sqrt(z);
        const CriticalFloat speed = norm * sqrt(r * r * cosine * cosine + sine * sine);
        const CriticalFloat directX = mx * cosine - my * r * sine +
            CriticalFloat(distance) * (r * cosine * mx - sine * my) / speed;
        const CriticalFloat directY = my * cosine + mx * r * sine +
            CriticalFloat(distance) * (r * cosine * my + sine * mx) / speed;
        checkCriticalEnclosure(snapshot.imageX, directX / CriticalFloat(frame.scale()));
        checkCriticalEnclosure(snapshot.imageY, directY / CriticalFloat(frame.scale()));
        REQUIRE(snapshot.canonical);
        const CriticalFloat u = snapshot.canonical->complement ? CriticalFloat(1 - z) : z;
        checkCriticalEnclosure(snapshot.canonical->variable, u);
        checkCriticalEnclosure(snapshot.canonical->inverseAngle, asin(sqrt(u)));
    } else {
        CHECK_FALSE(snapshot.canonical);
        const bool major = occurrence.quadrant % 2 == 0;
        const int sign = occurrence.quadrant < 2 ? 1 : -1;
        const CriticalFloat factor = major ? c : CriticalFloat(r - 1 / r);
        x = sign * factor * (major ? mx : CriticalFloat(-my));
        y = sign * factor * (major ? my : mx);
    }
    const CriticalFloat period = 2 * pi;
    const CriticalFloat start = frame.sourceSweep().whole ? CriticalFloat(M_PI_4) : CriticalFloat(data.angle1);
    CriticalFloat span = frame.sourceSweep().whole ? (data.reversed ? CriticalFloat(-period) : period) :
        CriticalFloat(data.angle2) - CriticalFloat(data.angle1);
    if (!frame.sourceSweep().whole) {
        if (!data.reversed && span < 0) { span += period; }
        if (data.reversed && span > 0) { span -= period; }
    }
    const CriticalFloat parameter = occurrence.atStart ? CriticalFloat(0) : occurrence.atEnd ?
        CriticalFloat(frame.parameterEnd()) : (angle - start) * CriticalFloat(frame.parameterEnd()) / span;
    checkCriticalEnclosure(occurrence.parameter, parameter);
    checkCriticalEnclosure(snapshot.imageX, x / CriticalFloat(frame.scale()));
    checkCriticalEnclosure(snapshot.imageY, y / CriticalFloat(frame.scale()));
    LC_Interval worldX, worldY;
    REQUIRE(frame.pointToWorld(snapshot.imageX, snapshot.imageY, worldX, worldY));
    checkCriticalEnclosure(worldX, CriticalFloat(data.center.x) + x);
    checkCriticalEnclosure(worldY, CriticalFloat(data.center.y) + y);
}
} // namespace

namespace {
using CutterJet = std::array<CriticalFloat, 6>;

CutterJet cutterOracle(const RS_EllipseData& data, const double scale, const double delta,
                       const bool start, const double u) {
    const CriticalFloat angle = start ? data.angle1 : data.angle2;
    const CriticalFloat mx = CriticalFloat(data.majorP.x) / scale;
    const CriticalFloat my = CriticalFloat(data.majorP.y) / scale;
    const CriticalFloat r = data.ratio;
    const CriticalFloat c = cos(angle), s = sin(angle);
    const CriticalFloat ex = mx * c - r * my * s;
    const CriticalFloat ey = my * c + r * mx * s;
    const CriticalFloat vx = -mx * s - r * my * c;
    const CriticalFloat vy = -my * s + r * mx * c;
    const CriticalFloat speed = sqrt(vx * vx + vy * vy);
    const CriticalFloat nx = vy / speed, ny = -vx / speed;
    const CriticalFloat direction = data.reversed ? -1 : 1;
    const CriticalFloat outward = start ? -direction : direction;
    const CriticalFloat tx = outward * vx / speed, ty = outward * vy / speed;
    const CriticalFloat d = CriticalFloat(std::abs(delta)) / scale;
    const CriticalFloat pi = boost::math::constants::pi<CriticalFloat>();
    CriticalFloat ca, sa;
    if (u == 0.0) { ca = 1; sa = 0; }
    else if (u == 0.5) { ca = 0; sa = 1; }
    else if (u == 1.0) { ca = -1; sa = 0; }
    else if (u > 0.5) {
        const CriticalFloat remaining = pi * (CriticalFloat(1) - CriticalFloat(u));
        ca = -cos(remaining);
        sa = sin(remaining);
    } else {
        ca = cos(pi * CriticalFloat(u));
        sa = sin(pi * CriticalFloat(u));
    }
    const CriticalFloat rx = nx * ca + tx * sa, ry = ny * ca + ty * sa;
    return {{ex + d * rx, ey + d * ry,
             d * pi * (-nx * sa + tx * ca), d * pi * (-ny * sa + ty * ca),
             -d * pi * pi * rx, -d * pi * pi * ry}};
}

void checkCutterEnclosure(const LC_CurveJetBounds& bound, const CutterJet& oracle) {
    const std::array<LC_Interval, 6> intervals{{bound.x, bound.y, bound.dx, bound.dy, bound.ddx, bound.ddy}};
    for (std::size_t i = 0; i < intervals.size(); ++i) {
        CAPTURE(i);
        checkCriticalEnclosure(intervals[i], oracle[i]);
    }
    checkCriticalEnclosure(bound.speedSquaredProduct, oracle[2] * oracle[2] + oracle[3] * oracle[3]);
    checkCriticalEnclosure(bound.crossProduct, oracle[2] * oracle[5] - oracle[3] * oracle[4]);
}

std::vector<std::size_t> roleSegments(const geo::ReferenceProviders& provider, const geo::ReferenceRole role) {
    std::vector<std::size_t> out;
    const auto branch = provider.branchFor(role);
    if (!branch) { return out; }
    for (std::size_t i = 0; i < provider.segments().size(); ++i) {
        if (provider.segments()[i].branch == *branch) { out.push_back(i); }
    }
    return out;
}

void checkNoProviders(const geo::ReferenceProviderPreparation& result, const geo::WorkBudget& budget) {
    CHECK_FALSE(result.provider);
    CHECK_FALSE(result.ownCritical);
    CHECK_FALSE(result.oppositeCritical);
    checkWork(result.work, budget.consumed());
}

void checkUnavailableProviderProof(const LC_AnalyticIntersectionCertificate& certificate) {
    CHECK(certificate.outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    CHECK(certificate.proof == LC_IntersectionProof::Uncertified);
    CHECK_FALSE(certificate.proofDomain.parameterA.isValid());
    CHECK_FALSE(certificate.proofDomain.parameterB.isValid());
    CHECK_FALSE(certificate.isolationA.isValid());
    CHECK_FALSE(certificate.isolationB.isValid());
}

void checkProviderLayout(const geo::ReferenceProviders& provider, const bool whole, const bool omitted) {
    REQUIRE(provider.branchFor(geo::ReferenceRole::Own));
    CHECK(*provider.branchFor(geo::ReferenceRole::Own) == 0);
    CHECK(bool(provider.branchFor(geo::ReferenceRole::Opposite)) == !omitted);
    CHECK(provider.oppositeDisposition() == (omitted ? geo::OppositeDisposition::ExcludedCollapsedCircle :
        geo::OppositeDisposition::Present));
    const std::size_t offsetCount = omitted ? 1 : 2;
    CHECK(provider.branchCount() == offsetCount + (whole ? 0 : 2));
    for (std::size_t branch = 0; branch < provider.branchCount(); ++branch) {
        std::size_t count = 0;
        double previous = 0.0;
        for (const auto& segment : provider.segments()) {
            if (segment.branch != branch) { continue; }
            CHECK(segment.t0 == previous);
            CHECK(segment.t0 < segment.t1);
            previous = segment.t1;
            ++count;
        }
        REQUIRE(count > 0);
        CHECK(previous == (branch < offsetCount ? provider.frame().parameterEnd() : 1.0));
        CHECK(provider.next(branch) == (whole ? static_cast<std::ptrdiff_t>(branch) : -1));
    }
    CHECK(provider.next(provider.branchCount()) == -1);
    CHECK(provider.next(std::numeric_limits<std::size_t>::max()) == -1);
    for (const auto role : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
        CHECK(bool(provider.branchFor(role)) == !whole);
        if (!whole) {
            const auto indices = roleSegments(provider, role);
            REQUIRE(indices.size() == 2);
            CHECK(provider.segments()[indices[0]].t0 == 0.0);
            CHECK(provider.segments()[indices[0]].t1 == 0.5);
            CHECK(provider.segments()[indices[1]].t0 == 0.5);
            CHECK(provider.segments()[indices[1]].t1 == 1.0);
        }
    }
    if (!whole) {
        CHECK(*provider.branchFor(geo::ReferenceRole::StartCutter) == offsetCount);
        CHECK(*provider.branchFor(geo::ReferenceRole::EndCutter) == offsetCount + 1);
    }
    CHECK_FALSE(provider.branchFor(static_cast<geo::ReferenceRole>(999)));
}
} // namespace

namespace {
struct ConstructionBox {
    LC_IntersectionDomain box;
    double sourceEnd, capEnd;
};

ConstructionBox constructionBox(const geo::ReferenceProviders& provider, const geo::ReferenceRole offset,
                                const geo::ReferenceRole cutter, const double delta) {
    const bool start = cutter == geo::ReferenceRole::StartCutter;
    const bool outer = offset == geo::ReferenceRole::Own ? delta > 0.0 : delta < 0.0;
    const auto indices = roleSegments(provider, offset), caps = roleSegments(provider, cutter);
    REQUIRE_FALSE(indices.empty());
    REQUIRE(caps.size() == 2);
    const auto cached = provider.contactProofInterval(offset, cutter);
    REQUIRE(cached);
    const std::size_t index = start ? indices.front() : indices.back();
    const auto segment = provider.segments()[index];
    const auto cap = caps[outer ? 0 : 1];
    const auto capSegment = provider.segments()[cap];
    return {{index, cap,
             LC_Interval::hull(std::max(segment.t0, cached->lo()), std::min(segment.t1, cached->hi())),
             LC_Interval::hull(capSegment.t0, capSegment.t1)},
             start ? 0.0 : provider.frame().parameterEnd(), outer ? 0.0 : 1.0};
}

void checkConstructionProof(const geo::ReferenceProviders& provider, const ConstructionBox& target) {
    const auto& box = target.box;
    for (const bool swapped : {false, true}) {
        const LC_IntersectionDomain request{swapped ? box.segmentB : box.segmentA,
            swapped ? box.segmentA : box.segmentB, swapped ? box.parameterB : box.parameterA,
            swapped ? box.parameterA : box.parameterB};
        const auto proof = provider.certifyIntersection(request);
        REQUIRE(proof.outcome == LC_AnalyticIntersectionCertificate::Outcome::Unique);
        CHECK(proof.proof == LC_IntersectionProof::AnalyticEndpoint);
        CHECK(proof.kind == LC_ParametricIntersection::Kind::Endpoint);
        CHECK(proof.proofDomain.segmentA == request.segmentA);
        CHECK(proof.proofDomain.segmentB == request.segmentB);
        CHECK(proof.proofDomain.parameterA.lo() == request.parameterA.lo());
        CHECK(proof.proofDomain.parameterA.hi() == request.parameterA.hi());
        CHECK(proof.proofDomain.parameterB.lo() == request.parameterB.lo());
        CHECK(proof.proofDomain.parameterB.hi() == request.parameterB.hi());
        CHECK(proof.isolationA.lo() == (swapped ? target.capEnd : target.sourceEnd));
        CHECK(proof.isolationA.hi() == proof.isolationA.lo());
        CHECK(proof.isolationB.lo() == (swapped ? target.sourceEnd : target.capEnd));
        CHECK(proof.isolationB.hi() == proof.isolationB.lo());
    }
}

CriticalFloat radialDerivativeOracle(const RS_EllipseData& data, const geo::ReferenceFrame& frame,
                                     const bool start, const double t) {
    const auto current = referenceOracle(data, frame, 0.0, t, false);
    const auto endpoint = referenceOracle(data, frame, 0.0, start ? 0.0 : frame.parameterEnd(), false);
    return CriticalFloat(current[2]) * CriticalFloat(current[2]) +
        CriticalFloat(current[3]) * CriticalFloat(current[3]) +
        CriticalFloat(current[4]) * (CriticalFloat(current[0]) - CriticalFloat(endpoint[0])) +
        CriticalFloat(current[5]) * (CriticalFloat(current[1]) - CriticalFloat(endpoint[1]));
}

void checkWholeRadialProof(const geo::ReferenceProviders& provider, const geo::ReferenceRole offset,
                           const geo::ReferenceRole cutter) {
    const auto range = provider.contactProofInterval(offset, cutter);
    REQUIRE(range);
    const bool start = cutter == geo::ReferenceRole::StartCutter;
    const double endpointT = start ? 0.0 : provider.frame().parameterEnd();
    LC_CurveJetBounds endpoint, span;
    REQUIRE(provider.frame().boundSourceJet(endpointT, endpointT, endpoint));
    REQUIRE(provider.frame().boundSourceJet(range->lo(), range->hi(), span));
    const auto hPrime = span.speedSquaredProduct + span.ddx * (span.x - endpoint.x) +
        span.ddy * (span.y - endpoint.y);
    REQUIRE(hPrime.isValid());
    CHECK(hPrime.isPositive());
}
} // namespace

namespace {
unsigned radialDepth(const geo::ReferenceProviders& provider, const geo::ReferenceRole offset,
                     const geo::ReferenceRole cutter) {
    const auto range = provider.contactProofInterval(offset, cutter);
    REQUIRE(range);
    const double length = range->hi() - range->lo();
    double expected = provider.frame().parameterEnd();
    unsigned depth = 0;
    while (expected != length && depth < 20) { expected *= 0.5; ++depth; }
    REQUIRE(expected == length); // These accounting fixtures use exact dyadic T=2 and no critical gap.
    return depth;
}
} // namespace

namespace {
using EventRational = boost::multiprecision::cpp_rational;

void checkEventNodes(const geo::ReferenceEventAnalysis& analysis, const double tolerance) {
    REQUIRE_FALSE(analysis.nodes().empty());
    const EventRational maximum = EventRational(tolerance) * EventRational(tolerance) / 256;
    for (const auto& n : analysis.nodes()) {
        REQUIRE(geo::isFinite2D(n.world));
        for (const auto& v : {n.localX, n.localY, n.worldX, n.worldY}) {
            REQUIRE(v.isValid());
            REQUIRE(std::isfinite(v.lo()));
            REQUIRE(std::isfinite(v.hi()));
        }
        REQUIRE(n.worldX.contains(n.world.x));
        REQUIRE(n.worldY.contains(n.world.y));
        const auto error = [](const LC_Interval& v, const double point) -> EventRational {
            const EventRational p(point);
            const EventRational a = p - EventRational(v.lo()), b = EventRational(v.hi()) - p;
            return std::max(a, b);
        };
        const EventRational ex = error(n.worldX, n.world.x), ey = error(n.worldY, n.world.y);
        CHECK(ex * ex + ey * ey <= maximum);
        LC_Interval wx, wy;
        REQUIRE(analysis.providers().frame().pointToWorld(n.localX, n.localY, wx, wy));
        CHECK(n.worldX.lo() <= wx.lo()); CHECK(wx.hi() <= n.worldX.hi());
        CHECK(n.worldY.lo() <= wy.lo()); CHECK(wy.hi() <= n.worldY.hi());
    }
}

void checkEventRecords(const geo::ReferenceEventAnalysis& analysis, const double tolerance) {
    const auto& occurrences = analysis.occurrences();
    REQUIRE_FALSE(occurrences.empty());
    const auto validId = [&](const geo::ReferenceOccurrenceId id) {
        REQUIRE(id.value < occurrences.size());
        REQUIRE(occurrences[id.value].node.value < analysis.nodes().size());
    };
    for (const auto& o : occurrences) {
        REQUIRE(o.parameter.isValid());
        REQUIRE(o.node.value < analysis.nodes().size());
    }
    for (std::size_t i = 0; i < analysis.ownOccurrences().size(); ++i) {
        const auto id = analysis.ownOccurrences()[i];
        validId(id);
        CHECK(occurrences[id.value].role == geo::ReferenceRole::Own);
        if (i) {
            const auto prior = analysis.ownOccurrences()[i - 1];
            CHECK(occurrences[prior.value].parameter.hi() < occurrences[id.value].parameter.lo());
        }
    }
    for (std::size_t i = 1; i < occurrences.size(); ++i) {
        const auto& prior = occurrences[i - 1];
        const auto& current = occurrences[i];
        CHECK(static_cast<unsigned>(prior.role) <= static_cast<unsigned>(current.role));
        if (prior.role == current.role) {
            CHECK(prior.parameter.hi() < current.parameter.lo());
        }
    }
    for (const auto& p : analysis.pairs()) {
        validId(p.first); validId(p.second);
        CHECK(p.proof != LC_IntersectionProof::Uncertified);
        CHECK(occurrences[p.first.value].node.value == occurrences[p.second.value].node.value);
        CHECK((occurrences[p.first.value].role == geo::ReferenceRole::Own ||
               occurrences[p.second.value].role == geo::ReferenceRole::Own));
    }
    for (const auto& c : analysis.criticals()) {
        validId(c.occurrence);
        CHECK(occurrences[c.occurrence.value].role == geo::ReferenceRole::Own);
    }
    if (analysis.seam()) {
        REQUIRE(analysis.freeEnds().empty());
        const auto& s = *analysis.seam();
        validId(s.start); validId(s.end);
        CHECK(s.start.value != s.end.value);
        CHECK(occurrences[s.start.value].parameter.lo() == 0.0);
        CHECK(occurrences[s.end.value].parameter.hi() == analysis.providers().frame().parameterEnd());
        CHECK(occurrences[s.start.value].node.value == occurrences[s.end.value].node.value);
    } else {
        REQUIRE(analysis.freeEnds().size() == 2);
        for (const auto& f : analysis.freeEnds()) { validId(f.occurrence); }
    }
    checkEventNodes(analysis, tolerance);
}

struct EventFixture { RS_EllipseData source; double distance; std::size_t pairs, criticals; };
std::array<EventFixture, 6> eventFixtures() {
    return {{{basis(10.0, 0.5), 3.0, 0, 0}, {basis(10.0, 0.5), -1.0, 0, 0},
        {basis(100.0, 0.6), -36.036, 2, 4},
        {basis(10.0, 0.5, M_PI / 3, 2 * M_PI / 3), -2.0, 2, 0},
        {basis(100.0, 0.5, M_PI / 18, 35 * M_PI / 18), -49.5, 6, 4},
        {basis(100.0, 0.05, M_PI / 12, 7 * M_PI / 4), -4.0, 5, 2}}};
}
} // namespace

namespace {
bool componentVisibilityOracle(const RS_EllipseData& source, const double distance,
                               const geo::ReferenceFrame& frame, const double t) {
    if (distance > 0) { return true; }
    const CriticalFloat pi = boost::math::constants::pi<CriticalFloat>();
    const CriticalFloat period = 2 * pi;
    const bool whole = frame.sourceSweep().whole;
    const CriticalFloat start = whole ? CriticalFloat(M_PI_4) : CriticalFloat(source.angle1);
    CriticalFloat extent = whole ? (source.reversed ? -period : period) :
        CriticalFloat(source.angle2) - CriticalFloat(source.angle1);
    if (!whole && source.reversed && extent > 0) { extent -= period; }
    if (!whole && !source.reversed && extent < 0) { extent += period; }
    const CriticalFloat theta = start + extent * CriticalFloat(t) / CriticalFloat(frame.parameterEnd());
    const CriticalFloat finish = start + extent;
    const CriticalFloat a = std::min(start, finish), b = std::max(start, finish);
    const CriticalFloat scale = frame.scale();
    const CriticalFloat mx = CriticalFloat(source.majorP.x) / scale, my = CriticalFloat(source.majorP.y) / scale;
    const CriticalFloat r = source.ratio, d = CriticalFloat(-distance) / scale;
    const CriticalFloat c = cos(theta), s = sin(theta), norm = sqrt(mx * mx + my * my);
    const CriticalFloat h = sqrt(r * r * c * c + s * s);
    const CriticalFloat qx = mx * c - my * r * s - d * (r * mx * c - my * s) / (norm * h);
    const CriticalFloat qy = my * c + mx * r * s - d * (r * my * c + mx * s) / (norm * h);
    const auto nearer = [&](const CriticalFloat& phi) {
        const CriticalFloat dx = qx - (mx * cos(phi) - my * r * sin(phi));
        const CriticalFloat dy = qy - (my * cos(phi) + mx * r * sin(phi));
        return dx * dx + dy * dy < d * d - CriticalFloat("1e-100") * (1 + d * d);
    };
    // Independent vector distances, not the product predicate used in production.
    if (nearer(a) || nearer(b)) { return false; }
    for (int k = -4; k <= 6; ++k) {
        const CriticalFloat mirror = 2 * k * pi - theta;
        if (a <= mirror && mirror <= b && nearer(mirror)) { return false; }
    }
    for (unsigned i = 1; i < 64; ++i) {
        if (nearer(a + (b - a) * i / 64)) { return false; }
    }
    return true;
}

void checkComponentAnalysis(const geo::ReferenceComponentAnalysis& analysis, const RS_EllipseData& source,
                            const double distance, const double tolerance) {
    const auto& events = analysis.events();
    checkEventRecords(events, tolerance);
    const auto& own = events.ownOccurrences();
    const auto& occurrences = events.occurrences();
    REQUIRE(analysis.spans().size() + 1 == own.size());
    REQUIRE(analysis.fringes().size() == own.size());
    std::vector<unsigned> fringes(occurrences.size()), retained(analysis.spans().size());
    const EventRational maximum = EventRational(tolerance) * EventRational(tolerance) / 256;
    for (const auto& fringe : analysis.fringes()) {
        REQUIRE(fringe.occurrence.value < occurrences.size());
        const auto& o = occurrences[fringe.occurrence.value];
        CHECK(o.role == geo::ReferenceRole::Own);
        ++fringes[fringe.occurrence.value];
        CHECK(fringe.parameter.lo() == o.parameter.lo());
        CHECK(fringe.parameter.hi() == o.parameter.hi());
        const auto& node = events.nodes()[o.node.value];
        const auto error = [](const LC_Interval& v, const double point) -> EventRational {
            REQUIRE(v.isValid()); REQUIRE(std::isfinite(v.lo())); REQUIRE(std::isfinite(v.hi()));
            const EventRational p(point);
            const EventRational a = p - EventRational(v.lo()), b = EventRational(v.hi()) - p;
            return std::max(EventRational{abs(a)}, EventRational{abs(b)});
        };
        const EventRational x = error(fringe.worldX, node.world.x), y = error(fringe.worldY, node.world.y);
        CHECK(x * x + y * y <= maximum);
        for (unsigned i = 0; i <= 8; ++i) {
            const double t = fringe.parameter.lo() + (fringe.parameter.hi() - fringe.parameter.lo()) * double(i) / 8;
            const auto oracle = referenceOracle(source, events.providers().frame(), distance, t, true);
            checkEnclosure(fringe.localX, oracle[0]); checkEnclosure(fringe.localY, oracle[1]);
        }
    }
    for (const auto id : own) { CHECK(fringes[id.value] == 1); }
    for (std::size_t i = 0; i < analysis.spans().size(); ++i) {
        const auto& span = analysis.spans()[i];
        CHECK(span.start.value == own[i].value); CHECK(span.end.value == own[i + 1].value);
        CHECK(span.interior.lo() == occurrences[span.start.value].parameter.hi());
        CHECK(span.interior.hi() == occurrences[span.end.value].parameter.lo());
        REQUIRE(span.interior.lo() < span.interior.hi());
        for (const double part : {0.125, 0.5, 0.875}) {
            const double t = span.interior.lo() + part * (span.interior.hi() - span.interior.lo());
            CAPTURE(i, part, t);
            CHECK((span.visibility == geo::ReferenceVisibility::Visible) ==
                componentVisibilityOracle(source, distance, events.providers().frame(), t));
        }
        CHECK(span.clearance.isValid());
        CHECK(span.clearance.hi() == std::abs(distance));
        CHECK(span.clearance.lo() == (span.visibility == geo::ReferenceVisibility::Visible ? std::abs(distance) : 0.0));
    }
    std::vector<unsigned> incoming(analysis.edges().size()), outgoing(analysis.edges().size());
    for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
        const auto& edge = analysis.edges()[e];
        REQUIRE(edge.span < analysis.spans().size());
        const auto& span = analysis.spans()[edge.span];
        CHECK(span.visibility == geo::ReferenceVisibility::Visible);
        CHECK(edge.start.value == occurrences[span.start.value].node.value);
        CHECK(edge.end.value == occurrences[span.end.value].node.value);
        ++retained[edge.span];
    }
    for (std::size_t s = 0; s < retained.size(); ++s) {
        CHECK(retained[s] == (analysis.spans()[s].visibility == geo::ReferenceVisibility::Visible ? 1u : 0u));
    }
    REQUIRE(analysis.incidence().size() == events.nodes().size());
    std::vector<std::size_t> expectedIncoming(events.nodes().size()), expectedOutgoing(events.nodes().size());
    std::vector<bool> sourceStart(events.nodes().size()), sourceEnd(events.nodes().size());
    std::vector<bool> cusp(events.nodes().size()), stationary(events.nodes().size());
    std::vector<bool> crossing(events.nodes().size()), tangency(events.nodes().size()), construction(events.nodes().size());
    std::vector<bool> seam(events.nodes().size());
    for (const auto& freeEnd : events.freeEnds()) {
        const auto node = occurrences[freeEnd.occurrence.value].node.value;
        (freeEnd.atStart ? sourceStart[node] : sourceEnd[node]) = true;
    }
    for (const auto& critical : events.criticals()) {
        const auto node = occurrences[critical.occurrence.value].node.value;
        (critical.kind == geo::CriticalKind::SimpleCusp ? cusp[node] : stationary[node]) = true;
    }
    for (const auto& pair : events.pairs()) {
        const auto node = occurrences[pair.first.value].node.value;
        if (pair.kind == LC_ParametricIntersection::Kind::Transverse) { crossing[node] = true; }
        else if (pair.kind == LC_ParametricIntersection::Kind::Tangent) { tangency[node] = true; }
        else { construction[node] = true; }
    }
    if (events.seam()) { seam[occurrences[events.seam()->start.value].node.value] = true; }
    for (const auto& edge : analysis.edges()) {
        ++expectedOutgoing[edge.start.value]; ++expectedIncoming[edge.end.value];
    }
    for (std::size_t n = 0; n < analysis.incidence().size(); ++n) {
        const auto& row = analysis.incidence()[n];
        CHECK(row.node.value == n);
        for (const auto e : row.incoming) {
            REQUIRE(e < incoming.size()); ++incoming[e]; CHECK(analysis.edges()[e].end.value == n);
        }
        for (const auto e : row.outgoing) {
            REQUIRE(e < outgoing.size()); ++outgoing[e]; CHECK(analysis.edges()[e].start.value == n);
        }
        CHECK(row.sourceStart == sourceStart[n]); CHECK(row.sourceEnd == sourceEnd[n]);
        CHECK(row.cusp == cusp[n]); CHECK(row.stationary == stationary[n]);
        CHECK(row.crossing == crossing[n]); CHECK(row.tangency == tangency[n]);
        CHECK(row.construction == construction[n]); CHECK(row.seam == seam[n]);
        const bool hasRetainedEdge = expectedIncoming[n] || expectedOutgoing[n];
        const bool hasOwn = std::any_of(own.begin(), own.end(), [&](const auto id) {
            return occurrences[id.value].node.value == n;
        });
        CHECK(row.hiddenPoint == (hasOwn && !hasRetainedEdge));
        if (hasOwn && !hasRetainedEdge) {
            for (const auto id : own) {
                const auto& o = occurrences[id.value];
                if (o.node.value != n) { continue; }
                const double t = o.parameter.lo() + (o.parameter.hi() - o.parameter.lo()) / 2;
                CHECK_FALSE(componentVisibilityOracle(source, distance, events.providers().frame(), t));
            }
        }
        const bool expectedTrim = hasRetainedEdge && (!expectedIncoming[n] || !expectedOutgoing[n]) &&
            !sourceStart[n] && !sourceEnd[n];
        CHECK(row.trimBoundary == expectedTrim);
    }
    std::vector<unsigned> membership(analysis.edges().size());
    std::vector<std::size_t> nodeComponent(events.nodes().size(), std::size_t(-1));
    std::size_t componentIndex = 0;
    for (const auto& component : analysis.components()) {
        REQUIRE_FALSE(component.edges.empty());
        std::size_t previous = std::size_t(-1);
        std::vector<bool> used(events.nodes().size());
        for (const auto e : component.edges) {
            REQUIRE(e < membership.size()); ++membership[e];
            if (previous != std::size_t(-1)) { CHECK(previous < e); }
            previous = e;
            used[analysis.edges()[e].start.value] = used[analysis.edges()[e].end.value] = true;
        }
        bool endpointFree = true, branching = false;
        std::vector<bool> reachable(events.nodes().size());
        reachable[analysis.edges()[component.edges[0]].start.value] = true;
        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto e : component.edges) {
                const auto& edge = analysis.edges()[e];
                if (reachable[edge.start.value] != reachable[edge.end.value]) {
                    reachable[edge.start.value] = reachable[edge.end.value] = true;
                    changed = true;
                }
            }
        }
        for (std::size_t n = 0; n < used.size(); ++n) {
            if (!used[n]) { continue; }
            CHECK(reachable[n]);
            REQUIRE(nodeComponent[n] == std::size_t(-1));
            nodeComponent[n] = componentIndex;
            const auto& row = analysis.incidence()[n];
            endpointFree = endpointFree && !row.incoming.empty() && !row.outgoing.empty();
            branching = branching || row.incoming.size() > 1 || row.outgoing.size() > 1;
        }
        CHECK(component.endpointFree == endpointFree); CHECK(component.branching == branching);
        ++componentIndex;
    }
    for (std::size_t e = 0; e < membership.size(); ++e) {
        CHECK(membership[e] == 1); CHECK(incoming[e] == 1); CHECK(outgoing[e] == 1);
    }
}
} // namespace

namespace {
// The two nonrepresentable roots share an exact algebraic parameter on branch zero.
// No spatial epsilon, floating seed equality, or overlap alone proves that identity.
class SharedAlgebraicOccurrence final : public LC_ParametricCurves {
public:
    enum class Evidence { Valid, Unavailable, WrongSegment, EmptyDomain, WrongParameter };
    explicit SharedAlgebraicOccurrence(Evidence evidence, std::shared_ptr<unsigned> calls)
        : m_evidence{evidence}, m_calls{std::move(calls)} {}
    const std::vector<LC_ParametricSegment>& segments() const override { return m_segments; }
    std::size_t branchCount() const override { return 3; }
    std::ptrdiff_t next(std::size_t) const override { return -1; }
    bool evaluate(std::size_t segment, double t, RS_Vector& point, RS_Vector& derivative) const override {
        if (segment >= m_segments.size() || !std::isfinite(t) ||
            t < m_segments[segment].t0 || t > m_segments[segment].t1) { return false; }
        const double root = std::sqrt(2.0);
        point = segment == 0 ? RS_Vector{t, 0} : RS_Vector{root + (segment == 2 ? t : 0), t};
        derivative = segment == 0 ? RS_Vector{1, 0} : RS_Vector{segment == 2 ? 1.0 : 0.0, 1};
        return true;
    }
    bool bound(std::size_t segment, double a, double b, LC_Interval& x, LC_Interval& y,
               LC_Interval& dx, LC_Interval& dy) const override {
        x = y = dx = dy = {};
        if (segment >= m_segments.size() || !std::isfinite(a) || !std::isfinite(b) || a > b ||
            a < m_segments[segment].t0 || b > m_segments[segment].t1) { return false; }
        const auto t = LC_Interval::hull(a, b), root = sqrt(LC_Interval::point(2));
        x = segment == 0 ? t : segment == 1 ? root : root + t;
        y = segment == 0 ? LC_Interval::point(0) : t;
        dx = LC_Interval::point(segment == 1 ? 0 : 1);
        dy = LC_Interval::point(segment == 0 ? 0 : 1);
        return true;
    }
    LC_AnalyticOccurrenceIdentityCertificate certifyOccurrenceIdentity(
        const LC_ParametricIntersection& a, bool firstA,
        const LC_ParametricIntersection& b, bool secondA) const override {
        ++*m_calls;
        if (m_evidence == Evidence::Unavailable || !firstA || !secondA || a.branchA != 0 || b.branchA != 0 ||
            a.branchB == b.branchB || a.branchB > 2 || b.branchB > 2) { return {}; }
        LC_AnalyticOccurrenceIdentityCertificate out{true, a.proofDomain, b.proofDomain,
                                                     sqrt(LC_Interval::point(2))};
        if (m_evidence == Evidence::WrongSegment) { out.firstDomain.segmentA = 3; }
        if (m_evidence == Evidence::EmptyDomain) { out.secondDomain.parameterA = {}; }
        if (m_evidence == Evidence::WrongParameter) { out.parameter = LC_Interval::point(0); }
        return out;
    }
private:
    Evidence m_evidence;
    std::shared_ptr<unsigned> m_calls;
    const std::vector<LC_ParametricSegment> m_segments{{0, 0, 2}, {1, -1, 1}, {2, -1, 1}};
};
}

namespace {
RS_SplineData cacheLayoutFixture(const std::size_t degree, const std::vector<double>& breaks) {
    RS_SplineData data;
    data.degree = degree;
    const std::size_t spans = breaks.size() - 1;
    for (std::size_t i = 0; i <= degree * spans; ++i) {
        data.controlPoints.emplace_back(double(i), double(i * i));
        data.weights.push_back(1.0);
    }
    for (std::size_t i = 0; i < breaks.size(); ++i) {
        data.knotslist.insert(data.knotslist.end(), i == 0 || i == spans ? degree + 1 : degree, breaks[i]);
    }
    return data;
}

void checkCacheSpans(const RS_SplineData& data, const geo::CacheLayoutResult& layout,
                     const std::vector<double>& breaks) {
    REQUIRE(layout.status == geo::CacheLayoutStatus::Ok);
    REQUIRE(layout.spanCount() == breaks.size() - 1);
    for (std::size_t k = 0; k < layout.spanCount(); ++k) {
        const auto& span = layout.spans[k];
        CHECK(span.degree == data.degree);
        CHECK(span.parameter.lo() == breaks[k]); CHECK(span.parameter.hi() == breaks[k + 1]);
        for (std::size_t i = 0; i <= data.degree; ++i) {
            const auto& actual = span.controls[i];
            const auto& expected = data.controlPoints[data.degree * k + i];
            CHECK(actual.valid == expected.valid);
            CHECK(actual.x == expected.x); CHECK(actual.y == expected.y); CHECK(actual.z == expected.z);
        }
    }
    checkWork(layout.work, {breaks.size() - 1, data.controlPoints.size(), 0, 0});
}

void checkLayoutRefusal(const RS_SplineData& data, const geo::CheckWork& spent = {}) {
    geo::WorkBudget budget;
    const auto layout = geo::inspectCacheLayout(data, budget);
    CHECK(layout.status == geo::CacheLayoutStatus::InvalidLayout);
    CHECK(layout.spanCount() == 0); CHECK(layout.spans.empty());
    CHECK(budget.status() == geo::BudgetStatus::Ok);
    checkWork(layout.work, spent); checkWork(layout.work, budget.consumed());
}
}

namespace {
// Test-only directed dyadic arithmetic. Every rounding decision is an exact
// integer/rational comparison, independent of LC_Interval, libm and the fenv.
using OracleInteger = boost::multiprecision::cpp_int;
const EventRational& oracleGrid() {
    static const EventRational grid{OracleInteger{1} << 192};
    return grid;
}
OracleInteger oracleFloor(const EventRational& value) {
    const OracleInteger n = numerator(value), d = denominator(value);
    OracleInteger result = n / d;
    if (n < 0 && n % d != 0) { --result; }
    return result;
}
struct OutwardOracle {
    EventRational lo, hi;
    OutwardOracle(const EventRational& lower, const EventRational& upper)
        : lo{EventRational{oracleFloor(lower * oracleGrid())} / oracleGrid()},
          hi{-EventRational{oracleFloor(-upper * oracleGrid())} / oracleGrid()} {}
    explicit OutwardOracle(const EventRational& point) : OutwardOracle{point, point} {}
};
OutwardOracle operator+(const OutwardOracle& a, const OutwardOracle& b) { return {a.lo + b.lo, a.hi + b.hi}; }
OutwardOracle operator-(const OutwardOracle& a) { return {-a.hi, -a.lo}; }
OutwardOracle operator-(const OutwardOracle& a, const OutwardOracle& b) { return a + (-b); }
OutwardOracle operator*(const OutwardOracle& a, const OutwardOracle& b) {
    const std::array<EventRational, 4> products{{a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi}};
    return {*std::min_element(products.begin(), products.end()), *std::max_element(products.begin(), products.end())};
}
OutwardOracle operator/(const OutwardOracle& a, const OutwardOracle& b) {
    REQUIRE(b.lo > 0);
    return a * OutwardOracle{EventRational{1} / b.hi, EventRational{1} / b.lo};
}
OutwardOracle oracleSqrt(const OutwardOracle& a) {
    REQUIRE(a.lo >= 0);
    const EventRational scale = oracleGrid() * oracleGrid();
    const OracleInteger low = oracleFloor(a.lo * scale), high = -oracleFloor(-a.hi * scale);
    const OracleInteger lower = boost::multiprecision::sqrt(low);
    OracleInteger upper = boost::multiprecision::sqrt(high);
    if (upper * upper < high) { ++upper; }
    REQUIRE(lower * lower <= low); REQUIRE((lower + 1) * (lower + 1) > low);
    REQUIRE(upper * upper >= high);
    return {EventRational{lower} / oracleGrid(), EventRational{upper} / oracleGrid()};
}
const OutwardOracle& oraclePi() {
    static const OutwardOracle pi = [] {
        const auto atanBounds = [](const EventRational& x) -> std::array<EventRational, 2> {
            EventRational sum = 0, term = x;
            for (unsigned k = 0; k < 32; ++k) {
                EventRational signedTerm = term;
                if (k % 2) { signedTerm = -signedTerm; }
                sum += signedTerm / (2 * k + 1); term *= x * x;
            }
            return {sum, EventRational{sum + term / 65}};
        };
        // Exact alternating remainders and Machin's identity enclose REAL pi.
        const auto a = atanBounds(EventRational{1} / 5), b = atanBounds(EventRational{1} / 239);
        return OutwardOracle{16 * a[0] - 4 * b[1], 16 * a[1] - 4 * b[0]};
    }();
    return pi;
}
std::array<OutwardOracle, 2> oracleTrig(const OutwardOracle& angle) {
    const double estimate = EventRational{(angle.lo + angle.hi) / 2}.convert_to<double>();
    REQUIRE(std::isfinite(estimate));
    // This estimate only chooses an integer reduction. Its validity is checked
    // by the outward reduced interval, not assumed from rounded pi or libm.
    const int axis = int(std::lround(estimate / M_PI_2));
    const OutwardOracle x = angle - oraclePi() * OutwardOracle{EventRational{axis} / 2};
    REQUIRE(x.lo >= -1); REQUIRE(x.hi <= 1);
    std::array<EventRational, 34> inverseFactorial;
    inverseFactorial[0] = 1;
    for (unsigned n = 1; n <= 33; ++n) { inverseFactorial[n] = inverseFactorial[n - 1] / n; }
    const OutwardOracle square = x * x;
    OutwardOracle sine{-inverseFactorial[31]}, cosine{inverseFactorial[32]};
    for (int k = 14; k >= 0; --k) {
        const EventRational c = k % 2 ? -inverseFactorial[2 * k + 1] : inverseFactorial[2 * k + 1];
        sine = OutwardOracle{c} + square * sine;
    }
    for (int k = 15; k >= 0; --k) {
        const EventRational c = k % 2 ? -inverseFactorial[2 * k] : inverseFactorial[2 * k];
        cosine = OutwardOracle{c} + square * cosine;
    }
    // Degree-32 Taylor/Lagrange remainders: all trig derivatives have modulus
    // <=1 and |x|<=1, so BOTH errors are <=1/33! on the entire interval.
    const OutwardOracle remainder{-inverseFactorial[33], inverseFactorial[33]};
    sine = x * sine + remainder; cosine = cosine + remainder;
    switch ((axis % 4 + 4) % 4) {
    case 0: return {cosine, sine};
    case 1: return {-sine, cosine};
    case 2: return {-cosine, -sine};
    case 3: return {sine, -cosine};
    }
    FAIL("Invalid oracle quadrant");
    return {cosine, sine};
}
std::array<OutwardOracle, 2> oracleEllipseOffset(const RS_EllipseData& source, const double distance,
                                              const double scale, const double duration, const OutwardOracle& t) {
    const EventRational rawExtent = EventRational(source.angle2) - EventRational(source.angle1);
    OutwardOracle extent{rawExtent};
    const OutwardOracle two{EventRational{2}};
    if (!source.reversed && rawExtent < 0) { extent = extent + two * oraclePi(); }
    if (source.reversed && rawExtent > 0) { extent = extent - two * oraclePi(); }
    const auto trig = oracleTrig(OutwardOracle{EventRational(source.angle1)} + extent * t / OutwardOracle{EventRational(duration)});
    const auto& c = trig[0]; const auto& s = trig[1];
    // Normalize the exact raw doubles BEFORE fixed-grid rounding, preserving
    // subnormal/huge axes; no world-valued intermediate is rounded to zero.
    const OutwardOracle mx{EventRational(source.majorP.x) / EventRational(scale)};
    const OutwardOracle my{EventRational(source.majorP.y) / EventRational(scale)};
    const OutwardOracle r{EventRational(source.ratio)}, d{EventRational(distance) / EventRational(scale)};
    const auto norm = oracleSqrt(mx * mx + my * my);
    const auto h = oracleSqrt(r * r * c * c + s * s);
    const auto normalScale = d / (norm * h);
    return {mx * c - r * my * s + normalScale * (r * mx * c - my * s),
            my * c + r * mx * s + normalScale * (r * my * c + mx * s)};
}

std::array<Quad, 2> cachePointOracle(const geo::CacheSpan& span, const RS_EllipseData& source,
                                   const geo::ReferenceFrame& frame, const Quad& t) {
    std::array<std::array<Quad, 2>, 4> points;
    for (std::size_t i = 0; i <= span.degree; ++i) {
        points[i] = {(Quad(span.controls[i].x) - Quad(source.center.x)) / Quad(frame.scale()),
                     (Quad(span.controls[i].y) - Quad(source.center.y)) / Quad(frame.scale())};
    }
    for (std::size_t level = span.degree; level > 0; --level) {
        for (std::size_t i = 0; i < level; ++i) {
            for (unsigned k = 0; k < 2; ++k) { points[i][k] = (1 - t) * points[i][k] + t * points[i + 1][k]; }
        }
    }
    return points[0];
}
void checkChordCleared(const geo::CurveChordBounds& bounds) {
    for (const auto& interval : {bounds.startX, bounds.startY, bounds.endX, bounds.endY,
                                 bounds.x, bounds.y, bounds.deviation}) { CHECK_FALSE(interval.isValid()); }
}
RS_SplineData arcCache(const RS_EllipseData& source, const double distance, const std::size_t degree) {
    const auto frame = geo::ReferenceFrame::create(source, distance);
    REQUIRE(frame);
    LC_CurveJet a, b;
    REQUIRE(frame->offsetJet(0, a)); REQUIRE(frame->offsetJet(frame->parameterEnd(), b));
    const auto world = [&](const RS_Vector& point) {
        return RS_Vector{source.center.x + frame->scale() * point.x, source.center.y + frame->scale() * point.y};
    };
    auto data = cacheLayoutFixture(degree, {0, 1});
    data.controlPoints.front() = world(a.point); data.controlPoints.back() = world(b.point);
    if (degree == 3) {
        const double h = frame->parameterEnd() / 3;
        data.controlPoints[1] = world({a.point.x + h * a.first.x, a.point.y + h * a.first.y});
        data.controlPoints[2] = world({b.point.x - h * b.first.x, b.point.y - h * b.first.y});
    }
    return data;
}
void checkBoundsRelation(const geo::CacheBoundsResult& result, const double distance, const double tolerance) {
    REQUIRE(result.status == geo::CacheBoundsStatus::Ok); REQUIRE(result.analysis);
    const auto& a = *result.analysis;
    REQUIRE_FALSE(a.witnesses().empty());
    const auto& r = a.reference(); const auto& events = r.events();
    const auto scale = LC_Interval::point(events.providers().frame().scale());
    const auto threshold = LC_Interval::point(2) * LC_Interval::point(tolerance) / scale;
    const auto floor = (LC_Interval::point(std::abs(distance)) - LC_Interval::point(2.5) * LC_Interval::point(tolerance)) / scale;
    for (const auto& w : a.witnesses()) {
        REQUIRE(w.cache.span < a.layout().spanCount()); REQUIRE(w.edge < r.edges().size());
        CHECK(w.cache.parameter.lo() >= 0); CHECK(w.cache.parameter.hi() <= 1);
        CHECK(w.cache.parameter.lo() < w.cache.parameter.hi());
        CHECK(w.geometryError.isValid()); CHECK(w.geometryError.hi() <= threshold.lo());
        CHECK(w.clearanceLowerBound.lo() >= floor.hi());
        const auto& edge = r.edges()[w.edge]; const auto& span = r.spans()[edge.span];
        CHECK(span.visibility == geo::ReferenceVisibility::Visible);
        if (w.kind == geo::CacheWitnessKind::Interior) {
            CHECK(w.occurrence.value == std::size_t(-1)); CHECK(w.node.value == std::size_t(-1));
            CHECK(w.referenceParameter.lo() >= span.interior.lo()); CHECK(w.referenceParameter.hi() <= span.interior.hi());
            CHECK_FALSE(w.candidateNodeError.isValid());
            const auto expected = LC_Interval::point(std::abs(distance)) / scale - w.geometryError;
            CHECK(w.clearanceLowerBound.lo() == expected.lo()); CHECK(w.clearanceLowerBound.hi() == expected.hi());
        } else {
            const bool start = w.kind == geo::CacheWitnessKind::StartFringe;
            CHECK(w.occurrence.value == (start ? span.start.value : span.end.value));
            CHECK(w.node.value == (start ? edge.start.value : edge.end.value));
            CHECK(w.candidateNodeError.isValid()); CHECK(w.geometryError.hi() >= w.candidateNodeError.hi());
            const auto expected = LC_Interval::point(std::abs(distance)) / scale - w.candidateNodeError;
            CHECK(w.clearanceLowerBound.lo() == expected.lo()); CHECK(w.clearanceLowerBound.hi() == expected.hi());
        }
    }
    for (std::size_t span = 0; span < a.layout().spanCount(); ++span) {
        double covered = 0;
        while (covered < 1) {
            double next = covered;
            for (const auto& w : a.witnesses()) {
                if (w.cache.span == span && w.cache.parameter.lo() <= covered) { next = std::max(next, w.cache.parameter.hi()); }
            }
            REQUIRE(next > covered); covered = next;
        }
    }
    // Candidate refinement adds two spans per split, including discarded proof branches.
    CHECK(result.work.cacheSpans >= result.layoutWork.cacheSpans);
    CHECK((result.work.cacheSpans - result.layoutWork.cacheSpans) % 2 == 0);
    CHECK(result.work.vertices > result.referenceWork.vertices);
    CHECK(result.work.distancePairs > result.referenceWork.distancePairs);
}
}

namespace {
LC_EllipseOffsetDefinition localTopologyDefinition(const RS_EllipseData& source, const double distance = 1.0,
                                                  const bool reversed = false) {
    LC_EllipseOffsetDefinition definition;
    definition.basis = source; definition.distance = std::abs(distance);
    definition.towardCentre = distance < 0; definition.cacheReversed = reversed;
    definition.relTolerance = .01;
    return definition;
}

RS_SplineData stationaryKnotArcCache(const RS_EllipseData& source, const double distance,
                                     const double from, const double to) {
    const auto frame = geo::ReferenceFrame::create(source, distance);
    REQUIRE(frame);
    LC_CurveJet first, middle, last;
    const double startParameter = frame->parameterEnd() * from;
    const double middleParameter = startParameter + frame->parameterEnd() * (to - from) / 2;
    const double endParameter = frame->parameterEnd() * to;
    REQUIRE(frame->offsetJet(startParameter, first)); REQUIRE(frame->offsetJet(middleParameter, middle));
    REQUIRE(frame->offsetJet(endParameter, last));
    const auto world = [&](const RS_Vector& point) {
        return RS_Vector{source.center.x + frame->scale() * point.x,
                         source.center.y + frame->scale() * point.y};
    };
    auto data = cacheLayoutFixture(3, {0, .5, 1});
    const auto a = world(first.point), b = world(middle.point), c = world(last.point);
    data.controlPoints = {a, a + (b - a) / 3, b, b, b, b + (c - b) * (2.0 / 3.0), c};
    return data;
}

void checkLocalTopologyAccepted(const geo::CacheLocalTopologyResult& result, const geo::WorkBudget& budget) {
    CAPTURE(static_cast<int>(result.status), static_cast<int>(result.boundsStatus),
            result.work.cacheSpans, result.work.vertices,
            result.work.distancePairs, result.work.deepest);
    REQUIRE(result.status == geo::CacheLocalTopologyStatus::Ok);
    REQUIRE(result.analysis);
    REQUIRE_FALSE(result.analysis->witnesses().empty());
    checkWork(result.work, budget.consumed());
    CHECK(result.analysis->bounds().status == geo::CacheBoundsStatus::Ok);
}

void checkLocalTopologyRefused(const geo::CacheLocalTopologyResult& result, const geo::WorkBudget& budget) {
    CHECK(result.status != geo::CacheLocalTopologyStatus::Ok);
    CHECK_FALSE(result.analysis);
    checkWork(result.work, budget.consumed());
}

void checkLocalWitnessIdentities(const geo::CacheLocalTopologyAnalysis& analysis, const double tolerance = .01) {
    const auto& bounds = analysis.bounds();
    REQUIRE(bounds.analysis);
    const auto& layout = bounds.analysis->layout();
    const auto& reference = bounds.analysis->reference();
    const auto& events = reference.events();
    bool interior = false, start = false, end = false;
    const double threshold = 2 * tolerance /
        reference.events().providers().frame().scale();
    for (const auto& witness : analysis.witnesses()) {
        REQUIRE(witness.cache.span < layout.spanCount());
        REQUIRE(witness.normalizedSpan < layout.spanCount());
        REQUIRE(witness.edge < reference.edges().size());
        const auto& edge = reference.edges()[witness.edge];
        REQUIRE(edge.span < reference.spans().size());
        const auto& span = reference.spans()[edge.span];
        if (witness.kind == geo::CacheWitnessKind::Interior) {
            interior = true;
            CHECK(witness.occurrence.value == std::size_t(-1));
            CHECK(witness.node.value == std::size_t(-1));
            CHECK(witness.referenceParameter.lo() < witness.referenceParameter.hi());
            CHECK(witness.startEndpointError.hi() <= threshold);
            CHECK(witness.endEndpointError.hi() <= threshold);
            const auto degree = layout.spans[witness.cache.span].degree;
            if (degree == 1) { CHECK(witness.candidateDerivativeProjection.lo() > 0); }
            else {
                CHECK(witness.candidateDerivativeProjection.lo() >= 0);
                CHECK(witness.candidateDerivativeProjection.hi() > 0);
            }
            CHECK(witness.referenceDerivativeProjection.lo() >= 0);
        } else {
            const bool isStart = witness.kind == geo::CacheWitnessKind::StartFringe;
            const auto occurrence = isStart ? span.start : span.end;
            const auto node = isStart ? edge.start : edge.end;
            CHECK(witness.occurrence.value == occurrence.value);
            CHECK(witness.node.value == node.value);
            REQUIRE(occurrence.value < events.occurrences().size());
            CHECK(events.occurrences()[occurrence.value].role == geo::ReferenceRole::Own);
            CHECK(events.occurrences()[occurrence.value].node.value == node.value);
            CHECK(witness.referenceParameter.lo() == events.occurrences()[occurrence.value].parameter.lo());
            CHECK(witness.referenceParameter.hi() == events.occurrences()[occurrence.value].parameter.hi());
            CHECK(witness.candidateAtStart == isStart);
            CHECK((isStart ? witness.cache.parameter.lo() == 0.0 : witness.cache.parameter.hi() == 1.0));
            CHECK(witness.candidateDerivativeProjection.lo() > 0);
            CHECK(witness.referenceDerivativeProjection.lo() > 0);
            start = start || isStart; end = end || !isStart;
        }
    }
    CHECK(interior); CHECK(start); CHECK(end);
}
} // namespace

namespace {
RS_SplineData accountingBulgeCache(const RS_EllipseData& source) {
    auto cache = arcCache(source, 1, 3);
    const auto start = cache.controlPoints.front(), chord = cache.controlPoints.back() - start;
    const double length = std::hypot(chord.x, chord.y);
    const RS_Vector normal{-chord.y * .03 / length, chord.x * .03 / length};
    // The cubic's actual perpendicular excursion is .03/(2*sqrt(3)) < .01,
    // but the unsplit control hull has .03 deviation and cannot pass a .02 error bound.
    cache.controlPoints[1] = start + chord / 3 + normal;
    cache.controlPoints[2] = start + chord * (2.0 / 3.0) - normal;
    return cache;
}
}

namespace {
constexpr std::size_t noTerminal = std::size_t(-1);
RS_EllipseData terminalSource(RS_EllipseData source, const bool reversed) {
    if (reversed) { std::swap(source.angle1, source.angle2); source.reversed = true; }
    return source;
}
geo::ReferenceComponentResult terminalGraph(const RS_EllipseData& source, const double distance) {
    geo::WorkBudget budget;
    auto result = geo::analyseReferenceComponents(source, distance, 1e-5, budget);
    CAPTURE(result.status, result.reason, result.eventReason);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
    checkWork(result.work, budget.consumed());
    return result;
}
void checkTerminalMetadata(const geo::ReferenceComponentAnalysis& analysis) {
    const auto& occurrences = analysis.events().occurrences();
    REQUIRE(analysis.occurrenceIncidence().size() == occurrences.size());
    std::vector<std::size_t> incoming(occurrences.size(), noTerminal), outgoing = incoming;
    for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
        const auto& edge = analysis.edges()[e]; const auto& span = analysis.spans()[edge.span];
        REQUIRE(outgoing[span.start.value] == noTerminal); REQUIRE(incoming[span.end.value] == noTerminal);
        outgoing[span.start.value] = e; incoming[span.end.value] = e;
        for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
            const auto* terminal = analysis.terminal(e, side);
            if (!terminal) { continue; }
            const bool start = side == geo::ReferenceEdgeSide::Start;
            CHECK(terminal->role == geo::ReferenceRole::Own); CHECK(terminal->edge == e); CHECK(terminal->side == side);
            CHECK(terminal->occurrence.value == (start ? span.start.value : span.end.value));
            CHECK(terminal->node.value == (start ? edge.start.value : edge.end.value));
            CHECK(occurrences[terminal->occurrence.value].node.value == terminal->node.value);
            if (terminal->kind == geo::ReferenceTerminalKind::PairTrim) {
                CHECK(terminal->freeEnd == noTerminal);
                REQUIRE(terminal->pairEvent < analysis.events().pairs().size());
                const auto& pair = analysis.events().pairs()[terminal->pairEvent];
                CHECK(((pair.first.value == terminal->occurrence.value && pair.second.value == terminal->partner.value) ||
                       (pair.second.value == terminal->occurrence.value && pair.first.value == terminal->partner.value)));
                CHECK(occurrences[terminal->partner.value].node.value == terminal->node.value);
            } else {
                CHECK(terminal->pairEvent == noTerminal); CHECK(terminal->partner.value == noTerminal);
                REQUIRE(terminal->freeEnd < analysis.events().freeEnds().size());
                const auto& freeEnd = analysis.events().freeEnds()[terminal->freeEnd];
                CHECK(freeEnd.occurrence.value == terminal->occurrence.value); CHECK(freeEnd.atStart == start);
                CHECK(terminal->kind == (start ? geo::ReferenceTerminalKind::SourceStart : geo::ReferenceTerminalKind::SourceEnd));
                const double parameter = start ? 0.0 : analysis.events().providers().frame().parameterEnd();
                CHECK(occurrences[terminal->occurrence.value].parameter.lo() == parameter);
                CHECK(occurrences[terminal->occurrence.value].parameter.hi() == parameter);
            }
        }
        CHECK_FALSE(analysis.terminal(e, static_cast<geo::ReferenceEdgeSide>(99)));
    }
    for (std::size_t i = 0; i < occurrences.size(); ++i) {
        CHECK(analysis.occurrenceIncidence()[i].incoming == incoming[i]);
        CHECK(analysis.occurrenceIncidence()[i].outgoing == outgoing[i]);
    }
    CHECK_FALSE(analysis.terminal(noTerminal, geo::ReferenceEdgeSide::Start));
}
}

namespace {
void checkPublicPath(const LC_OffsetCheckResult& result, const geo::WorkBudget& budget, const double distance,
                     const double tolerance) {
    CAPTURE(result.reason, result.span, result.work.cacheSpans, result.work.vertices,
            result.work.distancePairs, result.work.orderingComparisons, result.work.deepest);
    REQUIRE(result.reason == LC_OffsetCheckResult::Reason::None); REQUIRE(bool(result)); REQUIRE(result.analysis);
    checkWork(result.work, budget.consumed());
    const auto& proof = *result.analysis;
    REQUIRE_FALSE(proof.pieces().empty()); REQUIRE_FALSE(proof.edges().empty());
    const double scale = proof.reference().events().providers().frame().scale();
    const auto threshold = LC_Interval::point(2) * LC_Interval::point(tolerance) / LC_Interval::point(scale);
    const auto floor = (LC_Interval::point(distance) - LC_Interval::point(2.5) * LC_Interval::point(tolerance)) /
        LC_Interval::point(scale);
    std::size_t span = 0;
    double candidate = 0;
    for (const auto& piece : proof.pieces()) {
        if (piece.normalizedSpan != span) {
            REQUIRE(candidate == 1); REQUIRE(piece.normalizedSpan == span + 1);
            ++span; candidate = 0;
        }
        CHECK(piece.candidateParameter.lo() == candidate);
        REQUIRE(piece.candidateParameter.lo() < piece.candidateParameter.hi());
        candidate = piece.candidateParameter.hi();
        REQUIRE(piece.referenceParameter.lo() < piece.referenceParameter.hi());
        CHECK(piece.geometryError.hi() <= threshold.lo()); CHECK(piece.clearanceLowerBound.lo() >= floor.hi());
        CHECK(piece.candidateDepth + piece.referenceDepth <= budget.depthLimit());
    }
    CHECK(candidate == 1); CHECK(span + 1 == proof.layout().spanCount());
    for (const auto edge : proof.edges()) {
        const auto& reference = proof.reference().spans()[proof.reference().edges()[edge].span];
        std::vector<const geo::CachePathPiece*> intervals;
        for (const auto& piece : proof.pieces()) { if (piece.edge == edge) { intervals.push_back(&piece); } }
        REQUIRE_FALSE(intervals.empty());
        std::sort(intervals.begin(), intervals.end(), [](const auto* a, const auto* b) {
            return a->referenceParameter.lo() < b->referenceParameter.lo();
        });
        double covered = reference.interior.lo();
        bool symbolicJoin = false;
        const geo::CachePathPiece* previous = nullptr;
        unsigned startsAtCut = 0, endsAtCut = 0;
        for (const auto* piece : intervals) {
            const auto& interval = piece->referenceParameter;
            startsAtCut += piece->startsAtCut; endsAtCut += piece->endsAtCut;
            if (piece->startsAtCut || piece->endsAtCut) {
                REQUIRE(proof.cut()); REQUIRE_FALSE(proof.cut()->transition); CHECK(proof.cut()->edge == edge);
                if (piece->startsAtCut) { CHECK(interval.lo() == proof.cut()->referenceParameter.lo()); }
                if (piece->endsAtCut) { CHECK(interval.hi() == proof.cut()->referenceParameter.hi()); }
            }
            if (previous && previous->endsAtCut && piece->startsAtCut) {
                // Enclosing boxes overlap, but actual domains meet at ONE shared certified root.
                REQUIRE_FALSE(symbolicJoin); symbolicJoin = true;
                CHECK(covered == proof.cut()->referenceParameter.hi());
                CHECK(interval.lo() == proof.cut()->referenceParameter.lo());
            } else { CHECK(interval.lo() == covered); }
            covered = interval.hi(); previous = piece;
        }
        CHECK(covered == reference.interior.hi());
        const bool cutEdge = proof.cut() && !proof.cut()->transition && proof.cut()->edge == edge;
        CHECK(symbolicJoin == cutEdge); CHECK(startsAtCut == unsigned(cutEdge)); CHECK(endsAtCut == unsigned(cutEdge));
        for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
            CHECK(std::count_if(proof.endpoints().begin(), proof.endpoints().end(), [&](const auto& endpoint) {
                return endpoint.edge == edge && endpoint.side == side;
            }) == 1);
        }
    }
    if (proof.closed()) {
        REQUIRE(proof.cut()); CHECK_FALSE(proof.startTerminal()); CHECK_FALSE(proof.endTerminal());
        const auto& cut = *proof.cut();
        CHECK(cut.candidateParameter.lo() == 0); CHECK(cut.candidateParameter.hi() == 0);
        CHECK(cut.closingCandidateParameter.lo() == 1); CHECK(cut.closingCandidateParameter.hi() == 1);
        if (!cut.transition) {
            CHECK(cut.proofParameter.lo() <= cut.referenceParameter.lo());
            CHECK(cut.referenceParameter.hi() <= cut.proofParameter.hi());
            CHECK(cut.firstSign.hi() < 0); CHECK(cut.lastSign.lo() > 0); CHECK(cut.derivativeProjection.lo() > 0);
            CHECK(cut.geometryError.hi() <= threshold.lo()); CHECK(cut.clearanceLowerBound.lo() >= floor.hi());
            CHECK(cut.referenceImageDiameter.hi() <= threshold.lo()/32);
            CHECK(proof.pieces().front().startsAtCut); CHECK(proof.pieces().back().endsAtCut);
            CHECK(cut.referenceParameter.lo() == cut.closingReferenceParameter.lo());
            CHECK(cut.referenceParameter.hi() == cut.closingReferenceParameter.hi());
        }
    }
    else { REQUIRE(proof.startTerminal()); REQUIRE(proof.endTerminal()); CHECK_FALSE(proof.cut()); }
}
LC_OffsetCheckResult publicArc(const std::size_t degree, const bool reversed, geo::WorkBudget& budget) {
    const auto source = basis(1, 1, .25, .2501);
    auto cache = arcCache(source, 1, degree);
    if (reversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
    return geo::checkCache(cache, localTopologyDefinition(source, 1, reversed), .01, budget);
}
RS_SplineData phaseRing(const bool split, const bool sourceReversed = false, const bool cacheReversed = false,
                        const bool rotateKnot = false, const double splitParameter = .25) {
    using Net = std::array<RS_Vector, 4>;
    std::vector<Net> pieces;
    Net net{{{2, 0}, {2, 9.0 / 8}, {9.0 / 8, 2}, {0, 2}}};
    for (unsigned quadrant = 0; quadrant < 4; ++quadrant) {
        pieces.push_back(net);
        for (auto& p : net) { p = {-p.y, p.x}; }
    }
    if (split) {
        net = pieces.front(); Net left, right;
        left[0] = net[0]; right[3] = net[3];
        for (unsigned level = 1; level <= 3; ++level) {
            for (unsigned i = 0; i <= 3 - level; ++i) {
                net[i] = net[i] * (1-splitParameter) + net[i + 1] * splitParameter;
            }
            left[level] = net[0]; right[3 - level] = net[3 - level];
        }
        pieces.front() = left; pieces.insert(pieces.begin() + 1, right);
        std::rotate(pieces.begin(), pieces.begin() + 1, pieces.end());
    } else if (rotateKnot) { std::rotate(pieces.begin(), pieces.begin() + 1, pieces.end()); }
    std::vector<double> knots;
    for (std::size_t i = 0; i <= pieces.size(); ++i) { knots.push_back(double(i)); }
    auto cache = cacheLayoutFixture(3, knots);
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        for (std::size_t j = 0; j <= 3; ++j) { cache.controlPoints[3 * i + j] = pieces[i][j]; }
    }
    if (sourceReversed != cacheReversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
    return cache;
}
void checkPhaseOracle(const LC_OffsetCheckResult& result, const bool sourceReversed, const bool split,
                      const bool north = false) {
    REQUIRE(result.analysis); REQUIRE(result.analysis->cut());
    const auto& cut = *result.analysis->cut(); REQUIRE_FALSE(cut.transition);
    const auto& frame = result.analysis->reference().events().providers().frame();
    const Quad pi = boost::math::constants::pi<Quad>();
    const Quad angle = split ? atan2(Quad(403), Quad(945)) : north ? pi / 2 : Quad(0);
    Quad difference = angle - Quad(frame.sourceSweep().start);
    if (sourceReversed && difference > 0) { difference -= 2 * pi; }
    if (!sourceReversed && difference < 0) { difference += 2 * pi; }
    const Quad parameter = difference * Quad(frame.parameterEnd()) / (sourceReversed ? -2 * pi : 2 * pi);
    checkEnclosure(cut.referenceParameter, parameter);
    CHECK(2 * (sqrt(Quad(1) + Quad(89) / 8192) - 1) < Quad(".011"));
    CHECK(Quad(114) - 150 * Quad(".25") > 0); // radial error polynomial increases for v in [0,1/4]
    // Bernstein product coefficients of x*y'-y*x' are positive on the entire quarter.
    const std::array<std::array<Quad, 2>, 4> p{{{{2,0}},{{2,Quad(9)/8}},{{Quad(9)/8,2}},{{0,2}}}};
    constexpr unsigned c3[] = {1,3,3,1}, c2[] = {1,2,1}, c5[] = {1,5,10,10,5,1};
    for (unsigned k = 0; k <= 5; ++k) {
        Quad coefficient = 0;
        for (unsigned i = 0; i <= 3; ++i) {
            if (k < i || k - i > 2) { continue; }
            const auto j = k - i;
            const Quad dx = 3 * (p[j+1][0] - p[j][0]), dy = 3 * (p[j+1][1] - p[j][1]);
            coefficient += (p[i][0] * dy - p[i][1] * dx) * c3[i] * c2[j] / c5[k];
        }
        CHECK(coefficient > 0);
    }
}
RS_SplineData materializedCache(const RS_EllipseData& source, const double distance, const double tolerance) {
    const RS_Ellipse ellipse{nullptr, source};
    const auto side = ((distance < 0) != source.reversed) ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    auto options = LC_CurveOffset::makeDirectOptions(ellipse, std::abs(distance), tolerance);
    if (distance < 0) { options.mode = LC_CurveOffsetMode::Trimmed; }
    const auto made = LC_CurveOffset::createEntities(ellipse, LC_CurveOffset::makeSideRequest(side, std::abs(distance)),
        options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok); REQUIRE(made.entities.size() == 1);
    const auto* spline = dynamic_cast<const RS_Spline*>(made.entities[0].get()); REQUIRE(spline);
    return spline->getData();
}
RS_SplineData cachePieces(const RS_SplineData& source, const std::size_t begin, const std::size_t end) {
    REQUIRE(begin < end);
    const auto degree = std::size_t(source.degree);
    REQUIRE(degree * end < source.controlPoints.size());
    std::vector<double> knots;
    for (std::size_t i = begin; i <= end; ++i) { knots.push_back(double(i)); }
    auto result = cacheLayoutFixture(degree, knots);
    std::copy(source.controlPoints.begin() + degree * begin, source.controlPoints.begin() + degree * end + 1,
        result.controlPoints.begin());
    return result;
}
void checkPublicRefusal(const LC_OffsetCheckResult& result, const LC_OffsetCheckResult::Reason reason,
                        const geo::WorkBudget& budget) {
    CAPTURE(result.reason, result.span, result.work.cacheSpans, result.work.vertices,
        result.work.distancePairs, result.work.deepest, result.work.orderingComparisons);
    CHECK(result.reason == reason); CHECK_FALSE(result.analysis); CHECK_FALSE(bool(result));
    checkWork(result.work, budget.consumed());
}
std::array<RS_SplineData, 2> twoComponentCaches() {
    const auto source = basis(100, .05, M_PI / 12, 7 * M_PI / 4);
    const RS_Ellipse ellipse{nullptr, source};
    auto options = LC_CurveOffset::makeDirectOptions(ellipse, 4, 1e-4); options.mode = LC_CurveOffsetMode::Trimmed;
    const auto made = LC_CurveOffset::createEntities(ellipse,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 4), options, LC_CurveOffset::makeDirectSourceBudget());
    CAPTURE(made.status, made.entities.size());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok); REQUIRE(made.entities.size() == 2);
    std::array<RS_SplineData, 2> caches;
    for (unsigned i = 0; i < 2; ++i) {
        const auto* spline = dynamic_cast<const RS_Spline*>(made.entities[i].get()); REQUIRE(spline);
        caches[i] = spline->getData();
    }
    if (caches[0].controlPoints.front() == caches[0].controlPoints.back()) { std::swap(caches[0], caches[1]); }
    REQUIRE(caches[0].controlPoints.front() != caches[0].controlPoints.back());
    REQUIRE(caches[1].controlPoints.front() == caches[1].controlPoints.back());
    return caches;
}
RS_SplineData upperLensCache() {
    // Independent s=98 crossing: sin(alpha)^2=7104/7500 for E(100,50), D=-49.
    const Quad pi = boost::math::constants::pi<Quad>();
    const Quad alpha = asin(sqrt(Quad(7104) / 7500));
    const Quad width = pi - 2 * alpha;
    const auto jet = [](const Quad& angle) -> std::array<Quad, 4> {
        const Quad c = cos(angle), s = sin(angle), h = sqrt(Quad(25) * c*c + 100*s*s);
        const Quad factor = 1 - Quad(24500) / (100 * h*h*h);
        return {100*c - 245*c/h, 50*s - 490*s/h, -100*s*factor, 50*c*factor};
    };
    std::vector<double> knots; for (unsigned i = 0; i <= 16; ++i) { knots.push_back(double(i)); }
    auto cache = cacheLayoutFixture(3, knots);
    const Quad step = width / 16;
    for (unsigned i = 0; i < 16; ++i) {
        const auto a = jet(alpha + step*i), b = jet(alpha + step*(i+1));
        cache.controlPoints[3*i] = {double(a[0]), double(a[1])};
        cache.controlPoints[3*i+1] = {double(a[0] + step*a[2]/3), double(a[1] + step*a[3]/3)};
        cache.controlPoints[3*i+2] = {double(b[0] - step*b[2]/3), double(b[1] - step*b[3]/3)};
        cache.controlPoints[3*i+3] = {double(b[0]), double(b[1])};
    }
    // The algebraic crossing image has exactly zero Y, not an arbitrary coordinate join.
    cache.controlPoints.front().y = cache.controlPoints.back().y = 0;
    REQUIRE(cache.controlPoints.front().x > 17); REQUIRE(cache.controlPoints.back().x < -17);
    return cache;
}
}

namespace {
RS_SplineData nonNearestCutCache(const bool sourceReversed = false, const bool cacheReversed = false) {
    // An independently specified CCW triangle, with its horizontal top split at
    // an interior point. No producer, private certificate or fitted inverse.
    auto cache = cacheLayoutFixture(1, {0,1,2,3,4});
    cache.controlPoints = {{.25,0},{-4,0},{0,-4},{4,0},{.25,0}};
    if (sourceReversed != cacheReversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
    return cache;
}

void checkStartCutInventory(const geo::CacheTopologyAnalysis& proof, const double tolerance) {
    REQUIRE_FALSE(proof.startCutAxes().empty()); REQUIRE_FALSE(proof.startCuts().empty());
    const auto& stats = proof.searchStats();
    REQUIRE(stats.selectedCut < proof.startCuts().size()); REQUIRE(stats.nearestCut < proof.startCuts().size());
    CHECK(stats.acceptedRoutes == 1); CHECK(stats.memoStates > 0);
    REQUIRE_FALSE(proof.startCutPieces(stats.selectedCut).empty());
    const auto& frame = proof.reference().events().providers().frame();
    const auto threshold = LC_Interval::point(2) * LC_Interval::point(tolerance) / LC_Interval::point(frame.scale());
    for (std::size_t axis = 0; axis < proof.startCutAxes().size(); ++axis) {
        for (const auto edge : proof.edges()) {
            const auto& span = proof.reference().spans()[proof.reference().edges()[edge].span];
            std::vector<const geo::CacheStartCutRegion*> cells;
            for (const auto& region : proof.startCutRegions()) {
                if (region.edge == edge && region.axis == axis) { cells.push_back(&region); }
            }
            REQUIRE_FALSE(cells.empty());
            std::sort(cells.begin(), cells.end(), [](const auto* a, const auto* b) {
                return a->parameter.lo() < b->parameter.lo();
            });
            double covered = span.interior.lo();
            for (const auto* cell : cells) {
                CHECK(cell->parameter.lo() == covered); REQUIRE(cell->parameter.lo() < cell->parameter.hi());
                covered = cell->parameter.hi();
                switch (cell->kind) {
                case geo::CacheStartCutRegionKind::Separated:
                    CHECK((cell->value.lo() > 0 || cell->value.hi() < 0)); break;
                case geo::CacheStartCutRegionKind::Far:
                    CHECK(cell->distance.lo() > threshold.hi()); break;
                case geo::CacheStartCutRegionKind::Reverse:
                    CHECK(cell->derivative.hi() < 0); break;
                case geo::CacheStartCutRegionKind::UniqueRoot: {
                    REQUIRE(cell->cut < proof.startCuts().size()); const auto& cut = proof.startCuts()[cell->cut];
                    CHECK_FALSE(cut.transition); CHECK(cut.edge == edge);
                    CHECK(cut.proofParameter.lo() <= cell->parameter.lo());
                    CHECK(cell->parameter.hi() <= cut.proofParameter.hi());
                    CHECK(cut.firstSign.hi() < 0); CHECK(cut.lastSign.lo() > 0);
                    CHECK(cut.derivativeProjection.lo() > 0);
                    REQUIRE_FALSE(proof.startCutPieces(cell->cut).empty());
                    CHECK(proof.startCutLapAdmission(cell->cut).has_value());
                    CHECK(proof.startCutExclusion(cell->cut).kind == geo::CacheStartCutExclusionKind::None);
                    break;
                }
                case geo::CacheStartCutRegionKind::ExcludedRoot: {
                    REQUIRE(cell->cut < proof.startCuts().size()); const auto& cut = proof.startCuts()[cell->cut];
                    CHECK_FALSE(cut.transition); CHECK(cut.edge == edge);
                    CHECK(cut.proofParameter.lo() <= cell->parameter.lo());
                    CHECK(cell->parameter.hi() <= cut.proofParameter.hi());
                    CHECK(cut.firstSign.hi() < 0); CHECK(cut.lastSign.lo() > 0);
                    CHECK(cut.derivativeProjection.lo() > 0);
                    CHECK(proof.startCutPieces(cell->cut).empty());
                    CHECK_FALSE(proof.startCutLapAdmission(cell->cut));
                    const auto evidence = proof.startCutExclusion(cell->cut);
                    REQUIRE(evidence.kind != geo::CacheStartCutExclusionKind::None);
                    if (evidence.kind == geo::CacheStartCutExclusionKind::Distance) {
                        CHECK(evidence.bound.lo() > threshold.hi());
                    } else if (evidence.kind == geo::CacheStartCutExclusionKind::BackwardEndpoint) {
                        CHECK(evidence.bound.hi() < 0);
                        const auto& net = proof.layout().spans[evidence.start ? cut.span : cut.closingSpan];
                        bool foundDirection = false;
                        for (std::size_t k = 1; k <= net.degree; ++k) {
                            const Quad x = Quad(net.controls[k].x) - Quad(net.controls[0].x);
                            const Quad y = Quad(net.controls[k].y) - Quad(net.controls[0].y);
                            if (x == 0 && y == 0) { continue; }
                            foundDirection = true;
                            for (std::size_t j = 0; j <= net.degree; ++j) {
                                CHECK((Quad(net.controls[j].x) - Quad(net.controls[0].x))*y ==
                                      (Quad(net.controls[j].y) - Quad(net.controls[0].y))*x);
                            }
                            break;
                        }
                        CHECK(foundDirection);
                    } else {
                        REQUIRE(evidence.kind == geo::CacheStartCutExclusionKind::CircleSupport);
                        CHECK(evidence.bound.lo() > 0);
                        CHECK((Quad(evidence.point.x)-Quad(evidence.centre.x))*Quad(cut.axisX.lo()) +
                              (Quad(evidence.point.y)-Quad(evidence.centre.y))*Quad(cut.axisY.lo()) == 0);
                    }
                    break;
                }
                }
            }
            CHECK(covered == span.interior.hi()); // no omitted cut-search fringe
        }
    }
}
}

#endif
