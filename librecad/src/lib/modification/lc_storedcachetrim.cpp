/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_Modification's Trim of a stored offset cache, and its step-by-step worker preparation.
#include "../offset_worker/lc_offsetworkerclient.h"
#include "rs_modification.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_offsetcurvefinalinput.h"
#include <QCborValue>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>
#include <cstdint>
#include <new>
#include <stdexcept>
#include "lc_offsetcurve.h"
#include "lc_offsetcurvexdata.h"
#include "rs_document.h"
#include "rs_spline.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"

namespace {
namespace storedTrim = LC_OffsetCacheTrim;
namespace trimRequest = LC_OffsetWorkerRequest;

storedTrim::Limits lowerStoredTrimLimits(storedTrim::Limits remaining) noexcept {
    const storedTrim::Limits hard;
#define LC_TRIM_LOWER(f) remaining.f = std::min(remaining.f, hard.f)
    LC_TRIM_LOWER(maxSpansPerCurve); LC_TRIM_LOWER(maxInputSpans); LC_TRIM_LOWER(maxInputRecords);
    LC_TRIM_LOWER(maxBoxPairs); LC_TRIM_LOWER(maxLeaves); LC_TRIM_LOWER(maxGeneratedItems);
    LC_TRIM_LOWER(maxOrderingComparisons); LC_TRIM_LOWER(maxRoots); LC_TRIM_LOWER(maxDepth);
    LC_TRIM_LOWER(maxLeafDepth); LC_TRIM_LOWER(maxFragments); LC_TRIM_LOWER(maxOutputSpans);
    LC_TRIM_LOWER(maxOutputControls); LC_TRIM_LOWER(maxOutputKnots);
#undef LC_TRIM_LOWER
    return remaining;
}

bool debitStoredTrimWork(storedTrim::Limits& remaining, storedTrim::Work& total,
                         const storedTrim::Work& work) noexcept {
#define LC_TRIM_DEBIT(f, amount) if ((amount) > remaining.f) return false; remaining.f -= (amount)
    LC_TRIM_DEBIT(maxInputSpans, work.inputSpans); LC_TRIM_DEBIT(maxInputRecords, work.inputRecords);
    LC_TRIM_DEBIT(maxRoots, work.rootRecords); LC_TRIM_DEBIT(maxBoxPairs, work.intersections.totalBoxPairs);
    LC_TRIM_DEBIT(maxLeaves, work.intersections.generatedLeaves);
    LC_TRIM_DEBIT(maxGeneratedItems, work.kernelItems + work.intersections.generatedItems);
    LC_TRIM_DEBIT(maxOrderingComparisons, work.kernelComparisons + work.intersections.orderingComparisons);
    LC_TRIM_DEBIT(maxOutputSpans, work.outputSpans); LC_TRIM_DEBIT(maxOutputControls, work.outputControls);
    LC_TRIM_DEBIT(maxOutputKnots, work.outputKnots);
#undef LC_TRIM_DEBIT
#define LC_TRIM_SUM(f) total.f += work.f
    LC_TRIM_SUM(inputSpans); LC_TRIM_SUM(inputRecords); LC_TRIM_SUM(rootRecords); LC_TRIM_SUM(kernelItems);
    LC_TRIM_SUM(kernelComparisons); LC_TRIM_SUM(outputSpans); LC_TRIM_SUM(outputControls); LC_TRIM_SUM(outputKnots);
#undef LC_TRIM_SUM
    auto& s = total.intersections; const auto& d = work.intersections;
#define LC_TRIM_SUM(f) s.f += d.f
    LC_TRIM_SUM(candidateBoxPairs); LC_TRIM_SUM(refinementBoxPairs); LC_TRIM_SUM(certificateBoxPairs);
    LC_TRIM_SUM(totalBoxPairs); LC_TRIM_SUM(generatedLeaves); LC_TRIM_SUM(generatedItems);
    LC_TRIM_SUM(orderingComparisons); LC_TRIM_SUM(validationSegmentVisits); LC_TRIM_SUM(validationNextCalls);
#undef LC_TRIM_SUM
#define LC_TRIM_MAX(f) s.f = std::max(s.f, d.f)
    LC_TRIM_MAX(deepestPreparation); LC_TRIM_MAX(deepestPairRefinement);
    LC_TRIM_MAX(deepestOrderingRefinement); LC_TRIM_MAX(deepestRootRefinement);
#undef LC_TRIM_MAX
    if (work.failureStage != storedTrim::Stage::None)
        total.failureStage = work.failureStage;
    return true;
}

bool sameStoredTrimLimits(const storedTrim::Limits& a, const storedTrim::Limits& b) noexcept {
#define LC_TRIM_FIELDS(v) std::tie(v.maxSpansPerCurve, v.maxInputSpans, v.maxInputRecords, \
    v.maxBoxPairs, v.maxLeaves, v.maxGeneratedItems, v.maxOrderingComparisons, v.maxRoots, \
    v.maxDepth, v.maxLeafDepth, v.maxFragments, v.maxOutputSpans, v.maxOutputControls, v.maxOutputKnots)
    return LC_TRIM_FIELDS(a) == LC_TRIM_FIELDS(b);
#undef LC_TRIM_FIELDS
}

