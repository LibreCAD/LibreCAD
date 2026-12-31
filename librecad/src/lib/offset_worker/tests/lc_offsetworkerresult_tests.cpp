/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <catch2/catch_test_macros.hpp>

#include "../lc_offsetworkerresult.h"
#include "lc_offsetworkerwire.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"

#include <QCborMap>
#include <QCborValue>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {
namespace Req = LC_OffsetWorkerRequest;
namespace Reply = LC_OffsetWorkerResult;
namespace Trim = LC_OffsetCacheTrim;
namespace Geo = LC_EllipseOffsetGeometry;
namespace Wire = LC_OffsetWorkerWire;
using Refusal = LC_OffsetCurveRefusal;
using Reason = LC_OffsetCheckResult::Reason;
using Status = LC_CurveOffsetStatus;
constexpr const char* tags = "[lc-offsetcurve][worker-protocol][reply]";
constexpr double pi = 3.14159265358979323846;

void same(double a, double b) { CHECK(std::memcmp(&a, &b, sizeof(double)) == 0); }
void same(const RS_Vector& a, const RS_Vector& b) {
    same(a.x, b.x); same(a.y, b.y); same(a.z, b.z); CHECK(a.valid == b.valid);
}
void same(const Trim::Section&, const Trim::Section&);
void same(const Trim::Fragment&, const Trim::Fragment&);
void same(const Trim::RootProvenance&, const Trim::RootProvenance&);
void same(const Trim::Result::ConicFragment&, const Trim::Result::ConicFragment&);
template<class T> void sameValues(const std::vector<T>& a, const std::vector<T>& b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) same(a[i], b[i]);
}
void same(const RS_EllipseData& a, const RS_EllipseData& b) {
    same(a.center, b.center); same(a.majorP, b.majorP); same(a.ratio, b.ratio);
    same(a.angle1, b.angle1); same(a.angle2, b.angle2); CHECK(a.reversed == b.reversed);
    CHECK(a.isArc == b.isArc); same(a.angleDegrees, b.angleDegrees);
    same(a.startAngleDegrees, b.startAngleDegrees); same(a.otherAngleDegrees, b.otherAngleDegrees);
    same(a.angularLength, b.angularLength);
}
void same(const RS_SplineData& a, const RS_SplineData& b) {
    sameValues(a.controlPoints, b.controlPoints); sameValues(a.knotslist, b.knotslist);
    sameValues(a.weights, b.weights); sameValues(a.fitPoints, b.fitPoints);
    CHECK(a.degree == b.degree); CHECK(a.type == b.type); CHECK(a.savedOpenType == b.savedOpenType);
    sameValues(a.savedOpenKnots, b.savedOpenKnots);
    CHECK(a.m_closedFlag == b.m_closedFlag); CHECK(a.m_periodicFlag == b.m_periodicFlag);
}
void same(const LC_EllipseOffsetDefinition& a, const LC_EllipseOffsetDefinition& b) {
    same(a.basis, b.basis); same(a.distance, b.distance); same(a.relTolerance, b.relTolerance);
    CHECK(a.towardCentre == b.towardCentre); CHECK(a.cacheReversed == b.cacheReversed);
}
void same(const Geo::CheckWork& a, const Geo::CheckWork& b) {
    CHECK(a.cacheSpans == b.cacheSpans); CHECK(a.vertices == b.vertices);
    CHECK(a.distancePairs == b.distancePairs); CHECK(a.deepest == b.deepest);
    CHECK(a.orderingComparisons == b.orderingComparisons);
}
void same(const LC_OffsetOutputUsage& a, const LC_OffsetOutputUsage& b) {
    CHECK(a.cubicPieces == b.cubicPieces); CHECK(a.outputEntities == b.outputEntities);
    CHECK(a.deepEntities == b.deepEntities);
}
void same(const Reply::Curve& a, const Reply::Curve& b) {
    same(a.cache, b.cache); same(a.definition, b.definition); same(a.worldTolerance, b.worldTolerance);
    CHECK(a.closed == b.closed); sameValues(a.grips, b.grips); same(a.midpoint, b.midpoint);
}
void same(const Reply::Native& a, const Reply::Native& b) {
    CHECK(a.refusal == b.refusal); CHECK(a.engineStatus == b.engineStatus); CHECK(a.checkReason == b.checkReason);
    same(a.checkWork, b.checkWork); same(a.throughWork, b.throughWork);
    CHECK(a.engineRuns == b.engineRuns); CHECK(a.changed == b.changed);
    CHECK(a.curve.has_value() == b.curve.has_value()); if (a.curve && b.curve) same(*a.curve, *b.curve);
    same(a.attemptedOutputUsage, b.attemptedOutputUsage);
    CHECK(a.attemptedDeepCountComplete == b.attemptedDeepCountComplete);
    same(a.outputUsage, b.outputUsage); CHECK(a.sampleUnits == b.sampleUnits);
    CHECK(a.ordinaryStatus == b.ordinaryStatus); same(a.ordinaryUsage, b.ordinaryUsage);
    REQUIRE(a.ordinary.size() == b.ordinary.size());
    for (std::size_t i = 0; i < a.ordinary.size(); ++i) {
        REQUIRE(a.ordinary[i].index() == b.ordinary[i].index());
        if (const auto* line = std::get_if<Req::Segment>(&a.ordinary[i])) {
            const auto& other = std::get<Req::Segment>(b.ordinary[i]);
            same(line->start, other.start); same(line->end, other.end);
        } else same(std::get<RS_SplineData>(a.ordinary[i]), std::get<RS_SplineData>(b.ordinary[i]));
    }
}
void same(const LC_Interval& a, const LC_Interval& b) { same(a.lo(), b.lo()); same(a.hi(), b.hi()); }
void same(const Trim::Location& a, const Trim::Location& b) {
    CHECK(a.rawSpan == b.rawSpan); same(a.localParameter, b.localParameter);
}
void same(const Trim::Endpoint& a, const Trim::Endpoint& b) {
    CHECK(a.labels == b.labels); same(a.source, b.source); CHECK(a.rootId == b.rootId);
    same(a.imageX, b.imageX); same(a.imageY, b.imageY);
}
void same(const Trim::Section& a, const Trim::Section& b) {
    CHECK(a.rawSpan == b.rawSpan); same(a.from, b.from); same(a.to, b.to); same(a.originalDomain, b.originalDomain);
}
void same(const LC_IntersectionDomain& a, const LC_IntersectionDomain& b) {
    CHECK(a.segmentA == b.segmentA); CHECK(a.segmentB == b.segmentB);
    same(a.parameterA, b.parameterA); same(a.parameterB, b.parameterB);
}
void same(const Trim::RootProvenance& a, const Trim::RootProvenance& b) {
    CHECK(a.id == b.id); same(a.target, b.target); same(a.isolation, b.isolation);
    same(a.proofDomain, b.proofDomain); CHECK(a.proof == b.proof); same(a.worldX, b.worldX); same(a.worldY, b.worldY);
}
void same(const Trim::Result::ConicFragment& a, const Trim::Result::ConicFragment& b) {
    same(a.data, b.data); same(a.from, b.from); same(a.to, b.to);
    CHECK(a.startRoot == b.startRoot); CHECK(a.endRoot == b.endRoot);
    CHECK(a.crossesStorageSeam == b.crossesStorageSeam);
}
void same(const Trim::Fragment& a, const Trim::Fragment& b) {
    same(a.data, b.data); sameValues(a.sourceSections, b.sourceSections); same(a.start, b.start); same(a.end, b.end);
}
void same(const Trim::RemovedInterval& a, const Trim::RemovedInterval& b) {
    same(a.from, b.from); same(a.to, b.to); CHECK(a.crossesStorageSeam == b.crossesStorageSeam);
}
void same(const LC_IntersectionWorkStats& a, const LC_IntersectionWorkStats& b) {
    CHECK(a.candidateBoxPairs == b.candidateBoxPairs); CHECK(a.refinementBoxPairs == b.refinementBoxPairs);
    CHECK(a.certificateBoxPairs == b.certificateBoxPairs); CHECK(a.totalBoxPairs == b.totalBoxPairs);
    CHECK(a.generatedLeaves == b.generatedLeaves); CHECK(a.generatedItems == b.generatedItems);
    CHECK(a.deepestPreparation == b.deepestPreparation); CHECK(a.deepestPairRefinement == b.deepestPairRefinement);
    CHECK(a.deepestOrderingRefinement == b.deepestOrderingRefinement); CHECK(a.deepestRootRefinement == b.deepestRootRefinement);
    CHECK(a.orderingComparisons == b.orderingComparisons); CHECK(a.validationSegmentVisits == b.validationSegmentVisits);
    CHECK(a.validationNextCalls == b.validationNextCalls);
}
void same(const Trim::Work& a, const Trim::Work& b) {
    CHECK(a.inputSpans == b.inputSpans); CHECK(a.inputRecords == b.inputRecords); CHECK(a.rootRecords == b.rootRecords);
    CHECK(a.kernelItems == b.kernelItems); CHECK(a.kernelComparisons == b.kernelComparisons);
    CHECK(a.outputSpans == b.outputSpans); CHECK(a.outputControls == b.outputControls); CHECK(a.outputKnots == b.outputKnots);
    CHECK(a.failureStage == b.failureStage);
    same(a.intersections, b.intersections);
}
void same(const Trim::Result& a, const Trim::Result& b) {
    CHECK(a.refusal == b.refusal); sameValues(a.fragments, b.fragments); sameValues(a.conicFragments, b.conicFragments);
    sameValues(a.roots, b.roots); CHECK(a.removed.has_value() == b.removed.has_value());
    if (a.removed && b.removed) same(*a.removed, *b.removed);
    CHECK(a.rootCount == b.rootCount); CHECK(a.fragmentCount == b.fragmentCount); same(a.work, b.work);
}
void same(const Reply::Reply& a, const Reply::Reply& b) {
    CHECK(a.token.requestId == b.token.requestId); CHECK(a.token.generation == b.token.generation);
    CHECK(a.token.sourceRevision == b.token.sourceRevision); CHECK(a.token.undoEpoch == b.token.undoEpoch);
    CHECK(a.operation == b.operation); CHECK(a.failure == b.failure); REQUIRE(a.result.index() == b.result.index());
    if (const auto* n = std::get_if<Reply::Native>(&a.result)) same(*n, std::get<Reply::Native>(b.result));
    if (const auto* t = std::get_if<Trim::Result>(&a.result)) same(*t, std::get<Trim::Result>(b.result));
}

RS_SplineData cache(std::vector<RS_Vector> points = {{-0.0, -0.0}, {10, 0}}, std::size_t degree = 1,
                    double from = 0, double step = 1) {
    RS_SplineData d;
    d.degree = degree; d.controlPoints = std::move(points); d.weights.assign(d.controlPoints.size(), 1);
    const auto spans = (d.controlPoints.size() - 1) / degree;
    for (std::size_t k = 0; k <= spans; ++k)
        for (std::size_t j = 0; j < (k == 0 || k == spans ? degree + 1 : degree); ++j)
            d.knotslist.push_back(from + step * double(k));
    return d;
}
LC_EllipseOffsetDefinition definition() {
    return {RS_EllipseData{{-0.0, 0}, {2, -0.0}, .5, .25, 2.75, true}, .25, false, true, .0001};
}
Req::Token token() { return {std::numeric_limits<qint64>::max(), 17, 23, 29}; }
Req::Request nativeRequest(bool validate = false) {
    if (validate) return {token(), Req::ValidateCache{cache(), definition(), .001, {}}};
    return {token(), Req::Generate{definition(), {}, {}}};
}
Reply::Native nativeValue(bool validate = false) {
    // Protocol value fixtures only. No certificate or editable native entity
    // is made by constructing or successfully decoding these values.
    Reply::Native n;
    n.refusal = Refusal::None; n.checkReason = Reason::None; n.changed = true;
    n.checkWork = {1, 13, 17, 2, 19};
    n.curve = Reply::Curve{cache(), definition(), .001, false, {{-0.0, 0}, {2, 3}}, {5, -0.0}};
    if (!validate) {
        n.engineRuns = 1; n.engineStatus = Status::Ok;
        n.attemptedOutputUsage = {1, 1, 32}; n.outputUsage = {1, 1, 33}; n.sampleUnits = 101;
    }
    return n;
}
Reply::Native ordinaryValue() {
    Reply::Native n;
    n.refusal = Refusal::NotCacheRepresentable; n.engineRuns = 1; n.engineStatus = Status::Ok;
    n.ordinaryStatus = Reply::OrdinaryStatus::Complete;
    n.ordinary = {Req::Segment{{-0.0, 0}, {1, -0.0}},
        cache({{1, 0}, {2, 1}, {3, 0}}, 1, -2.5, .125),
        cache({{3, 0}, {4, 1}, {5, 1}, {6, 0}}, 3, 7.25, .5)};
    n.ordinaryUsage = {4, 3, 65}; n.attemptedOutputUsage = n.ordinaryUsage; n.sampleUnits = 17;
    return n;
}
Reply::Reply reply(const Req::Request& r, Reply::Native n) {
    return {r.token, r.operation.index(), Reply::Failure::None, std::move(n)};
}
Reply::Reply reply(const Req::Request& r, Trim::Result t) {
    return {r.token, r.operation.index(), Reply::Failure::None, std::move(t)};
}
Reply::Reply roundtrip(const Req::Request& r, const Reply::Reply& before) {
    auto encoded = Reply::encode(before, r); REQUIRE(encoded);
    Wire::Error error;
    const auto frame = Wire::encode(*encoded, &error); REQUIRE(error == Wire::Error::None); REQUIRE_FALSE(frame.isEmpty());
    const auto wire = Wire::decode(frame.mid(4)); REQUIRE(wire);
    auto decoded = Reply::decode(wire.fields, r); REQUIRE(decoded);
    same(before, *decoded);
    auto again = Reply::encode(*decoded, r); REQUIRE(again); CHECK(*again == *encoded);
    return std::move(*decoded);
}
QCborArray patched(QCborArray a, std::initializer_list<qsizetype> path, const QCborValue& value) {
    const auto patch = [&](auto&& self, QCborArray& current, auto i) -> void {
        const auto at = *i++;
        if (i == path.end()) { current[at] = value; return; }
        auto child = current.at(at).toArray(); self(self, child, i); current[at] = child;
    };
    patch(patch, a, path.begin());
    return a;
}
Req::Cutter cutterValue(const RS_Entity& e) {
    if (const auto* p = dynamic_cast<const RS_Line*>(&e)) return Req::Segment{p->getStartpoint(), p->getEndpoint()};
    if (const auto* p = dynamic_cast<const RS_Arc*>(&e)) return p->getData();
    if (const auto* p = dynamic_cast<const RS_Circle*>(&e)) return p->getData();
    if (const auto* p = dynamic_cast<const RS_Ellipse*>(&e)) return p->getData();
    return dynamic_cast<const RS_Spline&>(e).getData();
}
std::pair<Req::Request, Trim::Result> trimLine() {
    RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    const auto data = cache(); const Trim::Pick pick{{1, .25}};
    Req::Request r{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
    auto t = Trim::prepare(data, cutter, pick);
    REQUIRE(t.refusal == Trim::Refusal::None);
    return {std::move(r), std::move(t)};
}
void trimRoundtrip(const RS_SplineData& data, const RS_Entity& cutter, const Trim::Pick& pick,
                   const Trim::Limits& limits = {}, Trim::Cancellation cancel = {}) {
    Req::Request r{token(), Req::TrimCache{data, cutterValue(cutter), pick, limits}};
    Trim::Work observed;
    const auto t = Trim::prepare(data, cutter, pick, limits, std::move(cancel), &observed);
    same(t.work, observed); roundtrip(r, reply(r, t));
}
void conicRoundtrip(const RS_SplineData& data, const RS_Entity& cutter, const Trim::Pick& pick,
                    const std::optional<Trim::Pick>& cachePick, const Trim::Limits& limits = {},
                    Trim::Cancellation cancel = {}) {
    Req::Request r{token(), Req::TrimConic{data, cutterValue(cutter), pick, cachePick, limits}};
    Trim::Work observed;
    const auto t = Trim::prepareConic(data, cutter, pick, cachePick, limits, std::move(cancel), &observed);
    same(t.work, observed); roundtrip(r, reply(r, t));
}
}