const storedTrim::Result* storedTrimPayload(const LC_OffsetWorkerCompletion& completion) noexcept {
    if (!completion.isJoined()) return nullptr;
    const auto& request = completion.request(); const auto& reply = completion.reply();
    const auto& a = request.token; const auto& b = reply.token;
    if ((request.operation.index() != 2 && request.operation.index() != 3) ||
        reply.operation != request.operation.index() || reply.failure != LC_OffsetWorkerResult::Failure::None ||
        std::tie(a.requestId, a.generation, a.sourceRevision, a.undoEpoch) !=
            std::tie(b.requestId, b.generation, b.sourceRevision, b.undoEpoch)) return nullptr;
    return std::get_if<storedTrim::Result>(&reply.result);
}

bool sameStoredTrimValue(const std::optional<QCborArray>& a, const std::optional<QCborArray>& b) {
    // Compare the complete admitted typed value, including latent fields and
    // signed zero, rather than a lossy geometry fingerprint or CBOR numeric equality.
    return a && b && QCborValue(*a).toCbor() == QCborValue(*b).toCbor();
}

std::optional<trimRequest::Cutter> storedTrimCutter(const RS_Entity& source) {
    if (const auto* line = dynamic_cast<const RS_Line*>(&source))
        return trimRequest::Cutter{trimRequest::Segment{line->getStartpoint(), line->getEndpoint()}};
    if (const auto* arc = dynamic_cast<const RS_Arc*>(&source)) return trimRequest::Cutter{arc->getData()};
    if (const auto* circle = dynamic_cast<const RS_Circle*>(&source)) return trimRequest::Cutter{circle->getData()};
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source)) return trimRequest::Cutter{ellipse->getData()};
    if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) {
        // The one-sided ordinary limit was not replacement-admitted. Bound its
        // raw arrays before copying, just as the kernel does on the sync path.
        if (!trimRequest::Values::encodeCache(spline->getData())) return std::nullopt;
        return trimRequest::Cutter{spline->getData()};
    }
    return std::nullopt;
}

const storedTrim::Result* matchedStoredTrim(const trimRequest::Request& retained,
                                            const LC_OffsetWorkerCompletion& completion) {
    const auto* result = storedTrimPayload(completion);
    if (!result || retained.operation.index() != completion.request().operation.index() ||
        !sameStoredTrimValue(trimRequest::encode(retained), trimRequest::encode(completion.request()))) return nullptr;
    return result;
}

std::optional<storedTrim::Result> consumeStoredTrimCache(const trimRequest::Request& retained,
    const LC_OffsetWorkerCompletion& completion, const RS_SplineData& cache, const RS_Entity& cutter,
    const storedTrim::Pick& pick, const storedTrim::Limits& remaining) {
    const auto* result = matchedStoredTrim(retained, completion);
    const auto* request = std::get_if<trimRequest::TrimCache>(&completion.request().operation);
    if (!result || !request || !sameStoredTrimLimits(request->limits, remaining) ||
        !sameStoredTrimValue(trimRequest::Values::encodeCache(cache),
            trimRequest::Values::encodeCache(request->cache)) ||
        !sameStoredTrimValue(trimRequest::Values::encodePick(pick),
            trimRequest::Values::encodePick(request->pick))) return std::nullopt;
    const auto value = storedTrimCutter(cutter);
    if (!value || !sameStoredTrimValue(trimRequest::Values::encodeCutter(*value),
        trimRequest::Values::encodeCutter(request->cutter))) return std::nullopt;
    return *result;
}

std::optional<storedTrim::Result> consumeStoredTrimConic(const trimRequest::Request& retained,
    const LC_OffsetWorkerCompletion& completion, const RS_SplineData& cache, const RS_Entity& conic,
    const storedTrim::Pick& conicPick, const std::optional<storedTrim::Pick>& cachePick,
    const storedTrim::Limits& remaining) {
    const auto* result = matchedStoredTrim(retained, completion);
    const auto* request = std::get_if<trimRequest::TrimConic>(&completion.request().operation);
    if (!result || !request || !sameStoredTrimLimits(request->limits, remaining) ||
        !sameStoredTrimValue(trimRequest::Values::encodeCache(cache),
            trimRequest::Values::encodeCache(request->cache)) ||
        !sameStoredTrimValue(trimRequest::Values::encodePick(conicPick),
            trimRequest::Values::encodePick(request->conicPick)) ||
        cachePick.has_value() != request->cachePick.has_value() ||
        (cachePick && !sameStoredTrimValue(trimRequest::Values::encodePick(*cachePick),
            trimRequest::Values::encodePick(*request->cachePick)))) return std::nullopt;
    const auto value = storedTrimCutter(conic);
    if (!value || !sameStoredTrimValue(trimRequest::Values::encodeCutter(*value),
        trimRequest::Values::encodeCutter(request->conic))) return std::nullopt;
    return *result;
}
} // namespace

std::optional<LC_OffsetCacheTrim::Limits> RS_Modification::storedCacheTrimRemainingLimits(
    const LC_OffsetCacheTrim::Limits& limits, const LC_OffsetWorkerCompletion* previous) noexcept {
    auto remaining = lowerStoredTrimLimits(limits);
    if (!previous) return remaining;
    const auto* request = std::get_if<trimRequest::TrimCache>(&previous->request().operation);
    const auto* result = storedTrimPayload(*previous);
    if (!request || !result || result->refusal != storedTrim::Refusal::None ||
        !sameStoredTrimLimits(request->limits, remaining)) return std::nullopt;
    storedTrim::Work ignored;
    if (!debitStoredTrimWork(remaining, ignored, result->work)) return std::nullopt;
    return remaining;
}

std::unique_ptr<trimRequest::Request> RS_Modification::storedCacheTrimRequest(
    const RS_Entity& target, const RS_Vector& targetPick, const RS_Entity& cutter,
    const RS_Vector& cutterPick, bool both, const trimRequest::Token& token,
    const storedTrim::Limits& limits, const trimRequest::Request* previousRequest,
    const LC_OffsetWorkerCompletion* previous) {
    if (&target == &cutter || bool(previousRequest) != bool(previous)) return {};
    const auto* nativeA = dynamic_cast<const LC_OffsetCurve*>(&target);
    const auto* nativeB = dynamic_cast<const LC_OffsetCurve*>(&cutter);
    if (!nativeA && !nativeB) return {};
    const auto isConic = [](const RS_Entity& e) {
        return dynamic_cast<const RS_Circle*>(&e) || dynamic_cast<const RS_Arc*>(&e) ||
            dynamic_cast<const RS_Ellipse*>(&e);
    };
    const bool conicReplacement = isConic(target) || (both && isConic(cutter));
    auto remaining = storedCacheTrimRemainingLimits(limits);
    if (!remaining) return {};
    if (previous) {
        if (!both || conicReplacement) return {};
        auto first = storedCacheTrimRequest(target, targetPick, cutter, cutterPick, both,
            previousRequest->token, limits);
        if (!first || !matchedStoredTrim(*first, *previous) ||
            !sameStoredTrimValue(trimRequest::encode(*first), trimRequest::encode(*previousRequest))) return {};
        const auto& prior = previousRequest->token;
        if (token.requestId <= prior.requestId ||
            std::tie(token.generation, token.sourceRevision, token.undoEpoch) !=
                std::tie(prior.generation, prior.sourceRevision, prior.undoEpoch)) return {};
        remaining = storedCacheTrimRemainingLimits(limits, previous);
        if (!remaining) return {};
    }
    auto request = std::make_unique<trimRequest::Request>(); request->token = token;
    if (conicReplacement) {
        const bool targetConic = isConic(target);
        const auto* native = targetConic ? nativeB : nativeA;
        if (!native || !trimRequest::Values::encodeCache(native->getData())) return {};
        const auto conicValue = storedTrimCutter(targetConic ? target : cutter);
        if (!conicValue) return {};
        std::optional<storedTrim::Pick> cachePick;
        if (both) cachePick = storedTrim::Pick{targetConic ? cutterPick : targetPick, {}, {}};
        request->operation = trimRequest::TrimConic{native->getData(), *conicValue,
            {targetConic ? targetPick : cutterPick, {}, {}}, cachePick, *remaining};
    } else {
        const auto& source = previous ? cutter : target;
        const auto& limit = previous ? target : cutter;
        RS_SplineData cache{1, false};
        if (const auto* spline = dynamic_cast<const RS_Spline*>(&source)) {
            if (!trimRequest::Values::encodeCache(spline->getData())) return {};
            cache = spline->getData();
        } else if (const auto* line = dynamic_cast<const RS_Line*>(&source)) {
            const auto data = line->RS_Line::getData();
            cache.controlPoints = {data.startpoint, data.endpoint};
            cache.knotslist = {0, 0, 1, 1}; cache.weights = {1, 1};
        } else return {};
        const auto value = storedTrimCutter(limit); if (!value) return {};
        request->operation = trimRequest::TrimCache{std::move(cache), *value,
            {previous ? cutterPick : targetPick, {}, {}}, *remaining};
    }
    return trimRequest::admitted(*request) ? std::move(request) : nullptr;
}

struct LC_StoredCacheTrimPreparation::Data {
    const RS_Entity& target;
    RS_Vector targetPick;
    const RS_Entity& cutter;
    RS_Vector cutterPick;
    bool both, finished = false;
    storedTrim::Limits limits;
    std::unique_ptr<trimRequest::Request> firstRequest, secondRequest, pending;
    std::unique_ptr<LC_OffsetWorkerCompletion> first, second;
};

LC_StoredCacheTrimPreparation::LC_StoredCacheTrimPreparation(const RS_Entity& target,
    const RS_Vector& targetPick, const RS_Entity& cutter, const RS_Vector& cutterPick,
    bool both, const storedTrim::Limits& limits)
    : m_data(std::make_unique<Data>(Data{target, targetPick, cutter, cutterPick, both, false, limits,
                                          nullptr, nullptr, nullptr, nullptr, nullptr})) {}