TEST_CASE("Worker native values retain every field without issuing native authority", tags) {
    for (bool validate : {false, true}) for (std::size_t degree : {1u, 3u}) {
        auto r = nativeRequest(validate); auto n = nativeValue(validate);
        if (degree == 3) n.curve->cache = cache({{-0.0, 0}, {1, 2}, {3, 2}, {4, 0}}, 3, -2.5, .125);
        n.curve->definition.basis.angleDegrees = -0.0;
        n.curve->definition.basis.startAngleDegrees = 123.25;
        n.curve->definition.basis.otherAngleDegrees = -17.5;
        n.curve->definition.basis.angularLength = 2.25;
        roundtrip(r, reply(r, n));
    }
    auto r = nativeRequest(); auto n = nativeValue();
    std::get<Req::Generate>(r.operation).throughPoint = RS_Vector{5, 0};
    n.throughWork = {0, 3, 5, 2, 0};
    roundtrip(r, reply(r, n));
}

TEST_CASE("Worker native refusals retain missing stages and failed attempted prefixes", tags) {
    auto r = nativeRequest();
    Reply::Native early; early.refusal = Refusal::TooSmall;
    roundtrip(r, reply(r, early));
    early.refusal = Refusal::InvalidInput; roundtrip(r, reply(r, early));
    for (qint64 status = qint64(Status::InvalidRequest); status <= qint64(Status::LimitExceeded); ++status) {
        Reply::Native n; n.refusal = Refusal::Engine; n.engineRuns = 1; n.engineStatus = Status(status);
        roundtrip(r, reply(r, n));
    }
    Reply::Native partial; partial.refusal = Refusal::Engine; partial.engineRuns = 1;
    partial.engineStatus = Status::LimitExceeded; partial.attemptedOutputUsage = {7, 2, 11};
    partial.attemptedDeepCountComplete = false; partial.sampleUnits = 23;
    roundtrip(r, reply(r, partial));
    partial.attemptedOutputUsage = {7, 0, 0}; partial.attemptedDeepCountComplete = true;
    partial.sampleUnits = LC_CurveOffset::kDefaultMaxSamples + 1; roundtrip(r, reply(r, partial));
    for (bool validate : {false, true}) for (qint64 reason = 1; reason <= qint64(Reason::LimitExceeded); ++reason) {
        auto request = nativeRequest(validate); auto n = nativeValue(validate);
        n.curve.reset(); n.changed = false; n.refusal = Refusal::CheckFailed; n.checkReason = Reason(reason);
        n.outputUsage = {}; roundtrip(request, reply(request, n));
    }
    for (auto refusal : {Refusal::NothingLeft, Refusal::SeveralPieces, Refusal::NotCacheRepresentable}) {
        Reply::Native n; n.refusal = refusal; n.engineRuns = 1; n.engineStatus = Status::Ok;
        n.attemptedOutputUsage = {3, 2, 11}; roundtrip(r, reply(r, n));
    }
    auto n = nativeValue(); n.curve.reset(); n.changed = false; n.refusal = Refusal::ThroughNotOnCache;
    n.throughWork = {0, 5, 7, 2, 0}; std::get<Req::Generate>(r.operation).throughPoint = RS_Vector{5, 7};
    roundtrip(r, reply(r, n));
    n.refusal = Refusal::NotCacheRepresentable; n.throughWork = {};
    roundtrip(r, reply(r, n));
    auto validate = nativeRequest(true); auto notDisplayable = nativeValue(true);
    notDisplayable.curve.reset(); notDisplayable.changed = false; notDisplayable.refusal = Refusal::NotCacheRepresentable;
    roundtrip(validate, reply(validate, notDisplayable));
}

TEST_CASE("Worker ordinary fallback retains exact raw values outside lowered C allowances", tags) {
    auto r = nativeRequest(); auto n = ordinaryValue();
    auto& limits = std::get<Req::Generate>(r.operation).limits;
    limits.checkLimits = {1, 1, 1, 1, 1};
    limits.outputBudget = {4, 3, 65};
    for (bool flags : {false, true}) {
        for (auto& item : n.ordinary) if (auto* spline = std::get_if<RS_SplineData>(&item)) {
            spline->m_closedFlag = flags; spline->m_periodicFlag = flags;
        }
        const auto decoded = roundtrip(r, reply(r, n));
        const auto wire = Reply::encode(decoded, r); REQUIRE(wire);
        CHECK(wire->at(0).toInteger() == 12);
        const auto body = wire->at(4).toArray(); REQUIRE(body.size() == 15);
        CHECK(body.at(12).toInteger() == qint64(Reply::OrdinaryStatus::Complete));
        REQUIRE(body.at(13).toArray().size() == 3);
        CHECK(body.at(13).toArray().at(0).toArray().at(0).toInteger() == 0);
        CHECK(body.at(13).toArray().at(1).toArray().at(0).toInteger() == 4);
    }
    for (auto refusal : {Refusal::SeveralPieces, Refusal::NotCacheRepresentable, Refusal::CheckFailed}) {
        n.refusal = refusal;
        n.checkReason = refusal == Refusal::CheckFailed ? std::optional<Reason>{Reason::LimitExceeded} : std::nullopt;
        roundtrip(r, reply(r, n));
    }
    n.ordinary.clear(); n.ordinaryUsage = {}; n.attemptedOutputUsage = {};
    n.refusal = Refusal::NothingLeft; n.checkReason.reset();
    roundtrip(r, reply(r, n));
    n.ordinaryStatus = Reply::OrdinaryStatus::None; roundtrip(r, reply(r, n));
    n = ordinaryValue(); n.ordinary.clear(); n.ordinaryStatus = Reply::OrdinaryStatus::Unsupported;
    roundtrip(r, reply(r, n)); // Exact producer usage survives without a supported prefix.

    auto owned = ordinaryValue(); const auto original = owned;
    auto encoded = Reply::encode(reply(r, owned), r); REQUIRE(encoded);
    auto decoded = Reply::decode(*encoded, r); REQUIRE(decoded);
    std::get<RS_SplineData>(owned.ordinary[1]).controlPoints[0].x = 99;
    owned.ordinary.clear(); *encoded = {};
    same(std::get<Reply::Native>(decoded->result), original);
}

TEST_CASE("Worker ordinary fallback status contradictions never cross native or Through stages", tags) {
    auto r = nativeRequest(); const auto good = ordinaryValue();
    const auto encoded = Reply::encode(reply(r, good), r); REQUIRE(encoded);
    const auto reject = [&](auto mutate) {
        auto n = good; mutate(n); CHECK_FALSE(Reply::encode(reply(r, n), r));
    };
    reject([](auto& n) { n.ordinaryStatus = Reply::OrdinaryStatus::None; });
    reject([](auto& n) { n.ordinaryStatus = Reply::OrdinaryStatus::Unsupported; });
    reject([](auto& n) { n.ordinaryStatus = static_cast<Reply::OrdinaryStatus>(3); });
    reject([](auto& n) { n.ordinary.clear(); n.ordinaryUsage = {}; });
    reject([](auto& n) { n.refusal = Refusal::NothingLeft; });
    reject([](auto& n) { n.changed = true; });
    reject([](auto& n) { n.curve = nativeValue().curve; });
    reject([](auto& n) { n.engineStatus = Status::LimitExceeded; n.refusal = Refusal::Engine; });
    reject([](auto& n) { n.engineStatus.reset(); n.engineRuns = 0; });
    reject([](auto& n) { n.engineRuns = 2; });
    reject([](auto& n) { --n.ordinaryUsage.cubicPieces; });
    reject([](auto& n) { --n.ordinaryUsage.outputEntities; });
    reject([](auto& n) { n.ordinaryUsage.deepEntities = 2; });
    for (auto status : {Reply::OrdinaryStatus::Complete, Reply::OrdinaryStatus::Unsupported}) {
        auto n = good; n.ordinaryStatus = status;
        if (status == Reply::OrdinaryStatus::Unsupported) n.ordinary.clear();
        for (qint64 raw = 0; raw <= qint64(Refusal::ThroughNotOnCache); ++raw) {
            auto value = n; value.refusal = Refusal(raw);
            const bool allowed = value.refusal == Refusal::SeveralPieces || value.refusal == Refusal::NotCacheRepresentable ||
                value.refusal == Refusal::CheckFailed || (status == Reply::OrdinaryStatus::Unsupported && value.refusal == Refusal::NothingLeft);
            value.checkReason = value.refusal == Refusal::CheckFailed ? std::optional<Reason>{Reason::Layout} : std::nullopt;
            CHECK(bool(Reply::encode(reply(r, value), r)) == allowed);
        }
        auto success = nativeValue(); success.ordinaryStatus = status; success.ordinaryUsage = n.ordinaryUsage;
        success.ordinary = n.ordinary; CHECK_FALSE(Reply::encode(reply(r, success), r));
        auto validation = nativeRequest(true); auto refused = nativeValue(true);
        refused.curve.reset(); refused.changed = false; refused.refusal = Refusal::NotCacheRepresentable;
        refused.ordinaryStatus = status; refused.ordinary = n.ordinary; refused.ordinaryUsage = n.ordinaryUsage;
        CHECK_FALSE(Reply::encode(reply(validation, refused), validation));
        Req::Request through{token(), Req::CheckThrough{cache(), definition(), .001, {5, 0}, {}}};
        refused = {}; refused.refusal = Refusal::ThroughNotOnCache;
        refused.ordinaryStatus = status; refused.ordinary = n.ordinary; refused.ordinaryUsage = n.ordinaryUsage;
        CHECK_FALSE(Reply::encode(reply(through, refused), through));
        auto generatedThrough = nativeValue(); generatedThrough.curve.reset(); generatedThrough.changed = false;
        generatedThrough.refusal = Refusal::ThroughNotOnCache; generatedThrough.ordinaryStatus = status;
        generatedThrough.ordinary = n.ordinary; generatedThrough.ordinaryUsage = n.ordinaryUsage;
        auto request = r; std::get<Req::Generate>(request.operation).throughPoint = RS_Vector{50, 50};
        CHECK_FALSE(Reply::encode(reply(request, generatedThrough), request));
    }
    auto none = good; none.ordinaryStatus = Reply::OrdinaryStatus::None; none.ordinary.clear();
    CHECK_FALSE(Reply::encode(reply(r, none), r));
    none.ordinaryUsage = {}; roundtrip(r, reply(r, none));
    auto empty = none; empty.ordinaryStatus = Reply::OrdinaryStatus::Complete; empty.refusal = Refusal::NothingLeft;
    empty.ordinaryUsage.deepEntities = 1; CHECK_FALSE(Reply::encode(reply(r, empty), r));
    for (const QCborValue& bad : std::vector<QCborValue>{-1, 0, 2, 3, 1.0, true, QCborValue(nullptr), QCborArray{}})
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 12}, bad), r));
    for (const auto& bad : {
            patched(*encoded, {4, 13}, QCborArray{}), patched(*encoded, {4, 14, 0}, 3),
            patched(*encoded, {4, 14, 1}, 2), patched(*encoded, {4, 14, 2}, -1),
            patched(*encoded, {4, 14, 2}, 65.0), patched(*encoded, {4, 1}, qint64(Status::FitFailed)),
            patched(*encoded, {4, 5}, 0), patched(*encoded, {4, 6}, true)})
        CHECK_FALSE(Reply::decode(bad, r));
    auto oldBody = encoded->at(4).toArray();
    for (int i = 0; i < 3; ++i) oldBody.removeLast();
    CHECK_FALSE(Reply::decode(patched(*encoded, {4}, oldBody), r));
}

TEST_CASE("Worker ordinary fallback rejects nonraw spline shapes scalars and unsupported types", tags) {
    const auto r = nativeRequest(); const auto good = ordinaryValue();
    const auto encoded = Reply::encode(reply(r, good), r); REQUIRE(encoded);
    const auto reject = [&](auto mutate) {
        auto n = good; mutate(std::get<RS_SplineData>(n.ordinary[1]));
        CHECK_FALSE(Reply::encode(reply(r, n), r));
    };
    reject([](auto& d) { d.degree = 2; }); reject([](auto& d) { d.type = RS_SplineData::SplineType::Standard; });
    reject([](auto& d) { d.savedOpenType = RS_SplineData::SplineType::WrappedClosed; });
    reject([](auto& d) { d.fitPoints.push_back({0, 0}); }); reject([](auto& d) { d.savedOpenKnots.push_back(0); });
    reject([](auto& d) { d.weights[0] = 2; }); reject([](auto& d) { d.weights.pop_back(); });
    reject([](auto& d) { d.controlPoints[0].z = 1; }); reject([](auto& d) { d.controlPoints[0].valid = false; });
    reject([](auto& d) { d.knotslist[1] += .01; }); reject([](auto& d) { d.knotslist.pop_back(); });
    reject([](auto& d) { d.knotslist.back() = INFINITY; });
    for (const Req::Cutter& unsupported : std::vector<Req::Cutter>{RS_ArcData{{0, 0}, 1, 0, 1, false},
            RS_CircleData{{0, 0}, 1}, RS_EllipseData{{0, 0}, {2, 0}, .5}}) {
        auto n = good; n.ordinary[1] = unsupported; CHECK_FALSE(Reply::encode(reply(r, n), r));
        const auto raw = Req::Values::encodeCutter(unsupported); REQUIRE(raw);
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 13, 1}, *raw), r));
    }
    for (const auto& bad : {
            patched(*encoded, {4, 13, 0, 0}, 1), patched(*encoded, {4, 13, 0, 0}, 0.0),
            patched(*encoded, {4, 13, 0, 1, 0, 0}, 0), patched(*encoded, {4, 13, 0, 1, 0, 2}, 1.0),
            patched(*encoded, {4, 13, 0, 1, 0, 3}, false), patched(*encoded, {4, 13, 0, 1}, QCborArray{}),
            patched(*encoded, {4, 13, 1, 1, 4}, 2), patched(*encoded, {4, 13, 1, 1, 5}, 0),
            patched(*encoded, {4, 13, 1, 1, 6}, 2), patched(*encoded, {4, 13, 1, 1, 2, 0}, 2.0),
            patched(*encoded, {4, 13, 1, 1, 1, 1}, -2.0),
            patched(*encoded, {4, 13, 1, 1, 3}, QCborArray{QCborArray{0.0, 0.0, 0.0, true}}),
            patched(*encoded, {4, 13, 1, 1, 7}, QCborArray{0.0}),
            patched(*encoded, {4, 13, 1, 1, 8}, 1), patched(*encoded, {4, 13, 1, 1, 9}, 0)})
        CHECK_FALSE(Reply::decode(bad, r));
    auto record = encoded->at(4).toArray().at(13).toArray().at(0).toArray(); record.append(0);
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 13, 0}, record), r));
    record = encoded->at(4).toArray().at(13).toArray().at(1).toArray().at(1).toArray(); record.append(0);
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 13, 1, 1}, record), r));
}