LC_StoredCacheTrimPreparation::~LC_StoredCacheTrimPreparation() = default;

std::unique_ptr<trimRequest::Request> LC_StoredCacheTrimPreparation::request(const trimRequest::Token& token) {
    auto& d = *m_data;
    if (d.finished || d.pending) return {};
    auto value = RS_Modification::storedCacheTrimRequest(d.target, d.targetPick, d.cutter, d.cutterPick,
        d.both, token, d.limits, d.firstRequest.get(), d.first.get());
    if (!value) return {};
    d.pending = std::make_unique<trimRequest::Request>(*value);
    return value;
}

bool LC_StoredCacheTrimPreparation::accept(std::unique_ptr<LC_OffsetWorkerCompletion> completion) {
    auto& d = *m_data;
    if (d.finished || !d.pending || !completion) return false;
    const auto* result = matchedStoredTrim(*d.pending, *completion);
    if (!result) return false;
    if (!d.first) {
        d.firstRequest = std::move(d.pending); d.first = std::move(completion);
        // A refusal is final and is consumed as such; it cannot grant a second
        // job. A conic pair is already a single complete op3 query.
        d.finished = result->refusal != storedTrim::Refusal::None || !d.both ||
            std::holds_alternative<trimRequest::TrimConic>(d.firstRequest->operation);
    } else {
        d.secondRequest = std::move(d.pending); d.second = std::move(completion); d.finished = true;
    }
    return true;
}

bool LC_StoredCacheTrimPreparation::ready() const noexcept { return m_data->finished; }
std::optional<LC_StoredCacheTrimCompletions> LC_StoredCacheTrimPreparation::completions(
    std::uint64_t publicationUndoEpoch) const {
    const auto& d = *m_data;
    if (!d.finished || !d.first || !d.firstRequest) return std::nullopt;
    return LC_StoredCacheTrimCompletions{*d.firstRequest, *d.first,
        d.secondRequest.get(), d.second.get(), publicationUndoEpoch};
}

LC_TrimResult RS_Modification::trimStoredCache(RS_Document& document, RS_Entity& target,
    const RS_Vector& targetPick, RS_Entity& cutter, const RS_Vector& cutterPick, const bool both,
    LC_DocumentModificationBatch& ctx, const LC_StoredCacheTrimOptions& options) {
    return trimStoredCacheImpl(document, target, targetPick, cutter, cutterPick, both, ctx, options, nullptr);
}

LC_TrimResult RS_Modification::trimStoredCachePrepared(RS_Document& document, RS_Entity& target,
    const RS_Vector& targetPick, RS_Entity& cutter, const RS_Vector& cutterPick, const bool both,
    LC_DocumentModificationBatch& ctx, const LC_StoredCacheTrimCompletions& completed,
    const LC_StoredCacheTrimOptions& options) {
    return trimStoredCacheImpl(document, target, targetPick, cutter, cutterPick, both, ctx, options, &completed);
}