TEST_CASE("Worker ordinary fallback aggregates spans entities and producer usage before allocation", tags) {
    auto r = nativeRequest(); auto n = ordinaryValue();
    auto& limits = std::get<Req::Generate>(r.operation).limits;
    limits.checkLimits = {1, 1, 1, 1, 1}; limits.outputBudget = {4, 3, 65};
    const auto encoded = Reply::encode(reply(r, n), r); REQUIRE(encoded);
    roundtrip(r, reply(r, n));
    for (int field = 0; field < 3; ++field) {
        auto request = r; auto& cap = std::get<Req::Generate>(request.operation).limits.outputBudget;
        if (field == 0) --cap.maxCubicPieces;
        if (field == 1) --cap.maxOutputEntities;
        if (field == 2) --cap.maxDeepEntities;
        auto value = n; value.attemptedOutputUsage = {};
        CHECK_FALSE(Reply::encode(reply(request, value), request));
        auto raw = patched(*encoded, {4, 8}, QCborArray{0, 0, 0});
        CHECK_FALSE(Reply::decode(raw, request));
    }
    auto tooManySpans = n; std::get<RS_SplineData>(tooManySpans.ordinary[1]) = cache({{0, 0}, {1, 0}, {2, 0}, {3, 0}});
    CHECK_FALSE(Reply::encode(reply(r, tooManySpans), r));
    const auto raw = Req::Values::encodeCache(std::get<RS_SplineData>(tooManySpans.ordinary[1])); REQUIRE(raw);
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 13, 1, 1}, *raw), r));
    auto seam = r; std::get<Req::Generate>(seam.operation).limits.outputBudget.maxCubicPieces = 5;
    roundtrip(seam, reply(seam, tooManySpans)); // Stored seam subdivision is not another producer evaluation.
    n.ordinary.clear(); n.ordinaryStatus = Reply::OrdinaryStatus::Unsupported;
    roundtrip(r, reply(r, n));
    ++n.ordinaryUsage.deepEntities; CHECK_FALSE(Reply::encode(reply(r, n), r));
    n = ordinaryValue();
    for (bool lines : {false, true}) {
        auto request = nativeRequest(); std::get<Req::Generate>(request.operation).limits.checkLimits = {1, 1, 1, 1, 1};
        n.ordinary.assign(4096, lines ? Req::Cutter{Req::Segment{{0, 0}, {1, 0}}} :
            Req::Cutter{cache({{0, 0}, {1, 1}, {2, 1}, {3, 0}}, 3)});
        n.ordinaryUsage = {4096, 4096, lines ? 4096u : 32u * 4096u};
        n.attemptedOutputUsage = n.ordinaryUsage;
        roundtrip(request, reply(request, n));
        const auto wire = Reply::encode(reply(request, n), request); REQUIRE(wire);
        n.ordinary.push_back(n.ordinary.back()); CHECK_FALSE(Reply::encode(reply(request, n), request));
        auto over = wire->at(4).toArray().at(13).toArray(); over.append(over.at(0));
        CHECK_FALSE(Reply::decode(patched(*wire, {4, 13}, over), request));
    }
}

TEST_CASE("Worker fatal replies have unknown work and a null payload only", tags) {
    auto [trimRequest, result] = trimLine();
    std::vector<Req::Request> requests{nativeRequest(), nativeRequest(true), trimRequest};
    requests.push_back({token(), Req::TrimConic{cache(), RS_CircleData{{0, 0}, 2}, {{0, 2}}, {}, {}}});
    requests.push_back({token(), Req::CheckThrough{cache(), definition(), .001, {5, 0}, {}}});
    for (const auto& r : requests) for (auto failure : {Reply::Failure::AllocationFailure, Reply::Failure::InternalFailure}) {
        Reply::Reply d{r.token, r.operation.index(), failure, std::monostate{}};
        roundtrip(r, d); auto encoded = Reply::encode(d, r); REQUIRE(encoded); CHECK(encoded->at(4).isNull());
        CHECK_FALSE(Reply::decode(patched(*encoded, {4}, QCborArray{}), r));
        CHECK_FALSE(Reply::decode(patched(*encoded, {4}, qint64(0)), r));
        d.result = nativeValue(); CHECK_FALSE(Reply::encode(d, r));
        d.result = result; CHECK_FALSE(Reply::encode(d, r));
        d.result = std::monostate{}; d.failure = Reply::Failure::None; CHECK_FALSE(Reply::encode(d, r));
    }
}

TEST_CASE("Worker replies match all four token fields and the exact request operation", tags) {
    const auto r = nativeRequest(); const auto d = reply(r, nativeValue());
    const auto encoded = Reply::encode(d, r); REQUIRE(encoded);
    for (qsizetype i = 0; i < 4; ++i) {
        CHECK_FALSE(Reply::decode(patched(*encoded, {1, i}, qint64(1)), r));
        auto other = d;
        if (i == 0) other.token.requestId = 1;
        if (i == 1) other.token.generation = 1;
        if (i == 2) other.token.sourceRevision = 1;
        if (i == 3) other.token.undoEpoch = 1;
        CHECK_FALSE(Reply::encode(other, r));
    }
    for (qint64 i : {-1, 1, 2, 3, 4}) CHECK_FALSE(Reply::decode(patched(*encoded, {2}, i), r));
    for (qint64 i : {-1, 0, 1, 2, 3}) CHECK_FALSE(Reply::decode(patched(*encoded, {0}, i), r));
    for (qint64 i : {-1, 3, 99}) CHECK_FALSE(Reply::decode(patched(*encoded, {3}, i), r));
    auto other = d; other.operation = 1; CHECK_FALSE(Reply::encode(other, r));
    other = d; other.operation = std::numeric_limits<std::size_t>::max(); CHECK_FALSE(Reply::encode(other, r));
    other = d; other.failure = static_cast<Reply::Failure>(99); CHECK_FALSE(Reply::encode(other, r));
    other = d; other.result = Trim::Result{}; CHECK_FALSE(Reply::encode(other, r));
    auto zeroRequest = r; zeroRequest.token.requestId = 0; other = d; other.token = zeroRequest.token;
    CHECK_FALSE(Reply::encode(other, zeroRequest));
}

TEST_CASE("Worker native status contradictions never fabricate absent stages", tags) {
    const auto r = nativeRequest(); const auto d = reply(r, nativeValue());
    const auto encoded = Reply::encode(d, r); REQUIRE(encoded);
    for (const auto& bad : {
            patched(*encoded, {4, 0}, qint64(Refusal::CheckFailed)),
            patched(*encoded, {4, 1}, QCborValue(nullptr)),
            patched(*encoded, {4, 1}, qint64(Status::FitFailed)),
            patched(*encoded, {4, 2}, QCborValue(nullptr)),
            patched(*encoded, {4, 2}, qint64(Reason::Layout)),
            patched(*encoded, {4, 5}, qint64(0)), patched(*encoded, {4, 5}, qint64(2)),
            patched(*encoded, {4, 6}, false), patched(*encoded, {4, 7}, QCborValue(nullptr)),
            patched(*encoded, {4, 9}, false)}) CHECK_FALSE(Reply::decode(bad, r));
    for (auto refusal : {Refusal::Undefined, Refusal::Inconsistent, Refusal::ThroughNotOnCache}) {
        auto n = nativeValue(); n.curve.reset(); n.changed = false; n.refusal = refusal;
        CHECK_FALSE(Reply::encode(reply(r, n), r));
    }
    auto validate = nativeRequest(true); auto n = nativeValue(true);
    n.engineRuns = 1; CHECK_FALSE(Reply::encode(reply(validate, n), validate));
    n = nativeValue(true); n.engineStatus = Status::Ok; CHECK_FALSE(Reply::encode(reply(validate, n), validate));
    n = nativeValue(true); n.sampleUnits = 1; CHECK_FALSE(Reply::encode(reply(validate, n), validate));
    n = nativeValue(true); n.attemptedDeepCountComplete = false; CHECK_FALSE(Reply::encode(reply(validate, n), validate));
    Reply::Native missing; missing.checkWork.vertices = 1; CHECK_FALSE(Reply::encode(reply(r, missing), r));
}

TEST_CASE("Worker native work adds vertices and pairs but independently caps query depth", tags) {
    auto r = nativeRequest(); auto& op = std::get<Req::Generate>(r.operation);
    op.throughPoint = RS_Vector{5, 0}; op.limits.checkLimits = {1, 20, 30, 3, 40};
    auto n = nativeValue(); n.checkWork = {1, 7, 11, 3, 40}; n.throughWork = {0, 13, 19, 3, 0};
    roundtrip(r, reply(r, n)); // depth is max(3,3), not 3+3
    const auto check = [&](auto change) {
        auto value = n; change(value); CHECK_FALSE(Reply::encode(reply(r, value), r));
    };
    check([](auto& x) { ++x.checkWork.cacheSpans; }); check([](auto& x) { ++x.checkWork.orderingComparisons; });
    check([](auto& x) { ++x.throughWork.vertices; }); check([](auto& x) { ++x.throughWork.distancePairs; });
    check([](auto& x) { ++x.checkWork.deepest; }); check([](auto& x) { ++x.throughWork.deepest; });
    check([](auto& x) { x.throughWork.cacheSpans = 1; }); check([](auto& x) { x.throughWork.orderingComparisons = 1; });
    check([](auto& x) { x.throughWork.vertices = std::numeric_limits<std::size_t>::max(); });
    check([](auto& x) { x.checkWork.distancePairs = std::numeric_limits<std::size_t>::max(); });
    op.limits.checkLimits.maxVertices = std::numeric_limits<std::size_t>::max();
    n.checkWork.vertices = LC_OffsetCheckLimits{}.maxVertices; n.throughWork.vertices = 1;
    CHECK_FALSE(Reply::encode(reply(r, n), r));
}

TEST_CASE("Worker CheckThrough receipts contain only bounded membership work and no authority", tags) {
    Req::Request r{token(), Req::CheckThrough{cache(), definition(), .001, {5, 0}, {2, 11, 13, 3, 17}}};
    Reply::Native n;
    n.refusal = Refusal::None; n.throughWork = {2, 11, 13, 3, 17};
    roundtrip(r, reply(r, n));
    n.refusal = Refusal::ThroughNotOnCache; roundtrip(r, reply(r, n));
    const auto encoded = Reply::encode(reply(r, n), r); REQUIRE(encoded);
    CHECK(encoded->at(0).toInteger() == 12); CHECK(encoded->at(2).toInteger() == 4);
    REQUIRE(encoded->at(4).toArray().size() == 15);
    CHECK_FALSE(Reply::decode(patched(*encoded, {0}, 1), r));
    CHECK_FALSE(Reply::decode(patched(*encoded, {2}, 5), r));
    for (qint64 raw = 0; raw <= qint64(Refusal::ThroughNotOnCache); ++raw) {
        auto value = n; value.refusal = Refusal(raw);
        const bool allowed = value.refusal == Refusal::None || value.refusal == Refusal::ThroughNotOnCache;
        CHECK(bool(Reply::encode(reply(r, value), r)) == allowed);
        CHECK(bool(Reply::decode(patched(*encoded, {4, 0}, raw), r)) == allowed);
    }
    Reply::Native invalid; invalid.refusal = Refusal::InvalidInput;
    roundtrip(r, reply(r, invalid));
    invalid.throughWork.cacheSpans = 1; CHECK_FALSE(Reply::encode(reply(r, invalid), r));
    const auto reject = [&](auto mutate) {
        auto value = n; mutate(value); CHECK_FALSE(Reply::encode(reply(r, value), r));
    };
    reject([](auto& v) { v.engineRuns = 1; }); reject([](auto& v) { v.engineStatus = Status::Ok; });
    reject([](auto& v) { v.checkReason = Reason::None; }); reject([](auto& v) { v.checkWork.vertices = 1; });
    reject([](auto& v) { v.changed = true; }); reject([](auto& v) { v.curve = nativeValue().curve; });
    reject([](auto& v) { v.attemptedOutputUsage.cubicPieces = 1; });
    reject([](auto& v) { v.attemptedDeepCountComplete = false; });
    reject([](auto& v) { v.outputUsage.outputEntities = 1; }); reject([](auto& v) { v.sampleUnits = 1; });
    reject([](auto& v) { ++v.throughWork.cacheSpans; }); reject([](auto& v) { ++v.throughWork.vertices; });
    reject([](auto& v) { ++v.throughWork.distancePairs; }); reject([](auto& v) { ++v.throughWork.deepest; });
    reject([](auto& v) { ++v.throughWork.orderingComparisons; });
    reject([](auto& v) { v.throughWork.vertices = std::numeric_limits<std::size_t>::max(); });
    const std::array<qint64, 5> caps{2, 11, 13, 3, 17};
    for (qsizetype field = 0; field < 5; ++field) {
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 4, field}, caps[std::size_t(field)] + 1), r));
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 3, field}, 1), r));
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 4, field}, -1), r));
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 4, field}, 0.0), r));
    }
    const auto generated = Reply::encode(reply(nativeRequest(), nativeValue()), nativeRequest()); REQUIRE(generated);
    for (const auto& bad : {
            patched(*encoded, {4, 1}, qint64(Status::Ok)), patched(*encoded, {4, 2}, qint64(Reason::None)),
            patched(*encoded, {4, 5}, 1), patched(*encoded, {4, 6}, true),
            patched(*encoded, {4, 7}, generated->at(4).toArray().at(7)),
            patched(*encoded, {4, 8, 0}, 1), patched(*encoded, {4, 9}, false),
            patched(*encoded, {4, 10, 0}, 1), patched(*encoded, {4, 11}, 1)})
        CHECK_FALSE(Reply::decode(bad, r));
    auto body = encoded->at(4).toArray(); body.removeLast();
    CHECK_FALSE(Reply::decode(patched(*encoded, {4}, body), r));
    body = encoded->at(4).toArray(); body.append(nullptr);
    CHECK_FALSE(Reply::decode(patched(*encoded, {4}, body), r));
    CHECK_FALSE(Reply::encode(reply(r, Trim::Result{}), r));

    auto& limits = std::get<Req::CheckThrough>(r.operation).limits;
    limits = {}; limits.maxVertices = std::numeric_limits<std::size_t>::max();
    n.throughWork = {0, LC_OffsetCheckLimits{}.maxVertices, 0, 0, 0}; roundtrip(r, reply(r, n));
    ++n.throughWork.vertices; CHECK_FALSE(Reply::encode(reply(r, n), r));
}

TEST_CASE("Worker native array and producer usage ceilings admit exact boundaries", tags) {
    auto r = nativeRequest(); auto n = nativeValue();
    std::vector<RS_Vector> points;
    for (std::size_t i = 0; i <= 3 * 4096; ++i) points.emplace_back(double(i), 0);
    n.curve->cache = cache(std::move(points), 3); n.curve->grips.assign(256, RS_Vector{2, 3});
    n.checkWork.cacheSpans = 4096; roundtrip(r, reply(r, n));
    n.curve->grips.push_back({2, 3}); CHECK_FALSE(Reply::encode(reply(r, n), r)); n.curve->grips.pop_back();
    auto badCache = n; std::vector<RS_Vector> over;
    for (std::size_t i = 0; i <= 3 * 4097; ++i) over.emplace_back(double(i), 0);
    badCache.curve->cache = cache(std::move(over), 3);
    CHECK_FALSE(Reply::encode(reply(r, badCache), r));
    for (std::size_t field = 0; field < 3; ++field) {
        auto limited = nativeRequest(); auto& budget = std::get<Req::Generate>(limited.operation).limits.outputBudget;
        budget = {3, 2, 35}; auto value = nativeValue(); value.attemptedOutputUsage = {3, 2, 35}; value.outputUsage = {3, 1, 35};
        roundtrip(limited, reply(limited, value));
        if (field == 0) ++value.attemptedOutputUsage.cubicPieces;
        if (field == 1) ++value.attemptedOutputUsage.outputEntities;
        if (field == 2) ++value.attemptedOutputUsage.deepEntities;
        CHECK_FALSE(Reply::encode(reply(limited, value), limited));
    }
    LC_OffsetRunLimits limits;
    limits.maxSamples = 3;
    const LC_OffsetSourceDefinition source{LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {10, 0}}}, .5, 1e-4, false};
    const auto checkSamples = [](const Req::Request& limited, Refusal refusal) {
        CAPTURE(limited.operation.index());
        Reply::Native failed;
        failed.refusal = refusal;
        failed.engineRuns = 1;
        failed.engineStatus = Status::LimitExceeded;
        failed.sampleUnits = 4;
        roundtrip(limited, reply(limited, failed));
        failed.sampleUnits = 5;
        CHECK_FALSE(Reply::encode(reply(limited, failed), limited));
        failed.sampleUnits = 4;
        failed.engineStatus = Status::FitFailed;
        CHECK_FALSE(Reply::encode(reply(limited, failed), limited));
    };
    checkSamples({token(), Req::Generate{definition(), limits, {}}}, Refusal::Engine);
    checkSamples({token(), Req::GenerateSource{source, limits}}, Refusal::Engine);
    checkSamples({token(), Req::ValidateSourceCache{cache(), source, limits}}, Refusal::NotCacheRepresentable);
}

TEST_CASE("Worker native cache syntax is strict and does not repair latent fields", tags) {
    const auto r = nativeRequest(); const auto good = nativeValue();
    const auto check = [&](auto change) { auto n = good; change(*n.curve); CHECK_FALSE(Reply::encode(reply(r, n), r)); };
    check([](auto& c) { c.cache.degree = 2; }); check([](auto& c) { c.cache.degree = std::numeric_limits<std::size_t>::max(); });
    check([](auto& c) { c.cache.type = RS_SplineData::SplineType::Standard; });
    check([](auto& c) { c.cache.savedOpenType = RS_SplineData::SplineType::WrappedClosed; });
    check([](auto& c) { c.cache.fitPoints = {{1, 2}}; }); check([](auto& c) { c.cache.savedOpenKnots = {0}; });
    check([](auto& c) { c.cache.weights[0] = 2; }); check([](auto& c) { c.cache.weights.pop_back(); });
    check([](auto& c) { c.cache.knotslist[1] = .5; }); check([](auto& c) { c.cache.controlPoints[0].valid = false; });
    check([](auto& c) { c.cache.controlPoints[0].z = 1; }); check([](auto& c) { c.grips[0].valid = false; });
    check([](auto& c) { c.midpoint.valid = false; }); check([](auto& c) { c.worldTolerance = 0; });
    check([](auto& c) { c.definition.basis.ratio = 2; }); check([](auto& c) { c.definition.distance = 0; });
    check([](auto& c) { c.definition.basis.angle1 = -.25; }); check([](auto& c) { c.definition.relTolerance = 0; });
    for (double bad : std::array<double, 3>{INFINITY, -INFINITY, std::numeric_limits<double>::quiet_NaN()}) {
        check([&](auto& c) { c.midpoint.x = bad; }); check([&](auto& c) { c.cache.controlPoints[0].x = bad; });
        check([&](auto& c) { c.definition.basis.angularLength = bad; }); check([&](auto& c) { c.worldTolerance = bad; });
    }
}

TEST_CASE("Worker Trim preserves roots at knots of disconnected cutters", tags) {
    const auto data = cache({{-1, 0}, {3, 0}});
    const Trim::Pick pick{{2, 0}};
    auto cutting = cache({{0, -1}, {1, 0}, {2, 1}, {4, 2}, {4, 3}});
    for (bool reverse : {false, true}) {
        CAPTURE(reverse);
        if (reverse) std::reverse(cutting.controlPoints.begin(), cutting.controlPoints.end());
        const double split = reverse ? 1 : 2;
        cutting.knotslist = {0, 0, 1, split, 2, 3, 3};
        RS_Spline cutter{nullptr, cutting};
        const auto t = Trim::prepare(data, cutter, pick);
        REQUIRE(t.refusal == Trim::Refusal::None);
        REQUIRE(t.roots.size() == 1);
        const auto& u = t.roots.front().isolation.parameterB;
        CHECK(u.lo() == (reverse ? 2 : 1));
        CHECK(u.lo() == u.hi());
        trimRoundtrip(data, cutter, pick);
    }
}

TEST_CASE("Worker Trim prepare preserves polynomial sections endpoints roots removed intervals and work", tags) {
    for (bool reverse : {false, true}) for (std::size_t degree : {1u, 3u}) {
        auto data = degree == 1 ? cache() : cache({{0, 0}, {2, 1}, {4, 1}, {6, 0}}, 3, -1e200, 2e200);
        if (reverse) std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        RS_Line line{nullptr, {3, -2}, {3, 2}}; trimRoundtrip(data, line, {{1.5, .5625}});
    }
    for (bool reverse : {false, true}) for (bool cutterReverse : {false, true}) {
        auto data = cache(); if (reverse) std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        auto cutting = cache({{3, -2}, {3, 2}, {7, 2}, {7, -2}});
        if (cutterReverse) std::reverse(cutting.controlPoints.begin(), cutting.controlPoints.end());
        RS_Spline cutter{nullptr, cutting};
        const Trim::Pick pick{{5, .5}}; const auto t = Trim::prepare(data, cutter, pick);
        REQUIRE(t.refusal == Trim::Refusal::None); REQUIRE(t.fragments.size() == 2);
        trimRoundtrip(data, cutter, pick);
    }
    for (bool reverse : {false, true}) for (double side : {-1., 1.}) {
        auto data = cache({{-2, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}});
        if (reverse) std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        RS_Line line{nullptr, {0, -3}, {0, 3}}; trimRoundtrip(data, line, {{2 * side, 0}});
        RS_Circle circle{nullptr, {{0, 0}, 2.25}}; trimRoundtrip(data, circle, {{2, 0}});
    }
    auto [request, trim] = trimLine();
    REQUIRE_FALSE(trim.roots.empty());
    trim.roots.front().proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
    const auto transported = roundtrip(request, reply(request, trim));
    const auto* received = std::get_if<Trim::Result>(&transported.result);
    REQUIRE(received);
    CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
}

TEST_CASE("Worker Trim revalidates monotone proof categories and both root intervals", tags) {
    auto [request, result] = trimLine();
    REQUIRE_FALSE(result.roots.empty());
    result.roots.front().proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
    const auto encoded = Reply::encode(reply(request, result), request);
    REQUIRE(encoded);
    const auto broadSource = patched(*encoded, {4, 3, 0, 2, 2}, QCborArray{0., 1.});
    const auto wrongSource = patched(*encoded, {4, 3, 0, 2, 2}, QCborArray{.8, .9});
    const auto outsideLine = patched(*encoded, {4, 3, 0, 2, 3}, QCborArray{-.1, .1});
    const auto wrongLine = patched(*encoded, {4, 3, 0, 2, 3}, QCborArray{.8, .9});
    CHECK_FALSE(Reply::decode(broadSource, request));
    CHECK_FALSE(Reply::decode(wrongSource, request));
    CHECK_FALSE(Reply::decode(outsideLine, request));
    CHECK_FALSE(Reply::decode(wrongLine, request));
    auto shiftedCutter = request;
    std::get<Req::TrimCache>(shiftedCutter.operation).cutter = Req::Segment{{4.5, -2}, {4.5, 2}};
    CHECK_FALSE(Reply::encode(reply(shiftedCutter, result), shiftedCutter));
    auto weightedSource = request;
    std::get<Req::TrimCache>(weightedSource.operation).cache.weights[0] = 2;
    CHECK_FALSE(Reply::encode(reply(weightedSource, result), weightedSource));

    const auto data = cache({{-3, .5}, {3, .5}});
    RS_Circle circle{nullptr, {{0, 0}, 2}};
    Req::Request conicRequest{token(), Req::TrimConic{data, cutterValue(circle), {{0, 2}}, {}, {}}};
    auto conicResult = Trim::prepareConic(data, circle, {{0, 2}});
    REQUIRE(conicResult.refusal == Trim::Refusal::None);
    REQUIRE_FALSE(conicResult.roots.empty());
    conicResult.roots.front().proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
    CHECK_FALSE(Reply::encode(reply(conicRequest, conicResult), conicRequest));
}

TEST_CASE("Worker Trim refuses monotone proofs when source span layout is invalid", tags) {
    auto [request, result] = trimLine();
    REQUIRE_FALSE(result.roots.empty());
    result.roots.front().proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
    const auto validPayload = Reply::encode(reply(request, result), request);
    REQUIRE(validPayload);

    for (const int malformed : {0, 1}) {
        auto badRequest = request;
        auto& data = std::get<Req::TrimCache>(badRequest.operation).cache;
        if (malformed == 0) data.knotslist[2] = -1;
        else data.degree = 2;
        CAPTURE(malformed);
        CHECK(Req::admitted(badRequest));
        CHECK_FALSE(Reply::encode(reply(badRequest, result), badRequest));
        CHECK_FALSE(Reply::decode(*validPayload, badRequest));
    }
}

TEST_CASE("Worker Trim revalidates monotone roots after a discontinuous cubic knot join", tags) {
    RS_SplineData data;
    data.degree = 3;
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.savedOpenType = data.type;
    data.controlPoints = {{-20, -.75}, {-18, -.75}, {-16, -.75}, {-14, -.75},
                          {-2, 0}, {-1, 0}, {1, 0}, {2, 0},
                          {1, .5}, {-1, .5}, {-2, .5}};
    data.weights.assign(data.controlPoints.size(), 1.0);

    RS_Line cutter{nullptr, {0, -1}, {0, 1}};
    const Trim::Pick pick{{-1.5, 0}};
    const std::array<std::array<double, 4>, 2> knotDomains{{{{0, 1, 2, 3}}, {{0, .25, 3, 7}}}};
    for (const auto& domain : knotDomains) {
        CAPTURE(domain[1]);
        data.knotslist.clear();
        for (std::size_t i = 0; i < domain.size(); ++i)
            for (unsigned multiplicity = 0; multiplicity < (i == 2 ? 3u : 4u); ++multiplicity)
                data.knotslist.push_back(domain[i]);

        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount);
        REQUIRE(prepared.refusal == Trim::Refusal::None);
        REQUIRE(prepared.roots.size() == 2);
        for (std::size_t i = 0; i < prepared.roots.size(); ++i) {
            CHECK(prepared.roots[i].proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
            CHECK(prepared.roots[i].target.rawSpan == i + 1);
        }

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), {pick}, {}}};
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* received = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(received);
        REQUIRE(received->roots.size() == 2);
        for (std::size_t i = 0; i < received->roots.size(); ++i) {
            CHECK(received->roots[i].proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
            CHECK(received->roots[i].target.rawSpan == i + 1);
        }
    }
}

TEST_CASE("Worker Trim handles supported and unsupported repeated cubic knots", tags) {
    struct Layout { std::vector<double> knots; std::size_t rawSpan; bool supported; };
    const std::array<Layout, 3> layouts{{
        {{0, 0, 0, 0, .25, 3, 7, 9, 9, 9, 9}, 0, false},
        {{0, 0, 0, 0, .25, .25, 7, 9, 9, 9, 9}, 0, false},
        {{0, 0, 0, 0, 3, 3, 3, 9, 9, 9, 9}, 1, true}}};
    RS_Line cutter{nullptr, {4.5, -1}, {4.5, 1}};

    for (const auto& layout : layouts) {
        auto data = cache({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}}, 3);
        data.knotslist = layout.knots;
        const Trim::Pick pick{{5.5, 0}};
        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(layout.rawSpan, layout.supported, prepared.refusal, prepared.rootCount);

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
        if (!layout.supported) {
            CHECK(prepared.refusal == Trim::Refusal::UnsupportedLayout);
            CHECK(prepared.roots.empty()); CHECK(prepared.fragments.empty());
            const auto refused = Reply::encode(reply(request, prepared), request);
            REQUIRE(refused);
            const auto decodedRefusal = Reply::decode(*refused, request);
            REQUIRE(decodedRefusal);
            CHECK(std::get<Trim::Result>(decodedRefusal->result).refusal == Trim::Refusal::UnsupportedLayout);
            continue;
        }

        REQUIRE(prepared.refusal == Trim::Refusal::None);
        REQUIRE(prepared.roots.size() == 1);
        CHECK(prepared.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(prepared.roots.front().target.rawSpan == layout.rawSpan);
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* received = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(received);
        REQUIRE(received->roots.size() == 1);
        CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(received->roots.front().target.rawSpan == layout.rawSpan);
    }
}

TEST_CASE("Worker Trim transports later-span roots across nonuniform linear knot joins", tags) {
    const std::array<std::vector<double>, 2> knotVectors{{
        {0, 0, .25, 3, 3, 9, 9},
        {0, 0, .25, .25, 3, 9, 9}}};
    RS_Line cutter{nullptr, {3.5, -1}, {3.5, 1}};

    for (const auto& knots : knotVectors) {
        auto data = cache({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}}, 1);
        data.knotslist = knots;
        const Trim::Pick pick{{3.8, 0}};
        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(knots[2], knots[3], prepared.refusal, prepared.rootCount);
        REQUIRE(prepared.refusal == Trim::Refusal::None);
        REQUIRE(prepared.roots.size() == 1);
        CHECK(prepared.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(prepared.roots.front().target.rawSpan == 2);

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* received = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(received);
        REQUIRE(received->roots.size() == 1);
        CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(received->roots.front().target.rawSpan == 2);
    }
}