LC_TrimResult RS_Modification::trimStoredCacheImpl(RS_Document& document, RS_Entity& target,
    const RS_Vector& targetPick, RS_Entity& cutter, const RS_Vector& cutterPick, const bool both,
    LC_DocumentModificationBatch& ctx, const LC_StoredCacheTrimOptions& options,
    const LC_StoredCacheTrimCompletions* completed) {
    namespace trim = LC_OffsetCacheTrim;
    LC_TrimResult result;
    result.cacheRefusal = trim::Refusal::InvalidInput;
    result.intersection1 = result.intersection2 = RS_Vector{false};
    const auto admittedUndoEpoch = document.undoStateEpoch();
    const auto checkCancel = [&] {
        return options.cancellation.requested && options.cancellation.requested->load(std::memory_order_relaxed);
    };
    const auto refuse = [&](trim::Refusal reason) {
        // A late refusal must not expose pointers into privately owned outputs.
        result.trimmed1 = result.trimmed2 = nullptr;
        result.intersection1 = result.intersection2 = RS_Vector{false};
        result.nativeDemotions = 0;
        result.result = false; result.cacheRefusal = reason; return result;
    };
    constexpr std::size_t memberCap = std::size_t{1} << 20;
    const auto outputCap = options.admittedOutputEntities();
    const auto displayCap = std::min(options.maxDisplayEntities, kDefaultOffsetDeepEntitiesPerSource);
    // Membership is checked by POINTER before dereferencing a replacement
    // source. No countDeep(), recursive findEntity(), native clone or C call.
    const auto member = [&](const RS_Entity* source) {
        return document.size() <= memberCap && document.isOwner() &&
            std::find(document.begin(), document.end(), source) != document.end() &&
            source->getParent() == &document && !source->isDeleted() && source->isVisible();
    };
    const auto live = [&](const RS_Entity* source) { return member(source) && !source->isLocked(); };
    const auto nativeReady = [&](const LC_OffsetCurve& source) {
        if (!source.isOwner() || source.size() > kDefaultOffsetDeepEntitiesPerSource ||
            !(source.hasEditableDefinition() || source.hasGeneralizedSourceDefinition())) return false;
        for (const auto* child : source) {
            if (!child || child->getParent() != &source || child->rtti() != RS2::EntityLine) return false;
        }
        return true;
    };
    const auto conic = [](const RS_Entity* source) {
        return (source->rtti() == RS2::EntityCircle && dynamic_cast<const RS_Circle*>(source)) ||
            (source->rtti() == RS2::EntityArc && dynamic_cast<const RS_Arc*>(source)) ||
            (source->rtti() == RS2::EntityEllipse && dynamic_cast<const RS_Ellipse*>(source));
    };
    const auto eligible = [&](const RS_Entity* source) {
        if (!live(source)) return false;
        if (const auto* native = dynamic_cast<const LC_OffsetCurve*>(source)) return nativeReady(*native);
        if (conic(source)) return true;
        if (source->rtti() == RS2::EntitySpline) {
            const auto* spline = dynamic_cast<const RS_Spline*>(source);
            if (!spline || !spline->isOwner() || spline->size() > kDefaultOffsetDeepEntitiesPerSource) return false;
            const auto& data = spline->getData(); const trim::Limits hard;
            if (data.degree != 1 && data.degree != 3) return false;
            const auto layout = LC_EllipseOffsetGeometry::cacheLayoutCountsFromControls(data.degree, data.controlPoints.size());
            if (!layout || layout->spans > hard.maxSpansPerCurve) return false;
            std::size_t records = 0;
            for (const auto n : {data.controlPoints.size(), data.weights.size(), data.knotslist.size(), data.fitPoints.size(),
                    data.savedOpenKnots.size(), layout->spans, layout->spans}) {
                if (n > hard.maxInputRecords - records) return false;
                records += n;
            }
            for (const auto* child : *spline) if (!child || child->getParent() != spline || child->rtti() != RS2::EntityLine) return false;
            return true; // Raw counts/layout/finite checks precede copying in the pure kernel.
        }
        return source->rtti() == RS2::EntityLine && dynamic_cast<const RS_Line*>(source);
    };
    try {
        if (checkCancel()) return refuse(trim::Refusal::Cancelled);
        if (completed) {
            if (completed->publicationUndoEpoch != admittedUndoEpoch ||
                bool(completed->secondRequest) != bool(completed->second) ||
                !trimRequest::admitted(completed->firstRequest)) return refuse(trim::Refusal::InvalidInput);
            const auto& first = completed->firstRequest.token;
            const auto submittedEpoch = static_cast<std::uint64_t>(first.undoEpoch);
            if (admittedUndoEpoch != submittedEpoch && admittedUndoEpoch != submittedEpoch + 1)
                return refuse(trim::Refusal::InvalidInput);
            if (completed->secondRequest) {
                const auto& second = completed->secondRequest->token;
                if (second.requestId <= first.requestId ||
                    std::tie(second.generation, second.sourceRevision, second.undoEpoch) !=
                        std::tie(first.generation, first.sourceRevision, first.undoEpoch))
                    return refuse(trim::Refusal::InvalidInput);
            }
        }
        if (&target == &cutter || !outputCap || !displayCap || document.size() > memberCap ||
            ctx.entitiesToAdd.size() > qsizetype(memberCap) || ctx.entitiesToDelete.size() > qsizetype(memberCap))
            return refuse(trim::Refusal::LimitExceeded);
        const auto* nativeA = dynamic_cast<const LC_OffsetCurve*>(&target);
        const auto* nativeB = dynamic_cast<const LC_OffsetCurve*>(&cutter);
        if (!nativeA && !nativeB) return refuse(trim::Refusal::UnsupportedCutter);
        // Capture EVERY native operand before replacement-source getter reads.
        // Native admission/snapshot getters are bounded, shared value reads;
        // an ordinary operand's virtual endpoints must not precede this baseline.
        struct NativeInput {
            const LC_OffsetCurve* address = nullptr;
            unsigned long long id = 0;
            bool replacement = false;
            std::unique_ptr<LC_OffsetCurveEditSnapshot> snapshot;
        };
        std::array<NativeInput, 2> nativeInputs;
        nativeInputs[0].address = nativeA; nativeInputs[0].replacement = true;
        nativeInputs[1].address = nativeB; nativeInputs[1].replacement = both;
        for (auto& input : nativeInputs) if (input.address) {
            const auto reason = input.replacement ? trim::Refusal::UnsupportedLayout : trim::Refusal::UnsupportedCutter;
            if (!member(input.address) || (input.replacement && input.address->isLocked()) || !nativeReady(*input.address))
                return refuse(reason);
            input.id = input.address->getId();
            input.snapshot = LC_OffsetCurveEditSnapshot::capture(*input.address);
            if (!input.snapshot) return refuse(trim::Refusal::LimitExceeded);
        }
        if (!eligible(&target) || (both && !eligible(&cutter))) return refuse(trim::Refusal::UnsupportedLayout);
        if (nativeB && !nativeReady(*nativeB)) return refuse(trim::Refusal::UnsupportedCutter);
        // A one-sided limit is read-only, but a native limit must still be a
        // live top-level source, not a borrowed/generated/block clone.
        if (nativeB && !member(&cutter)) return refuse(trim::Refusal::UnsupportedCutter);
        const auto supportedLimit = [](const RS_Entity& e) {
            return dynamic_cast<const RS_Line*>(&e) || dynamic_cast<const RS_Arc*>(&e) ||
                dynamic_cast<const RS_Circle*>(&e) || dynamic_cast<const RS_Ellipse*>(&e) ||
                dynamic_cast<const RS_Spline*>(&e);
        };
        if (!supportedLimit(cutter)) return refuse(trim::Refusal::UnsupportedCutter);
        std::array<RS_Entity*, 2> sources{{&target, both ? &cutter : nullptr}};
        std::array<std::uint64_t, 2> stamps{};
        const auto stamp = [](const RS_Entity& e) {
            if (const auto* spline = dynamic_cast<const RS_Spline*>(&e)) return RS_Spline::geometryFingerprint(spline->getData());
            RS_SplineData data{1, false};
            if (const auto* circle = dynamic_cast<const RS_Circle*>(&e)) {
                data.controlPoints = {circle->getCenter()}; data.weights = {circle->getRadius()};
            } else if (const auto* arc = dynamic_cast<const RS_Arc*>(&e)) {
                const auto& d = arc->getData(); data.controlPoints = {d.center};
                data.weights = {d.radius, d.angle1, d.angle2, d.reversed ? 1. : 0.};
            } else if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&e)) {
                const auto& d = ellipse->getData(); data.controlPoints = {d.center, d.majorP};
                data.weights = {d.ratio, d.angle1, d.angle2, d.reversed ? 1. : 0., d.isArc ? 1. : 0.,
                    d.angleDegrees, d.startAngleDegrees, d.otherAngleDegrees, d.angularLength};
            } else data.controlPoints = {e.getStartpoint(), e.getEndpoint()};
            return RS_Spline::geometryFingerprint(data);
        };
        // Attribute copies use the same RS_Entity base copy as E-tools. Admit
        // opaque maps/vectors first; the schema parser never mutates variants.
        std::array<LC_OffsetCurveXData::XData, 2> foreign;
        for (std::size_t i = 0; i < sources.size() && sources[i]; ++i) {
            if (!sources[i]->cloneMetadataFits(1024, std::size_t{1} << 20, 4096)) return refuse(trim::Refusal::LimitExceeded);
            auto parsed = LC_OffsetCurveXData::parseAndStrip(sources[i]->getDrwExtData());
            if (!parsed.remaining) return refuse(trim::Refusal::LimitExceeded);
            foreign[i] = std::move(*parsed.remaining); stamps[i] = stamp(*sources[i]);
        }
        auto remaining = lowerStoredTrimLimits(options.kernel);
        const auto debit = [&](const trim::Work& work) {
            return debitStoredTrimWork(remaining, result.cacheWork, work);
        };
        std::array<trim::Result, 2> prepared;
        const bool conicReplacement = conic(&target) || (both && conic(&cutter));
        if (completed && completed->second && (conicReplacement || !both))
            return refuse(trim::Refusal::InvalidInput);
        if (conicReplacement) {
            const std::size_t ci = conic(&target) ? 0 : 1, ni = 1 - ci;
            const auto* cache = ci == 0 ? nativeB : nativeA;
            if (!cache) return refuse(trim::Refusal::UnsupportedLayout);
            const trim::Pick cp{ci == 0 ? targetPick : cutterPick, {}, {}};
            std::optional<trim::Pick> np;
            if (both) np = trim::Pick{ni == 0 ? targetPick : cutterPick, {}, {}};
            trim::Result pair;
            if (completed) {
                auto received = consumeStoredTrimConic(completed->firstRequest, completed->first,
                    cache->getData(), *sources[ci], cp, np, remaining);
                if (!received) return refuse(trim::Refusal::InvalidInput);
                pair = std::move(*received);
            } else pair = trim::prepareConic(cache->getData(), *sources[ci], cp, np, remaining, options.cancellation);
            if (!debit(pair.work)) return refuse(trim::Refusal::LimitExceeded);
            if (pair.refusal != trim::Refusal::None) return refuse(pair.refusal);
            if (pair.conicFragments.empty() || (both && pair.fragments.empty())) return refuse(trim::Refusal::Arithmetic);
            prepared[ni] = std::move(pair);
            prepared[ci].conicFragments.swap(prepared[ni].conicFragments);
        } else {
            for (std::size_t i = 0; i < sources.size() && sources[i]; ++i) {
                if (checkCancel()) return refuse(trim::Refusal::Cancelled);
                RS_SplineData line{1, false}; const RS_SplineData* raw = nullptr;
                if (const auto* spline = dynamic_cast<const RS_Spline*>(sources[i])) raw = &spline->getData();
                else {
                    if (sources[i]->rtti() != RS2::EntityLine) return refuse(trim::Refusal::UnsupportedLayout);
                    line.controlPoints = {sources[i]->getStartpoint(), sources[i]->getEndpoint()};
                    line.knotslist = {0, 0, 1, 1}; line.weights = {1, 1}; raw = &line;
                }
                if (completed) {
                    const auto* retained = i == 0 ? &completed->firstRequest : completed->secondRequest;
                    const auto* receipt = i == 0 ? &completed->first : completed->second;
                    if (!retained || !receipt) return refuse(trim::Refusal::InvalidInput);
                    auto received = consumeStoredTrimCache(*retained, *receipt, *raw,
                        i == 0 ? cutter : target, {i == 0 ? targetPick : cutterPick, {}, {}}, remaining);
                    if (!received) return refuse(trim::Refusal::InvalidInput);
                    prepared[i] = std::move(*received);
                } else prepared[i] = trim::prepare(*raw, i == 0 ? cutter : target,
                    {i == 0 ? targetPick : cutterPick, {}, {}}, remaining, options.cancellation);
                if (!debit(prepared[i].work)) return refuse(trim::Refusal::LimitExceeded);
                if (prepared[i].refusal != trim::Refusal::None) return refuse(prepared[i].refusal);
                if (prepared[i].fragments.empty()) return refuse(trim::Refusal::Arithmetic);
            }
        }
        std::array<std::size_t, 2> sideCount{};
        std::size_t count = 0, display = 0;
        for (std::size_t i = 0; i < sources.size() && sources[i]; ++i) {
            sideCount[i] = prepared[i].fragments.size() + prepared[i].conicFragments.size();
            if (!sideCount[i] || sideCount[i] > outputCap - count) return refuse(trim::Refusal::LimitExceeded);
            count += sideCount[i];
            if (conic(sources[i])) {
                if (!prepared[i].fragments.empty() || sideCount[i] > displayCap - display) return refuse(trim::Refusal::LimitExceeded);
                display += sideCount[i];
            } else for (const auto& fragment : prepared[i].fragments) {
                const auto upper = sources[i]->rtti() == RS2::EntityLine ? std::optional<std::size_t>{1} :
                    RS_Spline::displayEntityUpperBound(fragment.data);
                if (!upper || *upper > displayCap - display) return refuse(trim::Refusal::LimitExceeded);
                display += *upper;
            }
        }
        // BOTH geometry preparations and ALL count/attribute/display admissions
        // precede the first output constructor. No original has been changed.
        std::vector<std::unique_ptr<RS_Entity>> owned; owned.reserve(count);
        for (std::size_t i = 0; i < sources.size() && sources[i]; ++i) {
            if (dynamic_cast<const LC_OffsetCurve*>(sources[i])) ++result.nativeDemotions;
            for (std::size_t j = 0; j < sideCount[i]; ++j) {
                if (checkCancel()) return refuse(trim::Refusal::Cancelled);
                std::unique_ptr<RS_Entity> output;
                if (conic(sources[i])) {
                    const auto& data = prepared[i].conicFragments[j].data;
                    // Owned typed restrictions of the original primitive, never
                    // endpoint chords, display intersections or fitted splines.
                    if (sources[i]->rtti() == RS2::EntityEllipse) {
                        auto clone = std::make_unique<RS_Ellipse>(*static_cast<const RS_Ellipse*>(sources[i]));
                        clone->setParent(nullptr);
                        // Keep at least one nonzero angle installed while the
                        // ordinary API recalculates its fuzzy whole-ellipse flag.
                        if (std::abs(data.angle1) >= std::abs(data.angle2)) {
                            clone->setAngle1(data.angle1); clone->setAngle2(data.angle2);
                        } else { clone->setAngle2(data.angle2); clone->setAngle1(data.angle1); }
                        if (clone->getAngle1() != data.angle1 || clone->getAngle2() != data.angle2 || !clone->isEllipticArc())
                            return refuse(trim::Refusal::Arithmetic);
                        output = std::move(clone);
                    } else if (sources[i]->rtti() == RS2::EntityArc) {
                        auto clone = std::make_unique<RS_Arc>(*static_cast<const RS_Arc*>(sources[i])); clone->setParent(nullptr);
                        clone->setData(RS_ArcData{data.center, data.majorP.x, data.angle1, data.angle2, data.reversed});
                        output = std::move(clone);
                    } else output = std::make_unique<RS_Arc>(nullptr,
                        RS_ArcData{data.center, data.majorP.x, data.angle1, data.angle2, data.reversed});
                    if (!(output->getLength() > 0) || !std::isfinite(output->getLength())) return refuse(trim::Refusal::Arithmetic);
                } else if (sources[i]->rtti() == RS2::EntityLine) {
                    const auto& fragment = prepared[i].fragments[j];
                    if (fragment.data.degree != 1 || fragment.data.controlPoints.size() != 2) return refuse(trim::Refusal::UnsupportedLayout);
                    output = std::make_unique<RS_Line>(nullptr, fragment.data.controlPoints.front(), fragment.data.controlPoints.back());
                } else {
                    const auto& fragment = prepared[i].fragments[j];
                    auto spline = std::make_unique<RS_Spline>(nullptr, fragment.data);
                    if (!spline->validate() || !spline->size() ||
                        RS_Spline::geometryFingerprint(spline->getData()) != RS_Spline::geometryFingerprint(fragment.data))
                        return refuse(trim::Refusal::Arithmetic);
                    output = std::move(spline);
                }
                output->RS_Entity::operator=(*sources[i]);
                output->setDrwExtData(foreign[i]);
                output->clearDwgProvenance(RS_Entity::Identity);
                output->setOwnerLineage(0); output->setLineage(RS_Entity::newLineage());
                output->setParent(&document); output->calculateBorders();
                if (!LC_EllipseOffsetGeometry::isFinite2D(output->getMin()) ||
                    !LC_EllipseOffsetGeometry::isFinite2D(output->getMax())) return refuse(trim::Refusal::Arithmetic);
                owned.push_back(std::move(output));
            }
        }
        std::vector<const RS_Entity*> roots; roots.reserve(owned.size());
        for (const auto& e : owned) roots.push_back(e.get());
        if (measureOffsetOutput(roots, displayCap).status != LC_OffsetTreeStatus::Ok) return refuse(trim::Refusal::LimitExceeded);
        if (checkCancel()) return refuse(trim::Refusal::Cancelled);
        for (std::size_t i = 0; i < sources.size() && sources[i]; ++i) {
            if (!eligible(sources[i]) || stamp(*sources[i]) != stamps[i] || ctx.entitiesToDelete.contains(sources[i]))
                return refuse(trim::Refusal::UnsupportedLayout);
        }
        if (count > memberCap - std::size_t(ctx.entitiesToAdd.size()) ||
            (both ? 2u : 1u) > memberCap - std::size_t(ctx.entitiesToDelete.size())) return refuse(trim::Refusal::LimitExceeded);
        auto additions = ctx.entitiesToAdd, deletions = ctx.entitiesToDelete;
        additions.reserve(additions.size() + qsizetype(count)); deletions.reserve(deletions.size() + (both ? 2 : 1));
        for (const auto& e : owned) additions.append(e.get());
        deletions.append(&target); if (both) deletions.append(&cutter);
        result.trimmed1 = owned.front().get();
        if (both) result.trimmed2 = owned[sideCount[0]].get();
        std::optional<std::size_t> firstRoot;
        for (const auto& fragment : prepared[0].fragments) {
            const std::array<std::pair<const trim::Endpoint*, RS_Vector>, 2> ends{{
                {&fragment.start, fragment.data.controlPoints.front()}, {&fragment.end, fragment.data.controlPoints.back()}}};
            for (const auto& [end, point] : ends) if (end->rootId) {
                if (!firstRoot) { firstRoot = end->rootId; result.intersection1 = point; }
                else if (end->rootId != firstRoot) result.intersection2 = point;
            }
        }
        // No allocation or user callback after the first swap. The standard
        for (std::size_t j = 0; j < prepared[0].conicFragments.size(); ++j) {
            const auto& fragment = prepared[0].conicFragments[j];
            if (fragment.startRoot) result.intersection1 = owned[j]->getStartpoint();
            if (fragment.endRoot) result.intersection2 = owned[j]->getEndpoint();
        }
        // All typed geometry, attributes and BOTH output sets are complete.
        // document batch is the only publication; no compensating rollback.
        // This is after the final source stamps and typed endpoint getters.
        // Revalidate the complete native root set, not only the last operand.
        // Pointer membership precedes ID/type/value reads through each address.
        for (const auto& input : nativeInputs) if (input.address) {
            const auto reason = input.replacement ? trim::Refusal::UnsupportedLayout : trim::Refusal::UnsupportedCutter;
            if (!member(input.address) || input.address->getId() != input.id ||
                (input.replacement && input.address->isLocked()) || !nativeReady(*input.address) ||
                !input.snapshot->matches(*input.address)) return refuse(reason);
        }
        std::vector<LC_OffsetCurveFinalInput::Input> finalInputs;
        finalInputs.reserve(2);
        for (const auto& input : nativeInputs) if (input.address)
            finalInputs.push_back({input.address, input.snapshot.get(), input.replacement});
        if (document.undoStateEpoch() != admittedUndoEpoch)
            return refuse(trim::Refusal::UnsupportedLayout);
        LC_OffsetCurveFinalInput::validate(document, finalInputs);
        for (const auto& input : finalInputs) if (!input.matches)
            return refuse(input.requireUnlocked ? trim::Refusal::UnsupportedLayout : trim::Refusal::UnsupportedCutter);
        // The atomic token read cannot invalidate the stored seal. Keep this
        // final probe after all validation allocations, immediately before handoff.
        if (checkCancel()) return refuse(trim::Refusal::Cancelled);
        // No operand callback or notification follows.
        ctx.entitiesToAdd.swap(additions); ctx.entitiesToDelete.swap(deletions); ctx.dontSetActiveLayerAndPen();
        for (auto& e : owned) e.release();
        result.result = true; result.cacheRefusal.reset();
        return result;
    } catch (const std::bad_alloc&) { return refuse(trim::Refusal::AllocationFailure); }
}