TEST_CASE("Worker Trim transports rotated monotone line roots for linear and cubic sources", tags) {
    const RS_Vector origin{10000, -70000};
    const std::array<RS_Vector, 8> directions{{
        {4, 3}, {1, 0}, {0, 1}, {-3, 4}, {4, -3}, {1, 1e-6}, {1e-6, 1}, {-1, 1e-6}}};
    for (const auto baseDirection : directions) for (double scale : {.01, 1., 100.})
        for (std::size_t degree : {1u, 3u}) for (bool reverseSource : {false, true})
            for (bool reverseLine : {false, true}) {
            const RS_Vector direction = baseDirection * scale;
            const RS_Vector normal{-direction.y, direction.x};
            const std::vector<double> along = degree == 1
                ? std::vector<double>{.25, .75}
                : std::vector<double>{.2, .4, .6, .8};
            const std::vector<double> across = degree == 1
                ? std::vector<double>{-1, 1}
                : std::vector<double>{-2, -1, 1, 2};
            std::vector<RS_Vector> controls;
            for (std::size_t i = 0; i < along.size(); ++i)
                controls.push_back(origin + direction * along[i] + normal * across[i]);
            if (reverseSource) std::reverse(controls.begin(), controls.end());
            const auto data = cache(std::move(controls), degree);
            const RS_Vector lineEnd = origin + direction;
            RS_Line cutter{nullptr, reverseLine ? lineEnd : origin, reverseLine ? origin : lineEnd};
            auto pickNet = data.controlPoints;
            for (std::size_t level = 1; level <= degree; ++level)
                for (std::size_t i = 0; i <= degree - level; ++i)
                    pickNet[i] = pickNet[i] * .9 + pickNet[i + 1] * .1;
            const auto pick = Trim::Pick{pickNet.front()};
            const auto result = Trim::prepare(data, cutter, pick);
            CAPTURE(baseDirection.x, baseDirection.y, scale, degree, reverseSource,
                    reverseLine, result.refusal, result.rootCount);
            REQUIRE(result.refusal == Trim::Refusal::None);
            REQUIRE(result.roots.size() == 1);
            CHECK(result.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
            REQUIRE(result.fragments.size() == 1);
            const auto& fragment = result.fragments.front();
            const bool rootAtStart = fragment.start.labels & unsigned(Trim::EndLabel::CutterRoot);
            const bool rootAtEnd = fragment.end.labels & unsigned(Trim::EndLabel::CutterRoot);
            REQUIRE(rootAtStart != rootAtEnd);
            const auto& rootPoint = rootAtStart ? fragment.data.controlPoints.front()
                                                : fragment.data.controlPoints.back();
            const double cross = direction.x * (rootPoint.y - origin.y) -
                                 direction.y * (rootPoint.x - origin.x);
            const double projection = ((rootPoint.x - origin.x) * direction.x +
                                       (rootPoint.y - origin.y) * direction.y) /
                                      (direction.x * direction.x + direction.y * direction.y);
            const double tolerance = 128 * std::numeric_limits<double>::epsilon() *
                std::max(std::abs(origin.x), std::abs(origin.y)) * std::hypot(direction.x, direction.y) +
                1e-10 * scale * scale;
            CHECK(std::abs(cross) <= tolerance);
            CHECK(projection >= -tolerance / (scale * scale * 25));
            CHECK(projection <= 1 + tolerance / (scale * scale * 25));

            Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
            const auto encoded = Reply::encode(reply(request, result), request);
            REQUIRE(encoded);
            const auto decoded = Reply::decode(*encoded, request);
            REQUIRE(decoded);
            const auto* received = std::get_if<Trim::Result>(&decoded->result);
            REQUIRE(received);
            REQUIRE(received->roots.size() == 1);
            CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        }
}

TEST_CASE("Worker Trim certifies monotone roots across extreme origins and scales", tags) {
    struct Frame { RS_Vector origin; double scale; };
    const std::array<Frame, 4> frames{{
        {{0, 0}, 1e-100}, {{0, 0}, 1e100},
        {{1e12, -1e12}, 1}, {{1e15, -1e15}, 16}}};

    for (const auto& frame : frames) for (const std::size_t degree : {1u, 3u}) {
        std::vector<RS_Vector> controls;
        if (degree == 1) {
            controls = {frame.origin + RS_Vector{-2 * frame.scale, -2 * frame.scale},
                        frame.origin + RS_Vector{2 * frame.scale, 2 * frame.scale}};
        } else {
            for (const RS_Vector local : std::array<RS_Vector, 4>{{{-2, -2}, {-.5, -1}, {.5, 1}, {2, 2}}})
                controls.push_back(frame.origin + local * frame.scale);
        }
        REQUIRE(controls.front().x != controls.back().x);
        REQUIRE(controls.front().y < controls.back().y);
        const auto data = cache(std::move(controls), degree);
        RS_Line cutter{nullptr,
            frame.origin + RS_Vector{-3 * frame.scale, 0},
            frame.origin + RS_Vector{3 * frame.scale, 0}};
        const Trim::Pick pick{frame.origin + RS_Vector{1.5 * frame.scale, 1.5 * frame.scale}};
        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(frame.origin.x, frame.origin.y, frame.scale, degree,
                prepared.refusal, prepared.rootCount);
        REQUIRE(prepared.refusal == Trim::Refusal::None);
        REQUIRE(prepared.roots.size() == 1);
        CHECK(prepared.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(prepared.roots.front().worldX.lo() <= frame.origin.x);
        CHECK(prepared.roots.front().worldX.hi() >= frame.origin.x);
        CHECK(prepared.roots.front().worldY.lo() <= frame.origin.y);
        CHECK(prepared.roots.front().worldY.hi() >= frame.origin.y);
        CHECK(prepared.roots.front().isolation.parameterB.lo() >= 0);
        CHECK(prepared.roots.front().isolation.parameterB.hi() <= 1);

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* received = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(received);
        REQUIRE(received->roots.size() == 1);
        CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
    }
}

TEST_CASE("Worker Trim transports rotated roots at a large translated origin", tags) {
    const RS_Vector origin{1e15, -1e15};
    const std::array<RS_Vector, 8> directions{{
        {256, 192}, {256, 0}, {0, 256}, {-192, 256},
        {256, -192}, {256, .5}, {.5, 256}, {-256, .5}}};
    const std::array<double, 4> along{.2, .4, .6, .8};
    const std::array<double, 4> across{-2, -1, 1, 2};

    for (const RS_Vector direction : directions) for (const bool reverseSource : {false, true})
        for (const bool reverseCutter : {false, true}) {
        const RS_Vector normal{-direction.y, direction.x};
        std::vector<RS_Vector> controls;
        for (std::size_t i = 0; i < along.size(); ++i)
            controls.push_back(origin + direction * along[i] + normal * across[i]);
        if (reverseSource) std::reverse(controls.begin(), controls.end());
        const auto data = cache(std::move(controls), 3);
        const RS_Vector end = origin + direction;
        RS_Line cutter{nullptr, reverseCutter ? end : origin, reverseCutter ? origin : end};
        const Trim::Pick pick{origin + direction * .7 + normal * 1.5};
        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(direction.x, direction.y, reverseSource, reverseCutter,
                prepared.refusal, prepared.rootCount);
        REQUIRE(prepared.refusal == Trim::Refusal::None);
        REQUIRE(prepared.roots.size() == 1);
        CHECK(prepared.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(prepared.roots.front().isolation.parameterB.lo() >= 0);
        CHECK(prepared.roots.front().isolation.parameterB.hi() <= 1);

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* received = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(received);
        REQUIRE(received->roots.size() == 1);
        CHECK(received->roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
        CHECK(received->roots.front().isolation.parameterB.lo() >= 0);
        CHECK(received->roots.front().isolation.parameterB.hi() <= 1);
    }
}

TEST_CASE("Worker Trim refuses one-ULP parallel near misses at a large origin", tags) {
    const RS_Vector origin{1e15, -1e15};
    const double separatedY = std::nextafter(origin.y, std::numeric_limits<double>::infinity());
    REQUIRE(separatedY > origin.y);
    const double separation = separatedY - origin.y;
    CAPTURE(separation);

    for (const std::size_t degree : {1u, 3u}) {
        std::vector<RS_Vector> controls;
        if (degree == 1) {
            controls = {origin + RS_Vector{-16, separation}, origin + RS_Vector{16, separation}};
        } else {
            controls = {origin + RS_Vector{-16, separation}, origin + RS_Vector{-5, separation},
                        origin + RS_Vector{5, separation}, origin + RS_Vector{16, separation}};
        }
        const auto data = cache(std::move(controls), degree);
        RS_Line cutter{nullptr, origin + RS_Vector{-32, 0}, origin + RS_Vector{32, 0}};
        const Trim::Pick pick{origin + RS_Vector{8, separation}};
        const auto prepared = Trim::prepare(data, cutter, pick);
        CAPTURE(degree, prepared.refusal, prepared.rootCount);
        REQUIRE(prepared.refusal == Trim::Refusal::NoUsableRoots);
        CHECK(prepared.roots.empty());
        CHECK(prepared.fragments.empty());
        CHECK(Trim::strictlySeparatedBezierFromLine(data.controlPoints,
            cutter.getStartpoint(), cutter.getEndpoint()));

        Req::Request request{token(), Req::TrimCache{data, cutterValue(cutter), pick, {}}};
        const auto encoded = Reply::encode(reply(request, prepared), request);
        REQUIRE(encoded);
        const auto decoded = Reply::decode(*encoded, request);
        REQUIRE(decoded);
        const auto* refusal = std::get_if<Trim::Result>(&decoded->result);
        REQUIRE(refusal);
        CHECK(refusal->refusal == Trim::Refusal::NoUsableRoots);
        CHECK(refusal->roots.empty());
        CHECK(refusal->fragments.empty());
    }
}

TEST_CASE("Worker Trim conic and paired results preserve original conics and all diagnostics", tags) {
    for (bool reverse : {false, true}) for (unsigned kind = 0; kind < 4; ++kind) {
        const auto data = cache({{-3, .5}, {3, .5}});
        const bool open = kind == 1 || kind == 3;
        const double ratio = kind >= 2 ? .75 : 1.;
        std::unique_ptr<RS_Entity> cutter;
        if (kind == 0) cutter = std::make_unique<RS_Circle>(nullptr, RS_CircleData{{0, 0}, 2});
        else if (kind == 1) cutter = std::make_unique<RS_Arc>(nullptr,
            RS_ArcData{{0, 0}, 2, reverse ? pi : 0, reverse ? 0 : pi, reverse});
        else cutter = std::make_unique<RS_Ellipse>(nullptr,
            RS_EllipseData{{0, 0}, {2, 0}, ratio, open && reverse ? pi : 0, open && !reverse ? pi : 0, reverse});
        const Trim::Pick pick{{0, 2 * ratio}};
        for (bool paired : {false, true}) {
            const std::optional<Trim::Pick> cachePick = paired ? std::optional<Trim::Pick>{Trim::Pick{{0, .5}}} : std::nullopt;
            const auto t = Trim::prepareConic(data, *cutter, pick, cachePick);
            REQUIRE(t.refusal == Trim::Refusal::None); REQUIRE_FALSE(t.conicFragments.empty());
            CHECK(t.fragmentCount == t.fragments.size()); CHECK(t.fragments.empty() == !paired);
            conicRoundtrip(data, *cutter, pick, cachePick);
        }
        trimRoundtrip(data, *cutter, {{0, .5}});
    }
    for (double ratio : {.5, 2.}) {
        RS_Ellipse ellipse{nullptr, {{0, 0}, {2, 1}, ratio}};
        conicRoundtrip(cache({{-6, 0}, {6, 0}}), ellipse, {{-ratio, 2 * ratio}}, Trim::Pick{{0, 0}});
    }
}

TEST_CASE("Worker actual Trim refusals retain consumed prefixes and diagnostic root counts", tags) {
    auto [r, baseline] = trimLine(); const auto& op = std::get<Req::TrimCache>(r.operation);
    RS_Line line{nullptr, {4, -2}, {4, 2}};
    RS_Line miss{nullptr, {20, -2}, {20, 2}}; trimRoundtrip(op.cache, miss, op.pick);
    RS_Line overlap{nullptr, {0, 0}, {10, 0}}; trimRoundtrip(op.cache, overlap, op.pick);
    trimRoundtrip(op.cache, line, {{4, 0}});
    auto invalid = op.cache; invalid.weights[0] = 2; trimRoundtrip(invalid, line, op.pick);
    invalid = op.cache; invalid.controlPoints[0].valid = false; trimRoundtrip(invalid, line, op.pick);
    Trim::Cancellation cancel{std::make_shared<std::atomic_bool>(true)};
    trimRoundtrip(op.cache, line, op.pick, {}, cancel);
    for (unsigned field = 0; field < 14; ++field) {
        Trim::Limits l;
        switch (field) {
        case 0: l.maxSpansPerCurve = 0; break; case 1: l.maxInputSpans = 0; break;
        case 2: l.maxInputRecords = 0; break; case 3: l.maxBoxPairs = 0; break;
        case 4: l.maxLeaves = 0; break; case 5: l.maxGeneratedItems = 0; break;
        case 6: l.maxOrderingComparisons = 0; break; case 7: l.maxRoots = 0; break;
        case 8: l.maxDepth = 0; break; case 9: l.maxLeafDepth = 0; break;
        case 10: l.maxFragments = 0; break; case 11: l.maxOutputSpans = 0; break;
        case 12: l.maxOutputControls = 0; break; case 13: l.maxOutputKnots = 0; break;
        }
        const auto t = Trim::prepare(op.cache, line, op.pick, l);
        REQUIRE(t.refusal != Trim::Refusal::None); trimRoundtrip(op.cache, line, op.pick, l);
    }
    const auto data = cache({{-3, .5}, {3, .5}}); RS_Circle circle{nullptr, {{0, 0}, 2}};
    const auto paired = Trim::prepareConic(data, circle, {{0, 2}}, Trim::Pick{{0, .5}});
    REQUIRE(paired.refusal == Trim::Refusal::None);
    Trim::Limits limited; limited.maxOutputSpans = paired.work.outputSpans - 1;
    const auto refused = Trim::prepareConic(data, circle, {{0, 2}}, Trim::Pick{{0, .5}}, limited);
    REQUIRE(refused.refusal == Trim::Refusal::LimitExceeded); REQUIRE(refused.rootCount > 0);
    REQUIRE(refused.work.outputControls > 0); REQUIRE(refused.fragments.empty());
    conicRoundtrip(data, circle, {{0, 2}}, Trim::Pick{{0, .5}}, limited);
    conicRoundtrip(data, circle, {{0, 0}}, Trim::Pick{{0, .5}});
    conicRoundtrip(data, circle, {{0, 2}}, {}, {}, cancel);
    conicRoundtrip(cache({{-3, 2}, {3, 2}}), circle, {{0, 2}}, {});
}

TEST_CASE("Worker Trim malformed records cannot drop fields repair intervals or forge references", tags) {
    auto [r, t] = trimLine(); auto d = reply(r, t); const auto encoded = Reply::encode(d, r); REQUIRE(encoded);
    const std::vector<QCborArray> bad{
        patched(*encoded, {4, 0}, qint64(99)), patched(*encoded, {4, 0}, qint64(Trim::Refusal::Arithmetic)),
        patched(*encoded, {4, 5}, qint64(t.rootCount + 1)), patched(*encoded, {4, 6}, qint64(t.fragmentCount + 1)),
        patched(*encoded, {4, 4}, QCborValue(nullptr)), patched(*encoded, {4, 1, 0, 1}, QCborArray{}),
        patched(*encoded, {4, 1, 0, 2, 0}, qint64(8)), patched(*encoded, {4, 1, 0, 2, 2}, qint64(t.roots.size())),
        patched(*encoded, {4, 1, 0, 2, 1, 0}, qint64(4096)),
        patched(*encoded, {4, 1, 0, 2, 1, 1}, QCborArray{.75, .25}),
        patched(*encoded, {4, 1, 0, 1, 0, 0}, qint64(4096)),
        patched(*encoded, {4, 1, 0, 1, 0, 1}, 1.1), patched(*encoded, {4, 1, 0, 1, 0, 2}, .1),
        patched(*encoded, {4, 1, 0, 1, 0, 3}, QCborArray{1., -1.}),
        patched(*encoded, {4, 3, 0, 0}, qint64(1)), patched(*encoded, {4, 3, 0, 4}, qint64(99)),
        patched(*encoded, {4, 3, 0, 2, 0}, qint64(4096)),
        patched(*encoded, {4, 3, 0, 2, 2}, QCborArray{.8, .2}),
        patched(*encoded, {4, 3, 0, 3, 3}, QCborArray{2., -2.}),
        patched(*encoded, {4, 3, 0, 5}, QCborArray{INFINITY, INFINITY}),
        patched(*encoded, {4, 7, 5}, qint64(t.work.outputSpans + 1)),
        patched(*encoded, {4, 7, 9}, qint64(Trim::Stage::FinalValidation) + 1)
    };
    for (const auto& a : bad) CHECK_FALSE(Reply::decode(a, r));
    auto changed = t; changed.roots[0].id = 1; CHECK_FALSE(Reply::encode(reply(r, changed), r));
    changed = t; changed.fragments[0].start.labels = 8; CHECK_FALSE(Reply::encode(reply(r, changed), r));
    changed = t; changed.fragments[0].sourceSections[0].to = INFINITY; CHECK_FALSE(Reply::encode(reply(r, changed), r));
    changed = t; changed.removed->from.localParameter = LC_Interval{}; CHECK_FALSE(Reply::encode(reply(r, changed), r));
    changed = t; changed.work.intersections.totalBoxPairs = std::numeric_limits<std::size_t>::max();
    CHECK_FALSE(Reply::encode(reply(r, changed), r));
    changed = t; changed.work.failureStage = static_cast<Trim::Stage>(
        static_cast<unsigned>(Trim::Stage::FinalValidation) + 1);
    CHECK_FALSE(Reply::encode(reply(r, changed), r));
}

TEST_CASE("Worker Trim shared work ceilings and every intersection statistic are checked", tags) {
    auto [r, success] = trimLine(); (void)success;
    auto& op = std::get<Req::TrimCache>(r.operation);
    op.limits = {2, 5, 31, 37, 41, 43, 47, 7, 3, 2, 1, 11, 13, 17};
    Trim::Result t; t.refusal = Trim::Refusal::LimitExceeded; t.rootCount = 3;
    t.work = {5, 31, 7, 11, 13, 11, 13, 17, {7, 11, 19, 37, 41, 32, 2, 3, 3, 3, 34, 29, 23}};
    roundtrip(r, reply(r, t));
    for (unsigned field = 0; field < 8; ++field) {
        auto v = t;
        switch (field) {
        case 0: ++v.work.inputSpans; break; case 1: ++v.work.inputRecords; break;
        case 2: ++v.work.rootRecords; break; case 3: ++v.work.kernelItems; break;
        case 4: ++v.work.kernelComparisons; break; case 5: ++v.work.outputSpans; break;
        case 6: ++v.work.outputControls; break; case 7: ++v.work.outputKnots; break;
        }
        CHECK_FALSE(Reply::encode(reply(r, v), r));
    }
    for (unsigned field = 0; field < 13; ++field) {
        auto v = t; auto& s = v.work.intersections;
        switch (field) {
        case 0: ++s.candidateBoxPairs; break; case 1: ++s.refinementBoxPairs; break;
        case 2: ++s.certificateBoxPairs; break; case 3: ++s.totalBoxPairs; break;
        case 4: ++s.generatedLeaves; break; case 5: ++s.generatedItems; break;
        case 6: ++s.deepestPreparation; break; case 7: ++s.deepestPairRefinement; break;
        case 8: ++s.deepestOrderingRefinement; break; case 9: ++s.deepestRootRefinement; break;
        case 10: ++s.orderingComparisons; break; case 11: s.validationSegmentVisits = 44; break;
        case 12: s.validationNextCalls = 30; break;
        }
        CHECK_FALSE(Reply::encode(reply(r, v), r));
    }
    auto v = t; v.work.intersections.candidateBoxPairs = std::numeric_limits<std::size_t>::max();
    CHECK_FALSE(Reply::encode(reply(r, v), r));
    v = t; v.work.kernelComparisons = std::numeric_limits<std::size_t>::max(); CHECK_FALSE(Reply::encode(reply(r, v), r));
    // A failed preparation can stop after validation but before generating all
    // of its segment records. These independent diagnostics must survive.
    v = {}; v.refusal = Trim::Refusal::Cancelled;
    v.work.intersections.validationSegmentVisits = 5; v.work.intersections.validationNextCalls = 2;
    roundtrip(r, reply(r, v));
}

TEST_CASE("Worker Trim output and nested conic records obey lowered caps and exact layouts", tags) {
    auto [r, t] = trimLine();
    auto& l = std::get<Req::TrimCache>(r.operation).limits;
    l.maxOutputSpans = t.work.outputSpans; l.maxOutputControls = t.work.outputControls;
    l.maxOutputKnots = t.work.outputKnots; l.maxFragments = t.fragmentCount; l.maxRoots = t.work.rootRecords;
    const auto encoded = Reply::encode(reply(r, t), r); REQUIRE(encoded); roundtrip(r, reply(r, t));
    for (unsigned field = 0; field < 5; ++field) {
        auto lowered = r; auto& cap = std::get<Req::TrimCache>(lowered.operation).limits;
        if (field == 0) --cap.maxOutputSpans;
        if (field == 1) --cap.maxOutputControls;
        if (field == 2) --cap.maxOutputKnots;
        if (field == 3) --cap.maxFragments;
        if (field == 4) --cap.maxRoots;
        CHECK_FALSE(Reply::encode(reply(lowered, t), lowered)); CHECK_FALSE(Reply::decode(*encoded, lowered));
    }
    for (qsizetype field = 0; field < 8; ++field)
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 7, field}, std::numeric_limits<qint64>::max()), r));
    for (qsizetype field = 0; field < 13; ++field)
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 7, 8, field}, std::numeric_limits<qint64>::max()), r));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 1, 0, 1, 0, 3}, QCborArray{-2., 3.}), r));
    auto fragment = encoded->at(4).toArray().at(1).toArray().at(0).toArray(); fragment.append(fragment.at(2));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 1, 0}, fragment), r));

    const auto data = cache({{-3, .5}, {3, .5}}); RS_Circle circle{nullptr, {{0, 0}, 2}};
    Req::Request cr{token(), Req::TrimConic{data, circle.getData(), {{0, 2}}, {}, {}}};
    const auto ct = Trim::prepareConic(data, circle, {{0, 2}});
    REQUIRE(ct.refusal == Trim::Refusal::None); REQUIRE_FALSE(ct.conicFragments.empty());
    const auto wire = Reply::encode(reply(cr, ct), cr); REQUIRE(wire);
    for (const auto& bad : {
            patched(*wire, {4, 2, 0, 0, 2}, INFINITY),
            patched(*wire, {4, 2, 0, 0, 7}, INFINITY),
            patched(*wire, {4, 2, 0, 1}, QCborArray{1., 0.}),
            patched(*wire, {4, 2, 0, 2}, QCborArray{0., INFINITY}),
            patched(*wire, {4, 2, 0, 3}, qint64(ct.roots.size())),
            patched(*wire, {4, 2, 0, 4}, qint64(ct.roots.size())),
            patched(*wire, {4, 2, 0, 5}, qint64(0)),
            patched(*wire, {4, 6}, qint64(ct.conicFragments.size()))}) CHECK_FALSE(Reply::decode(bad, cr));
    auto conic = wire->at(4).toArray().at(2).toArray().at(0).toArray(); conic.append(conic.at(0));
    CHECK_FALSE(Reply::decode(patched(*wire, {4, 2, 0}, conic), cr));
    auto refused = ct; refused.refusal = Trim::Refusal::Arithmetic; CHECK_FALSE(Reply::encode(reply(cr, refused), cr));
}

TEST_CASE("Worker worst structural Trim shape fits the unchanged whole wire ceilings", tags) {
    // SYNTHETIC VALUES, NOT PROOF: exercise the protocol's maximal record
    // shape. No geometric query, certificate or native authority is produced.
    std::vector<RS_Vector> points;
    for (std::size_t i = 0; i <= 3 * 4096; ++i) points.emplace_back(double(i), 0);
    const auto source = cache(std::move(points), 3);
    Req::Request r{token(), Req::TrimCache{source, Req::Cutter{source}, {{6142.5, 0}}, {}}};
    Trim::Result t; t.refusal = Trim::Refusal::None;
    t.rootCount = 4096; t.fragmentCount = 2; t.roots.reserve(t.rootCount);
    const auto interval = [](double lo, double hi) { return LC_Interval::hull(lo, hi); };
    for (std::size_t i = 0; i < 4096; ++i) {
        const std::size_t raw = i / 2;
        const double local = i % 2 ? .75 : .25;
        const double a = double(raw) + local, b = double(i) + .5;
        // A indexes the original cache; B indexes the concatenated cutter
        // segments, whose own parameters are still [i,i+1], not [B,B+1].
        const LC_IntersectionDomain isolation{raw, 4096 + i, interval(a, a), interval(b, b)};
        const LC_IntersectionDomain domain{raw, 4096 + i, interval(a - .125, a + .125), interval(b - .125, b + .125)};
        t.roots.push_back({i, {raw, interval(local, local)}, isolation, domain,
            LC_IntersectionProof::IntervalUniqueTransverse, interval(3 * a, 3 * a), interval(0, 0)});
    }
    const auto endpoint = [&](std::size_t raw, double u, unsigned labels, std::optional<std::size_t> root) {
        const double x = 3 * (double(raw) + u);
        return Trim::Endpoint{labels, {raw, interval(u, u)}, root, interval(x, x), interval(0, 0)};
    };
    const auto fragment = [&](bool first) {
        Trim::Fragment f; f.data.degree = 3;
        const std::size_t begin = first ? 0 : 2047, end = first ? 2048 : 4096;
        std::vector<RS_Vector> controls;
        for (std::size_t raw = begin; raw < end; ++raw) {
            const double from = !first && raw == 2047 ? .75 : 0.;
            const double to = first && raw == 2047 ? .25 : 1.;
            f.sourceSections.push_back({raw, from, to, interval(double(raw), double(raw + 1))});
            for (std::size_t j = controls.empty() ? 0 : 1; j <= 3; ++j)
                controls.emplace_back(3 * double(raw) + 3 * from + (to - from) * double(j), 0);
        }
        f.data = cache(std::move(controls), 3);
        f.start = first ? endpoint(0, 0, unsigned(Trim::EndLabel::SourceStart), {}) :
            endpoint(2047, .75, unsigned(Trim::EndLabel::CutterRoot), 4095);
        f.end = first ? endpoint(2047, .25, unsigned(Trim::EndLabel::CutterRoot), 4094) :
            endpoint(4095, 1, unsigned(Trim::EndLabel::SourceEnd), {});
        return f;
    };
    t.fragments.push_back(fragment(true)); t.fragments.push_back(fragment(false));
    t.removed = Trim::RemovedInterval{{2047, interval(.25, .25)}, {2047, interval(.75, .75)}, false};
    t.work.inputSpans = 8192;
    t.work.inputRecords = 2 * (source.controlPoints.size() + source.weights.size() + source.knotslist.size());
    t.work.rootRecords = 4096; t.work.kernelItems = 20000; t.work.kernelComparisons = 30000;
    for (const auto& f : t.fragments) {
        t.work.outputSpans += f.sourceSections.size();
        t.work.outputControls += f.data.controlPoints.size(); t.work.outputKnots += f.data.knotslist.size();
    }
    t.work.intersections = {4096, 4096, 8192, 16384, 8192, 40000, 1, 2, 3, 4, 31000, 8192, 2};
    REQUIRE(t.work.outputSpans == 4097); REQUIRE(t.work.outputControls == 12293); REQUIRE(t.work.outputKnots == 12301);
    const auto d = reply(r, t); const auto encoded = Reply::encode(d, r); REQUIRE(encoded);
    const auto count = [](auto&& self, const QCborValue& value) -> std::size_t {
        std::size_t result = 1;
        if (value.isArray()) for (const auto& child : value.toArray()) result += self(self, child);
        return result;
    };
    const auto values = count(count, *encoded);
    CAPTURE(values);
    CHECK(values == 245944); CHECK(values <= Wire::Limits{}.items);
    Wire::Error error; const auto frame = Wire::encode(*encoded, &error);
    REQUIRE(error == Wire::Error::None); REQUIRE(frame.size() > 4);
    CAPTURE(frame.size()); CHECK(frame.size() - 4 <= Wire::Limits{}.frameBytes);
    const auto admitted = Wire::decode(frame.mid(4)); REQUIRE(admitted);
    CHECK(admitted.work.items == values); CHECK(admitted.work.payloadBytes <= Wire::Limits{}.frameBytes);
    const auto decoded = Reply::decode(admitted.fields, r); REQUIRE(decoded); same(*decoded, d);
    // No geometry caps are raised to accommodate the maximal structural case.
    auto tooMany = t; ++tooMany.rootCount; CHECK_FALSE(Reply::encode(reply(r, tooMany), r));
    tooMany = t; tooMany.roots.push_back(tooMany.roots.back()); CHECK_FALSE(Reply::encode(reply(r, tooMany), r));
    tooMany = t; ++tooMany.work.outputSpans; CHECK_FALSE(Reply::encode(reply(r, tooMany), r));
}

TEST_CASE("Worker reply arrays reject extra duplicate and unknown metadata and scalar coercion", tags) {
    const auto r = nativeRequest(); const auto encoded = Reply::encode(reply(r, nativeValue()), r); REQUIRE(encoded);
    auto extra = *encoded; extra.append(QCborArray{QStringLiteral("work"), 0}); CHECK_FALSE(Reply::decode(extra, r));
    extra = encoded->at(4).toArray(); extra.append(extra.at(3));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4}, extra), r));
    extra = encoded->at(4).toArray(); extra.removeLast(); CHECK_FALSE(Reply::decode(patched(*encoded, {4}, extra), r));
    QCborMap metadata; metadata.insert(QStringLiteral("work"), QCborArray{});
    for (const QCborValue& bad : std::vector<QCborValue>{metadata, QStringLiteral("unknown"), QByteArray("x"), QCborValue(), true, QCborArray{}})
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 3}, bad), r));
    for (const auto& bad : std::vector<QCborValue>{qint64(0), true, QCborValue(nullptr), QStringLiteral("1"), INFINITY,
            -INFINITY, std::numeric_limits<double>::quiet_NaN()}) {
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 7, 2}, bad), r));
        CHECK_FALSE(Reply::decode(patched(*encoded, {4, 7, 0, 0, 0, 0}, bad), r));
    }
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 3, 1}, 1.), r));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 3, 1}, qint64(-1)), r));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 3, 1}, std::numeric_limits<qint64>::max()), r));
    CHECK_FALSE(Reply::decode(patched(*encoded, {4, 7, 0, 4}, std::numeric_limits<qint64>::max()), r));
    // Typed QCborArray cannot retain an out-of-int64 CBOR integer or its float
    // width. The raw wire admission must reject these before typed decoding.
    for (const auto& raw : {QByteArray::fromHex("811b8000000000000000"), QByteArray::fromHex("813b8000000000000000"),
            QByteArray::fromHex("81fa3f800000"), QByteArray::fromHex("81f93c00")}) CHECK_FALSE(Wire::decode(raw));
}

TEST_CASE("Worker reply storage is owned after caller and CBOR buffers change or die", tags) {
    auto r = nativeRequest(); auto d = reply(r, nativeValue()); const auto original = d;
    auto encoded = Reply::encode(d, r); REQUIRE(encoded); auto decoded = Reply::decode(*encoded, r); REQUIRE(decoded);
    auto& source = *std::get<Reply::Native>(d.result).curve;
    source.cache.controlPoints[0].x = 123; source.cache.knotslist[0] = 7; source.grips[0].y = 456;
    *encoded = {}; same(*decoded, original);
    auto& owned = *std::get<Reply::Native>(decoded->result).curve;
    CHECK(owned.cache.controlPoints.data() != source.cache.controlPoints.data());
    CHECK(owned.cache.knotslist.data() != source.cache.knotslist.data()); CHECK(owned.grips.data() != source.grips.data());
    owned.cache.controlPoints[0].x = 999; CHECK(source.cache.controlPoints[0].x == 123);
    auto [tr, t] = trimLine(); const auto before = t;
    auto wire = Reply::encode(reply(tr, t), tr); REQUIRE(wire);
    auto retained = Reply::decode(*wire, tr); REQUIRE(retained);
    t.fragments[0].sourceSections[0].from = .75; t.fragments[0].data.controlPoints[0].x = 888;
    t.roots.clear(); wire.reset(); same(std::get<Trim::Result>(retained->result), before);
    auto temporary = Reply::decode(*Reply::encode(reply(tr, before), tr), tr);
    REQUIRE(temporary); same(std::get<Trim::Result>(temporary->result), before);
}


namespace {
Req::Request producedRequest(bool native = false, int copies = 1) {
    Req::Produce op; op.distance = .25; op.copies = copies; op.coordinate = {2, 2};
    op.context.topLevel = true; op.asOffsetCurve = native;
    if (native) op.source = definition().basis;
    else op.source = cache();
    return {token(), op};
}
Reply::Produced producedValue(const Req::Request& request) {
    const auto& op = std::get<Req::Produce>(request.operation);
    Reply::Produced d;
    auto& s = d.source;
    s.status = LC_OffsetSourceStatus::Succeeded; s.copiesRequested = s.copiesMade = op.copies;
    s.usage = s.attemptedOutputUsage = {std::size_t(op.copies), std::size_t(op.copies), std::size_t(op.copies)};
    s.cacheEngineRuns = std::size_t(op.copies); s.sampleUnits = 7;
    s.intersectionPairAllowance = std::size_t(op.copies) * LC_CurveOffset::kDefaultMaxIntersectionPairs;
    s.resolvedSide = LC_CurveOffsetSide::Right;
    d.copyOutputCounts.assign(std::size_t(op.copies), 1);
    d.outputStatus = Reply::OrdinaryStatus::Complete;
    for (int i = 1; i <= op.copies; ++i) {
        if (!op.asOffsetCurve) d.outputs.emplace_back(Req::Segment{{0, double(i)}, {1, double(i)}});
        else {
            auto c = *nativeValue().curve;
            c.definition.basis = std::get<RS_EllipseData>(op.source);
            c.definition.distance = std::abs(double(i) * op.distance);
            c.definition.towardCentre = (*s.resolvedSide == LC_CurveOffsetSide::Left) != c.definition.basis.reversed;
            c.definition.cacheReversed = false;
            c.definition.relTolerance = LC_CurveOffset::kEllipseRelativeOffsetTolerance;
            REQUIRE(Geo::normaliseBasis(c.definition.basis));
            d.outputs.emplace_back(c);
        }
    }
    if (op.asOffsetCurve) {
        s.adoptionAttempts = std::size_t(op.copies);
        s.adoptionCheckWork = {2, 3, 5, 2, 7};
        s.usage.deepEntities = s.attemptedOutputUsage.deepEntities = 32 * std::size_t(op.copies);
    }
    return d; // Synthetic protocol values, NOT native entities or a geometric certificate.
}
Reply::Reply producedReply(const Req::Request& r, Reply::Produced d) {
    return {r.token, 5, Reply::Failure::None, std::move(d)};
}
QCborArray producedRoundtrip(const Req::Request& r, const Reply::Produced& d) {
    const auto encoded = Reply::encode(producedReply(r, d), r); REQUIRE(encoded);
    const auto frame = Wire::encode(*encoded); REQUIRE_FALSE(frame.isEmpty());
    const auto owned = Wire::decode(frame.mid(4)); REQUIRE(owned);
    const auto decoded = Reply::decode(owned.fields, r); REQUIRE(decoded);
    REQUIRE(std::holds_alternative<Reply::Produced>(decoded->result));
    CHECK(Reply::encode(*decoded, r) == encoded);
    return *encoded;
}
}

TEST_CASE("Produced arcs preserve finite rendering angles and reject nonfinite ones",
          "[lc-offsetcurve][worker-protocol][reply][arc]") {
    auto r = producedRequest();
    auto& op = std::get<Req::Produce>(r.operation);
    op.source = LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 1, pi / 6, 2 * pi / 3, false}};
    Reply::Produced d;
    d.source.status = LC_OffsetSourceStatus::Succeeded;
    d.source.copiesRequested = d.source.copiesMade = 1;
    d.source.usage = {0, 1, 1};
    d.copyOutputCounts = {1};
    d.outputStatus = Reply::OrdinaryStatus::Complete;
    RS_ArcData arc{{0, 0}, 1.25, pi / 6, 2 * pi / 3, false};
    arc.startAngleDegrees = 30;
    arc.otherAngleDegrees = 120;
    arc.angularLength = 90;
    d.outputs = {LC_OffsetSourceGeometry{arc}};
    const auto wire = producedRoundtrip(r, d);
    qsizetype field = 5;
    for (auto member : {&RS_ArcData::startAngleDegrees, &RS_ArcData::otherAngleDegrees, &RS_ArcData::angularLength}) {
        CAPTURE(field);
        CHECK(wire == patched(wire, {4, 5, 0, 1, 1, field}, arc.*member));
        auto bad = arc;
        bad.*member = std::numeric_limits<double>::infinity();
        d.outputs[0] = LC_OffsetSourceGeometry{bad};
        CHECK_FALSE(Req::Values::encodeProducedGeometry(LC_OffsetSourceGeometry{bad}));
        CHECK_FALSE(Reply::encode(producedReply(r, d), r));
        CHECK_FALSE(Reply::decode(patched(wire, {4, 5, 0, 1, 1, field}, bad.*member), r));
        ++field;
    }
}

TEST_CASE("Produced Curve polylines account exact children independently of fitted pieces",
          "[lc-offsetcurve][worker-protocol][reply][polyline][join]") {
    auto r = producedRequest();
    auto& op = std::get<Req::Produce>(r.operation);
    op.source = LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {1, 1}, false,
        {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1, 0}, {1, 1}}}}};
    auto d = producedValue(r);
    d.source.usage = d.source.attemptedOutputUsage = {4, 1, 2};
    d.outputs = {LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 1}, false,
        {RS_LineData{{0, 0}, {1, 0}}, RS_ArcData{{1, 1}, 1, -pi / 2, 0, false}}}}};
    const auto wire = producedRoundtrip(r, d);
    const auto reject = [&](const Reply::Produced& bad, const QCborArray& changed) {
        CHECK_FALSE(Reply::encode(producedReply(r, bad), r));
        CHECK_FALSE(Reply::decode(changed, r));
    };
    for (int depth : {1, 3}) {
        auto bad = d;
        bad.source.usage.deepEntities = bad.source.attemptedOutputUsage.deepEntities = depth;
        reject(bad, patched(patched(wire, {4, 0, 4, 2}, depth), {4, 0, 14, 2}, depth));
    }
    auto bad = d;
    bad.source.usage.cubicPieces = bad.source.attemptedOutputUsage.cubicPieces = 1;
    reject(bad, patched(patched(wire, {4, 0, 4, 0}, 1), {4, 0, 14, 0}, 1));
    bad = d;
    auto& path = std::get<LC_OffsetPolylineData>(std::get<LC_OffsetSourceGeometry>(bad.outputs[0]).value);
    auto& arc = std::get<RS_ArcData>(path.segments[1]);
    const auto saved = arc.angularLength;
    arc.angularLength = std::numeric_limits<double>::quiet_NaN();
    reject(bad, patched(wire, {4, 5, 0, 1, 1, 3, 1, 1, 7}, arc.angularLength));
    arc.angularLength = saved;
    auto& line = std::get<RS_LineData>(path.segments[0]);
    line.endpoint.x = 0.5;
    reject(bad, patched(wire, {4, 5, 0, 1, 1, 3, 0, 1, 1, 0}, 0.5));
    line.endpoint.x = 1.;
    path.closed = true;
    reject(bad, patched(wire, {4, 5, 0, 1, 1, 2}, true));
    bad = d;
    bad.outputs[0] = Req::Segment{{0, 0}, {1, 0}};
    reject(bad, patched(wire, {4, 5, 0}, QCborArray{0,
        QCborArray{QCborArray{0.0, 0.0, 0.0, true}, QCborArray{1.0, 0.0, 0.0, true}}}));
    op.source = LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1, 0}, {1, 1}}, RS_LineData{{1, 1}, {0, 0}}}}};
    reject(d, wire); // Closed input cannot yield an open chain.
    // A closed walk with the right counts and endpoints can still double back on itself.
    const LC_OffsetSourceGeometry retraced{LC_OffsetPolylineData{{0, 0}, {1, 0}, true,
        {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1, 0}, {0, 0}}}}};
    const auto fields = Req::Values::encodeProducedGeometry(retraced);
    REQUIRE(fields);
    bad = d;
    bad.outputs[0] = retraced;
    reject(bad, patched(wire, {4, 5, 0, 1}, *fields));
    op.source = LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}};
    bad = d;
    bad.source.usage.cubicPieces = 0;
    bad.source.attemptedOutputUsage = {};
    bad.source.sampleUnits = bad.source.cacheEngineRuns = bad.source.intersectionPairAllowance = 0;
    bad.source.resolvedSide.reset();
    CHECK_FALSE(Reply::encode(producedReply(r, bad), r)); // No legacy primitive can supply a chain.
}

TEST_CASE("Area circle receipts bind exact radii, centre, pick and collapse to the request",
          "[lc-offsetcurve][worker-protocol][reply][area][closed]") {
    auto r = producedRequest(false, 3);
    auto& op = std::get<Req::Produce>(r.operation);
    op.source = LC_OffsetSourceGeometry{RS_CircleData{{3, 4}, 2}};
    op.mode = LC_OffsetMode::Area;
    op.coordinate = {5, 4};
    op.fallback = RS_Vector{3, 4};
    op.distance = 1.;
    Reply::Produced d;
    auto& s = d.source;
    s.status = LC_OffsetSourceStatus::Succeeded;
    s.stoppedBy = LC_OffsetSourceStatus::Vanished;
    s.copiesRequested = 3;
    s.copiesMade = 1;
    s.usage = {0, 1, 1};
    d.copyOutputCounts = {1};
    d.outputStatus = Reply::OrdinaryStatus::Complete;
    d.outputs = {LC_OffsetSourceGeometry{RS_CircleData{{3, 4}, 1}}};
    const auto wire = producedRoundtrip(r, d);
    // The next copy must fit the budget before its radius can be tested.
    for (auto* limit : {&op.limits.perSource.maxOutputEntities, &op.limits.maxDeepEntitiesPerRequest}) {
        const auto saved = *limit;
        *limit = 1;
        CHECK_FALSE(Reply::encode(producedReply(r, d), r));
        CHECK_FALSE(Reply::decode(wire, r));
        *limit = saved;
    }
    CHECK_FALSE(Reply::decode(patched(wire, {4, 5, 0, 1, 1, 0, 0}, 2.0), r));
    CHECK_FALSE(Reply::decode(patched(wire, {4, 5, 0, 1, 1, 1}, 3.0), r));
    CHECK_FALSE(Reply::decode(patched(wire, {4, 0, 4, 2}, 2), r));
    CHECK_FALSE(Reply::decode(patched(wire, {4, 0, 2}, int(LC_OffsetFailureDetail::AmbiguousSide)), r));
    auto failed = d;
    failed.source.stoppedBy = LC_OffsetSourceStatus::OffsetFailed;
    failed.source.engineStatus = LC_CurveOffsetStatus::AmbiguousSide;
    CHECK_FALSE(Reply::encode(producedReply(r, failed), r));
    for (auto fallback : {RS_Vector{5, 4}, RS_Vector{8, 4}}) {
        op.fallback = fallback;
        CHECK_FALSE(Reply::encode(producedReply(r, d), r));
        CHECK_FALSE(Reply::decode(wire, r));
    }
    op.fallback = RS_Vector{3, 4};
    op.distance = 2.;
    Reply::Produced gone;
    gone.source.copiesRequested = op.copies;
    gone.source.status = gone.source.stoppedBy = LC_OffsetSourceStatus::Vanished;
    const auto vanished = producedRoundtrip(r, gone);
    gone.source.status = LC_OffsetSourceStatus::LimitExceeded;
    CHECK_FALSE(Reply::encode(producedReply(r, gone), r));
    CHECK_FALSE(Reply::decode(patched(vanished, {4, 0, 0}, int(gone.source.status)), r));
    op.distance = .5;
    d.outputs = {LC_OffsetSourceGeometry{RS_CircleData{{3, 4}, 1.5}}};
    CHECK_FALSE(Reply::encode(producedReply(r, d), r)); // Copy two still exists.
}

TEST_CASE("Area Produce binds two closed ordinary contours to one uncached engine run",
          "[lc-offsetcurve][worker-protocol][reply][area]") {
    auto r = producedRequest();
    auto& op = std::get<Req::Produce>(r.operation);
    op.mode = LC_OffsetMode::Area;
    op.source = LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {4, 4}}, RS_LineData{{4, 4}, {0, 4}},
         RS_LineData{{0, 4}, {4, 0}}, RS_LineData{{4, 0}, {0, 0}}}}};
    op.coordinate = {2, .5};
    op.limits.maxDeepEntitiesPerRequest = 64;
    auto d = producedValue(r);
    d.source.resolvedSide = LC_CurveOffsetSide::Left;
    d.source.usage = d.source.attemptedOutputUsage = {8, 2, 64};
    d.copyOutputCounts = {2};
    d.outputs = {cache({{1, 0}, {3, 0}, {3, 1}, {1, 1}, {1, 0}}),
                 cache({{1, 3}, {3, 3}, {3, 4}, {1, 4}, {1, 3}})};
    const auto wire = producedRoundtrip(r, d);
    const auto outputs = wire.at(4).toArray().at(5).toArray();
    const auto reject = [&](const Reply::Produced& bad, const QCborArray& changed) {
        CHECK_FALSE(Reply::encode(producedReply(r, bad), r));
        CHECK_FALSE(Reply::decode(changed, r));
    };
    op.distance = 0;
    reject(d, wire);
    op.distance = .25;
    --op.limits.maxDeepEntitiesPerRequest;
    reject(d, wire);
    ++op.limits.maxDeepEntitiesPerRequest;
    auto bad = d;
    bad.outputs.pop_back();
    reject(bad, patched(wire, {4, 5}, QCborArray{outputs.at(0)}));
    bad = d;
    bad.source.resolvedSide.reset();
    reject(bad, patched(wire, {4, 0, 18}, QCborValue(nullptr)));
    bad = d;
    --bad.source.attemptedOutputUsage.deepEntities;
    reject(bad, patched(wire, {4, 0, 14, 2}, 63));
    bad = d;
    // Two storage seams cannot expand five producer pieces to eight spans.
    bad.source.attemptedOutputUsage.cubicPieces = bad.source.usage.cubicPieces = 5;
    reject(bad, patched(patched(wire, {4, 0, 14, 0}, 5), {4, 0, 4, 0}, 5));
    bad = d;
    std::get<RS_SplineData>(bad.outputs[0]).controlPoints.back().x = 2;
    reject(bad, patched(wire, {4, 5, 0, 1, 0, 4, 0}, 2.0));
    bad = d;
    for (const auto& retraced : {cache({{1, 0}, {3, 0}, {1, 0}}),
                                 cache({{1, 0}, {2, 1}, {3, 2}, {2, 1}, {1, 0}})}) {
        bad.outputs[0] = retraced;
        const auto line = Req::Values::encodeCache(retraced);
        REQUIRE(line);
        reject(bad, patched(wire, {4, 5, 0, 1}, *line));
    }
    bad.outputs[0] = Req::Segment{{0, 0}, {1, 0}};
    reject(bad, patched(wire, {4, 5, 0}, QCborArray{0,
        QCborArray{QCborArray{0.0, 0.0, 0.0, true}, QCborArray{1.0, 0.0, 0.0, true}}}));

    d.outputs.clear(); d.outputStatus = Reply::OrdinaryStatus::None;
    auto& s = d.source;
    s.usage = s.attemptedOutputUsage = {};
    d.copyOutputCounts.clear(); s.copiesMade = 0;
    s.status = s.stoppedBy = LC_OffsetSourceStatus::Vanished;
    const auto vanished = producedRoundtrip(r, d);
    op.distance = RS_TOLERANCE;
    reject(d, vanished);
    op.distance = .25;
    op.limits.maxDeepEntitiesPerRequest = 0;
    reject(d, vanished);
    op.limits.maxDeepEntitiesPerRequest = 64;
    s.cacheEngineRuns = s.intersectionPairAllowance = s.sampleUnits = 0;
    CHECK_FALSE(Reply::encode(producedReply(r, d), r));
    s.resolvedSide.reset(); s.stoppedBy = LC_OffsetSourceStatus::Succeeded;
    s.status = LC_OffsetSourceStatus::OffsetFailed; s.engineStatus = Status::AmbiguousSide;
    const auto ambiguous = producedRoundtrip(r, d);
    s.engineStatus = Status::Ok;
    reject(d, patched(ambiguous, {4, 0, 1}, int(Status::Ok)));
}

TEST_CASE("Produced receipts retain pointer-free diagnostics grouping and successful stopped prefixes", tags) {
    auto r = producedRequest(false, 2); auto d = producedValue(r);
    producedRoundtrip(r, d);
    d.source.copiesMade = 1; d.source.usage = {1, 1, 1}; d.copyOutputCounts = {1}; d.outputs.resize(1);
    d.source.stoppedBy = LC_OffsetSourceStatus::OffsetFailed; d.source.engineStatus = Status::FitFailed;
    producedRoundtrip(r, d); // A later ordinary non-limit refusal keeps the first visible copy.
    d.source.stoppedBy = LC_OffsetSourceStatus::Vanished; d.source.engineStatus = Status::Ok;
    producedRoundtrip(r, d);
    const auto wire = producedRoundtrip(r, d);
    auto overflow = r;
    std::get<Req::Produce>(overflow.operation).distance = std::numeric_limits<double>::max();
    CHECK_FALSE(Reply::encode(producedReply(overflow, d), overflow));
    CHECK_FALSE(Reply::decode(wire, overflow));
    CHECK(wire.at(0).toInteger() == 12); CHECK(wire.at(2).toInteger() == 5);
    REQUIRE(wire.at(4).toArray().size() == 6);
    REQUIRE(wire.at(4).toArray().at(0).toArray().size() == 19);
    for (const auto& bad : {
            patched(wire, {0}, 3), patched(wire, {0}, 4), patched(wire, {0}, 11), patched(wire, {2}, 4), patched(wire, {1, 1}, 1),
            patched(wire, {4, 0, 0}, qint64(LC_OffsetSourceStatus::LimitExceeded)),
            patched(wire, {4, 0, 1}, qint64(Status::LimitExceeded)),
            patched(wire, {4, 0, 3}, qint64(LC_OffsetSourceStatus::Succeeded)),
            patched(wire, {4, 0, 6}, 1), patched(wire, {4, 0, 7}, true),
            patched(wire, {4, 0, 11}, 1), patched(wire, {4, 0, 13}, 0),
            patched(wire, {4, 0, 18}, qint64(LC_CurveOffsetSide::FromDirectionPoint)),
            patched(wire, {4, 1, 0}, 0), patched(wire, {4, 1, 0}, 2),
            patched(wire, {4, 1, 0}, 1.0), patched(wire, {4, 4}, 0),
            patched(wire, {4, 5, 0, 0}, 3), patched(wire, {4, 5, 0, 1, 0, 0}, 0)})
        CHECK_FALSE(Reply::decode(bad, r));
    auto failed = d; failed.source.status = LC_OffsetSourceStatus::LimitExceeded;
    failed.source.engineStatus = Status::LimitExceeded; failed.source.stoppedBy = LC_OffsetSourceStatus::Succeeded;
    failed.source.copiesMade = 0; failed.source.usage = {}; failed.copyOutputCounts.clear();
    failed.outputs.clear(); failed.outputStatus = Reply::OrdinaryStatus::None;
    producedRoundtrip(r, failed);
    failed.outputStatus = Reply::OrdinaryStatus::Complete; CHECK_FALSE(Reply::encode(producedReply(r, failed), r));
    auto fatal = producedReply(r, d); fatal.failure = Reply::Failure::InternalFailure;
    CHECK_FALSE(Reply::encode(fatal, r)); fatal.result = std::monostate{};
    REQUIRE(Reply::encode(fatal, r)); // Lost work has null payload, never a zero-work Produced receipt.
}

TEST_CASE("Produced native curves bind exact copy ordinals definitions modes and rebase proposals", tags) {
    auto r = producedRequest(true, 2); auto d = producedValue(r);
    const auto wire = producedRoundtrip(r, d);
    auto swapped = wire.at(4).toArray().at(5).toArray();
    const auto first = swapped.at(0); swapped[0] = swapped.at(1); swapped[1] = first;
    CHECK_FALSE(Reply::decode(patched(wire, {4, 5}, swapped), r));
    for (const auto& bad : {
            patched(wire, {4, 1}, QCborArray{2}), patched(wire, {4, 1}, QCborArray{0, 2}),
            patched(wire, {4, 5, 0, 1, 1, 1}, .5),
            patched(wire, {4, 5, 0, 1, 1, 2}, false),
            patched(wire, {4, 5, 0, 1, 1, 3}, true),
            patched(wire, {4, 0, 16}, 0), patched(wire, {4, 0, 17, 4}, 1000000000)})
        CHECK_FALSE(Reply::decode(bad, r));
    for (int mode = 0; mode < 3; ++mode) {
        auto request = r; auto& op = std::get<Req::Produce>(request.operation);
        if (mode == 0) op.asOffsetCurve = false;
        if (mode == 1) op.preview = true;
        if (mode == 2) op.context.topLevel = false;
        CHECK_FALSE(Reply::decode(wire, request));
    }
    auto mixed = producedValue(r);
    mixed.copyOutputCounts = {2, 1}; mixed.keptPlain = {{1, LC_OffsetPlainReason::SeveralPieces, std::nullopt}};
    mixed.source.copiesKeptPlain = 1; mixed.source.adoptionAttempts = 1;
    mixed.source.usage = mixed.source.attemptedOutputUsage = {3, 3, 34};
    mixed.outputs = {Req::Segment{{0, 1}, {1, 1}}, Req::Segment{{1, 1}, {2, 1}}, d.outputs[1]};
    const auto grouped = producedRoundtrip(r, mixed);
    CHECK_FALSE(Reply::decode(patched(grouped, {4, 1}, QCborArray{1, 2}), r));
    CHECK_FALSE(Reply::decode(patched(grouped, {4, 5, 2, 1, 1, 1}, .25), r));
    auto noAdoption = d; noAdoption.source.adoptionAttempts = 0; noAdoption.source.adoptionCheckWork = {};
    CHECK_FALSE(Reply::encode(producedReply(r, noAdoption), r));
    r = producedRequest(false); auto& op = std::get<Req::Produce>(r.operation);
    op.asOffsetCurve = true; op.context.nativeSource = true;
    op.context.nativeDefinition = LC_EllipseOffsetDefinition{{{0, 0}, {1, 0}, 1, 0, .1, false}, 1, false, false, 1e-4};
    op.context.nativeDefinition->basis.isArc = true;
    op.asOffsetCurve = false; d = producedValue(r); op.asOffsetCurve = true;
    // Replace ordinary synthetic values with a raw-definition rebase; no entity is constructed.
    d.source.adoptionAttempts = 0; d.source.adoptionCheckWork = {};
    d.source.rebaseEngineRuns = 1; d.source.cacheEngineRuns = 0; d.source.sampleUnits = 2;
    d.source.intersectionPairAllowance = LC_CurveOffset::kDefaultMaxIntersectionPairs / 2;
    LC_OffsetRebaseOutcome rebase;
    rebase.copy = 1; rebase.proposalRefusal = LC_OffsetCurveAgain::Refusal::None;
    rebase.nativeRefusal = Refusal::None; rebase.engineStatus = Status::Ok; rebase.checkReason = Reason::None;
    rebase.engineRuns = 1; rebase.sampleUnits = 2; rebase.intersectionPairAllowance = d.source.intersectionPairAllowance;
    rebase.checkWork = {1, 2, 3, 1, 4}; rebase.adopted = true; d.rebases = {rebase};
    auto curve = *nativeValue().curve;
    const auto proposal = LC_OffsetCurveAgain::propose(*op.context.nativeDefinition, *d.source.resolvedSide, op.distance);
    REQUIRE(proposal); curve.definition = proposal.proposal->definition; REQUIRE(Geo::normaliseBasis(curve.definition.basis));
    d.outputs = {curve}; d.source.usage = d.source.attemptedOutputUsage = {1, 1, 32};
    const auto bound = producedRoundtrip(r, d);
    CHECK_FALSE(Reply::decode(patched(bound, {4, 3, 0, 9}, false), r));
    CHECK_FALSE(Reply::decode(patched(bound, {4, 3, 0, 1}, qint64(LC_OffsetCurveAgain::Refusal::ZeroSum)), r));
    CHECK_FALSE(Reply::decode(patched(bound, {4, 5, 0, 1, 1, 1}, .25), r));
}

TEST_CASE("Produced geometry has independent producer and serialized aggregate bounds with no supported prefix", tags) {
    auto r = producedRequest(); auto d = producedValue(r);
    d.source.usage.deepEntities = d.source.attemptedOutputUsage.deepEntities = 32;
    d.outputs = {cache({{0, 0}, {1, 0}, {2, 0}})};
    auto wire = producedRoundtrip(r, d); // One producer piece, two stored spans is permitted.
    auto& op = std::get<Req::Produce>(r.operation); op.limits.perSource.maxCubicPieces = 1;
    CHECK_FALSE(Reply::encode(producedReply(r, d), r)); CHECK_FALSE(Reply::decode(wire, r));
    d.outputs.clear(); d.outputStatus = Reply::OrdinaryStatus::Unsupported;
    producedRoundtrip(r, d); // Usage/grouping retained, never a truncated geometry vector.
    d.outputs.emplace_back(Req::Segment{{0, 0}, {1, 0}});
    CHECK_FALSE(Reply::encode(producedReply(r, d), r));
    d = producedValue(r); ++d.source.attemptedOutputUsage.cubicPieces;
    CHECK_FALSE(Reply::encode(producedReply(r, d), r));
    d = producedValue(r); d.source.usage.deepEntities = d.source.attemptedOutputUsage.deepEntities = 32;
    d.outputs = {cache()}; wire = producedRoundtrip(r, d);
    for (const auto& bad : {
            patched(wire, {4, 5, 0, 1, 4}, 2), patched(wire, {4, 5, 0, 1, 5}, 0),
            patched(wire, {4, 5, 0, 1, 6}, 2), patched(wire, {4, 5, 0, 1, 2, 0}, 2.0),
            patched(wire, {4, 5, 0, 1, 3}, QCborArray{QCborArray{0.0, 0.0, 0.0, true}}),
            patched(wire, {4, 5, 0, 1, 7}, QCborArray{0.0}), patched(wire, {4, 5, 0, 1, 8}, 0)})
        CHECK_FALSE(Reply::decode(bad, r));
}

TEST_CASE("Cached Produced replies bind reuse ordinals budgets and cache updates without invented producer work",
          "[lc-offsetcurve][worker-protocol][result][preview-portable]") {
    const auto original = producedRequest(false, 2);
    Req::CachedProduce op{std::get<Req::Produce>(original.operation), {}};
    op.cache.revision = 2;
    auto value = producedValue(original);
    auto& source = value.source;
    source.cacheEngineRuns = 0; source.reusedCacheCopies = 2; source.sampleUnits = 0;
    source.intersectionPairAllowance = 0; source.attemptedOutputUsage = {};
    for (int copy = 1; copy <= 2; ++copy) {
        LC_OffsetPreviewSnapshot::Entry entry;
        entry.side = *source.resolvedSide; entry.magnitude = double(copy) * op.produce.distance;
        entry.budget = makeDefaultOffsetSourceBudget(); entry.status = Status::Ok; entry.usage = {1, 1, 1};
        const auto& line = std::get<Req::Segment>(value.outputs[std::size_t(copy - 1)]);
        entry.geometry.emplace_back(RS_LineData{line.start, line.end});
        op.cache.entries.push_back(entry);
        auto left = entry.budget;
        left.maxCubicPieces -= std::size_t(copy - 1); left.maxOutputEntities -= std::size_t(copy - 1);
        left.maxDeepEntities -= std::size_t(copy - 1);
        value.reusedCopies.push_back({copy, left});
    }
    value.previewCache = op.cache;
    const Req::Request request{token(), op};
    const Reply::Reply reply{request.token, 6, Reply::Failure::None, value};
    const auto encoded = Reply::encode(reply, request); REQUIRE(encoded);
    REQUIRE(encoded->at(4).toArray().size() == 3);
    CHECK(Reply::decode(*encoded, request));
    const auto decoded = Reply::decode(*encoded, request); REQUIRE(decoded);
    CHECK(Reply::encode(*decoded, request) == encoded);
    for (const auto& bad : {
        patched(*encoded, {4, 2, 0, 0}, 2), patched(*encoded, {4, 2, 1, 0}, 1),
        patched(*encoded, {4, 2, 0, 1, 0}, 0),
        patched(*encoded, {4, 2, 0, 1, 0}, qint64(makeDefaultOffsetSourceBudget().maxCubicPieces) + 1),
        patched(*encoded, {4, 1, 0}, 3), patched(*encoded, {4, 1, 1}, 1),
        patched(*encoded, {4, 1, 2}, true), patched(*encoded, {4, 1, 3, 0, 7, 0, 0}, 2),
        patched(*encoded, {4, 0, 0, 11}, 1)}) CHECK_FALSE(Reply::decode(bad, request));
    auto empty = request; std::get<Req::CachedProduce>(empty.operation).cache.entries.clear();
    CHECK_FALSE(Reply::decode(*encoded, empty));
    auto duplicate = reply;
    std::get<Reply::Produced>(duplicate.result).reusedCopies[1].copy = 1;
    CHECK_FALSE(Reply::encode(duplicate, request));
    CHECK_FALSE(Reply::encode(reply, original));
    auto claimedOldOperation = reply; claimedOldOperation.operation = 5;
    CHECK_FALSE(Reply::encode(claimedOldOperation, original));
}
