/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "lc_offsetworkerkernel.h"
#include "lc_offsetworkertolerance.h"
#include "lc_offsetworkersourcecache.h"

#include "rs_arc.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace req = LC_OffsetWorkerRequest;
namespace result = LC_OffsetWorkerResult;
namespace geo = LC_EllipseOffsetGeometry;
namespace trim = LC_OffsetCacheTrim;
namespace {
bool same(double a, double b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
bool same(const RS_Vector& a, const RS_Vector& b) {
    return same(a.x, b.x) && same(a.y, b.y) && same(a.z, b.z) && a.valid == b.valid;
}
template<class T> bool same(const std::vector<T>& a, const std::vector<T>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) if (!same(a[i], b[i])) return false;
    return true;
}
bool same(const RS_SplineData& a, const RS_SplineData& b) {
    return a.degree == b.degree && a.type == b.type && a.savedOpenType == b.savedOpenType &&
        a.m_closedFlag == b.m_closedFlag && a.m_periodicFlag == b.m_periodicFlag &&
        same(a.controlPoints, b.controlPoints) && same(a.knotslist, b.knotslist) &&
        same(a.weights, b.weights) && same(a.fitPoints, b.fitPoints) && same(a.savedOpenKnots, b.savedOpenKnots) &&
        same(a.fitTolerance, b.fitTolerance) && a.fitTangentsConstrained == b.fitTangentsConstrained &&
        same(a.fitStartTangent, b.fitStartTangent) && same(a.fitEndTangent, b.fitEndTangent);
}
bool sameCacheMetadata(const RS_SplineData& a, const RS_SplineData& b) {
    return a.degree == b.degree && a.type == b.type && a.savedOpenType == b.savedOpenType &&
        a.m_closedFlag == b.m_closedFlag && a.m_periodicFlag == b.m_periodicFlag &&
        same(a.knotslist, b.knotslist) && same(a.weights, b.weights) &&
        same(a.fitPoints, b.fitPoints) && same(a.savedOpenKnots, b.savedOpenKnots) &&
        same(a.fitTolerance, b.fitTolerance) && a.fitTangentsConstrained == b.fitTangentsConstrained &&
        same(a.fitStartTangent, b.fitStartTangent) && same(a.fitEndTangent, b.fitEndTangent);
}
std::uint64_t orderedBits(double value) {
    static_assert(sizeof(double) == sizeof(std::uint64_t), "cache drift policy requires 64-bit double");
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    constexpr std::uint64_t sign = std::uint64_t{1} << 63;
    return (bits & sign) ? ~bits : (bits | sign);
}
bool withinFourUlps(double a, double b) {
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    const auto orderedA = orderedBits(a);
    const auto orderedB = orderedBits(b);
    const auto distance = orderedA < orderedB ? orderedB - orderedA : orderedA - orderedB;
    return distance <= 4;
}
// Regenerated output is the comparison oracle; an admitted serialized net stays
// the geometry used by the opened entity.
bool sameSourceCacheWithinBoundedDrift(const RS_SplineData& saved, const RS_SplineData& expected) {
    if (same(saved, expected)) return true;
    if (!sameCacheMetadata(saved, expected) || saved.controlPoints.size() != expected.controlPoints.size())
        return false;

    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for (const auto& point : expected.controlPoints) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y)) return false;
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
    const double scale = std::hypot(maxX - minX, maxY - minY);
    if (!std::isfinite(scale) || scale <= 0.0) return false;
    const double maximumDisplacement = 8.0 * std::numeric_limits<double>::epsilon() * scale;

    for (std::size_t i = 0; i < saved.controlPoints.size(); ++i) {
        const auto& actual = saved.controlPoints[i];
        const auto& canonical = expected.controlPoints[i];
        if (actual.valid != canonical.valid || !same(actual.z, canonical.z) ||
            !withinFourUlps(actual.x, canonical.x) || !withinFourUlps(actual.y, canonical.y))
            return false;
        const double dx = actual.x - canonical.x;
        const double dy = actual.y - canonical.y;
        if (!std::isfinite(dx) || !std::isfinite(dy) ||
            std::hypot(dx, dy) > maximumDisplacement) return false;
    }
    return true;
}
result::Curve value(const LC_OffsetCurve& curve) {
    return {curve.getData(), curve.definition(), curve.checkedWorldTolerance(),
        curve.cacheFormsClosedChain(), curve.cachedDefinitionGrips(), curve.getMiddlePoint()};
}
bool ordinarySpline(const RS_SplineData& data, std::size_t spanLimit = kDefaultOffsetCubicPiecesPerSource) {
    const auto degree = data.degree;
    const auto controls = data.controlPoints.size();
    if (data.fitTangentsConstrained || (degree != 1 && degree != 3) || controls < degree + 1 || controls > 16384 ||
        (controls - 1) % degree || data.knotslist.size() != controls + degree + 1 ||
        data.weights.size() != controls || data.type != RS_SplineData::SplineType::ClampedOpen ||
        data.savedOpenType != data.type || !data.fitPoints.empty() || !data.savedOpenKnots.empty()) return false;
    for (const auto& point : data.controlPoints) if (!geo::isFinite2D(point)) return false;
    for (double weight : data.weights) if (weight != 1) return false;
    const auto spans = (controls - 1) / degree;
    if (spans > spanLimit) return false;
    std::size_t index = 0;
    double previous = 0;
    for (std::size_t k = 0; k <= spans; ++k) {
        const double knot = data.knotslist[index];
        if (!std::isfinite(knot) || (k && !(previous < knot))) return false;
        const auto multiplicity = k == 0 || k == spans ? degree + 1 : degree;
        for (std::size_t j = 0; j < multiplicity; ++j) if (data.knotslist[index++] != knot) return false;
        previous = knot;
    }
    return true;
}
void ordinary(result::Native& output, const LC_OffsetCurveCreateResult& made,
              const LC_OffsetSourceBudget& limits) {
    if (!made.ordinaryComplete) return;
    output.ordinaryUsage = made.ordinaryUsage;
    output.ordinaryStatus = result::OrdinaryStatus::Complete;
    output.ordinary.reserve(made.ordinary.size());
    const auto hard = makeDefaultOffsetSourceBudget();
    const auto spanCap = std::min(limits.maxCubicPieces, hard.maxCubicPieces);
    std::size_t spans = 0, controls = 0, knots = 0;
    for (const auto& entity : made.ordinary) {
        std::optional<req::Cutter> item;
        std::size_t itemSpans = 0, itemControls = 0, itemKnots = 0;
        if (const auto* line = dynamic_cast<const RS_Line*>(entity.get())) {
            const req::Segment data{line->getStartpoint(), line->getEndpoint()};
            if (geo::isFinite2D(data.start) && geo::isFinite2D(data.end)) {
                item = data; itemSpans = 1; itemControls = 2;
            }
        } else if (const auto* spline = dynamic_cast<const RS_Spline*>(entity.get())) {
            if (ordinarySpline(spline->getData())) {
                const auto& data = spline->getData();
                item = data; itemSpans = (data.controlPoints.size() - 1) / data.degree;
                itemControls = data.controlPoints.size(); itemKnots = data.knotslist.size();
            }
        }
        if (!item || itemSpans > spanCap - spans || itemControls > 16384 - controls ||
            itemKnots > 32768 - knots) {
            // Never publish a supported prefix of a producer's complete output.
            output.ordinary.clear();
            output.ordinaryStatus = result::OrdinaryStatus::Unsupported;
            return;
        }
        spans += itemSpans; controls += itemControls; knots += itemKnots;
        output.ordinary.push_back(std::move(*item));
    }
}
struct Snapshot {
    LC_OffsetWorkerKernel::Trace& trace;
    const LC_OffsetCurveEditResult& observed;
    ~Snapshot() { trace.checkWork = observed.checkWork; trace.throughWork = observed.throughWork; }
};

class RawEllipse final : public RS_Ellipse {
public:
    explicit RawEllipse(const RS_EllipseData& data) { m_data = data; }
};
class RawCircle final : public RS_Circle {
public:
    explicit RawCircle(const RS_CircleData& data) { m_data = data; }
};

bool translateCutter(req::Cutter& cutter, const RS_Vector& offset) {
    return std::visit([&](auto& data) {
        using T = std::decay_t<decltype(data)>;
        const auto translate = [&](RS_Vector& point) {
            point.x += offset.x;
            point.y += offset.y;
        };
        if constexpr (std::is_same_v<T, req::Segment>) {
            translate(data.start);
            translate(data.end);
            return geo::isFinite2D(data.start) && geo::isFinite2D(data.end);
        } else if constexpr (std::is_same_v<T, RS_SplineData>) {
            for (RS_Vector& point : data.controlPoints) translate(point);
            for (RS_Vector& point : data.fitPoints) translate(point);
            return std::all_of(data.controlPoints.begin(), data.controlPoints.end(), geo::isFinite2D) &&
                   std::all_of(data.fitPoints.begin(), data.fitPoints.end(), geo::isFinite2D);
        }
        return true;
    }, cutter);
}

std::unique_ptr<RS_Entity> cutter(const req::Cutter& input) {
    return std::visit([](const auto& data) -> std::unique_ptr<RS_Entity> {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, req::Segment>)
            return std::make_unique<RS_Line>(nullptr, data.start, data.end);
        else if constexpr (std::is_same_v<T, RS_ArcData>) {
            auto shell = std::make_unique<RS_Arc>();
            shell->getData() = data;
            return shell;
        }
        else if constexpr (std::is_same_v<T, RS_CircleData>)
            return std::make_unique<RawCircle>(data);
        else if constexpr (std::is_same_v<T, RS_EllipseData>)
            return std::make_unique<RawEllipse>(data);
        else {
            // This private adapter is never drawn. Assign the original value
            // AFTER constructing an empty ordinary shell, so update() cannot
            // repair untrusted knots/weights before trim's own admission.
            auto shell = std::make_unique<RS_Spline>(nullptr, RS_SplineData{});
            shell->getData() = data;
            return shell;
        }
    }, input);
}
}

result::Native LC_OffsetWorkerKernel::generate(const req::Generate& input, Trace& trace) {
    const RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    result::Native output;
    const Snapshot observed{trace, output};
    // runEngine normalizes the raw basis before any ellipse constructor.
    trace.nativePrepareEntered = true;
    auto made = LC_OffsetCurve::runEngine(attributes, input.definition, input.limits);
    static_cast<LC_OffsetCurveEditResult&>(output) = made;
    output.attemptedOutputUsage = made.attemptedOutputUsage;
    output.attemptedDeepCountComplete = made.attemptedDeepCountComplete;
    output.outputUsage = made.outputUsage;
    output.sampleUnits = made.sampleUnits;
    trace.checkEntered = made.checkReason.has_value();
    if (!made) {
        ordinary(output, made, input.limits.outputBudget);
        return output;
    }
    if (made && input.throughPoint) {
        trace.throughEntered = true;
        if (!LC_OffsetCurve::checkThrough(*made.entity, *input.throughPoint, input.limits.checkLimits,
                                         output.checkWork, output.throughWork)) {
            output.refusal = LC_OffsetCurveRefusal::ThroughNotOnCache;
            output.changed = false;
            return output;
        }
    }
    if (made) output.curve = value(*made.entity);
    return output;
}

result::Native LC_OffsetWorkerKernel::generateSource(const req::GenerateSource& input, Trace& trace) {
    result::Native output;
    output.refusal = LC_OffsetCurveRefusal::InvalidInput;
    if (!input.definition.isWellFormedForGeneration()) return output;

    LC_OffsetSourceDefinition definition = input.definition;
    RS_Vector outputTranslation{0, 0};
    std::unique_ptr<RS_Entity> source;
    // Replay Modify Offset in its original frame, including its own localization rules.
    if (definition.trimmed) source = definition.source.makeEntity();
    else if (auto* ellipse = std::get_if<RS_EllipseData>(&definition.source.value)) {
        // Keep offset predicates and approximation independent of large world coordinates.
        outputTranslation = {ellipse->center.x, ellipse->center.y};
        ellipse->center.x = 0.0;
        ellipse->center.y = 0.0;
    }
    else if (auto* hyperbola = std::get_if<LC_HyperbolaData>(&definition.source.value)) {
        outputTranslation = {hyperbola->center.x, hyperbola->center.y};
        hyperbola->center.x = 0.0;
        hyperbola->center.y = 0.0;
    }
    else if (auto* parabola = std::get_if<LC_ParabolaData>(&definition.source.value)) {
        outputTranslation = parabola->m_controlPoints.front();
        auto points = parabola->m_controlPoints;
        for (auto& point : points) {
            point.x -= outputTranslation.x;
            point.y -= outputTranslation.y;
        }
        *parabola = LC_ParabolaData{points};
    }
    else if (auto* fitPoints = std::get_if<LC_SplinePointsData>(&definition.source.value)) {
        const RS_Vector* origin = nullptr;
        if (fitPoints->useControlPoints && !fitPoints->controlPoints.empty())
            origin = &fitPoints->controlPoints.front();
        else if (!fitPoints->splinePoints.empty())
            origin = &fitPoints->splinePoints.front();
        else if (!fitPoints->controlPoints.empty())
            origin = &fitPoints->controlPoints.front();
        if (origin) {
            outputTranslation = {origin->x, origin->y};
            const auto localize = [&](std::vector<RS_Vector>& points) {
                for (RS_Vector& point : points) {
                    point.x -= outputTranslation.x;
                    point.y -= outputTranslation.y;
                }
            };
            localize(fitPoints->splinePoints);
            localize(fitPoints->controlPoints);
        }
    }
    else if (auto* polyline = std::get_if<LC_OffsetPolylineData>(&definition.source.value)) {
        outputTranslation = polyline->startpoint;
        // Validate and construct in the original frame first. Rechecking
        // rounded arc joins after translation to the local frame would apply
        // a smaller coordinate-relative tolerance and can reject valid input.
        source = definition.source.makeGenerationEntity();
        if (!source) return output;
        const auto* polylineEntity = dynamic_cast<const RS_Polyline*>(source.get());
        bool hasCircularSegments = false;
        if (polylineEntity != nullptr) {
            for (const RS_Entity* child : *polylineEntity) {
                hasCircularSegments = hasCircularSegments || dynamic_cast<const RS_Arc*>(child) != nullptr;
            }
        }
        if (hasCircularSegments && LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *source)) {
            // RegionBoundary performs its own bounded local-frame evaluation
            // for large-origin crossing polylines. Keep the original frame
            // here so its routing decision matches direct-engine callers.
            outputTranslation = {0.0, 0.0};
        } else {
            source->move({-outputTranslation.x, -outputTranslation.y});
        }
    }

    if (!source) source = definition.source.makeGenerationEntity();
    if (!source) return output;
    const double magnitude = std::abs(definition.signedDistance);
    if (!std::isfinite(magnitude) || magnitude <= RS_TOLERANCE) {
        output.refusal = LC_OffsetCurveRefusal::TooSmall;
        return output;
    }

    const auto optionsValue = LC_OffsetWorkerTolerance::directOptions(definition, *source);
    if (!optionsValue) return output;
    LC_CurveOffsetOptions options = *optionsValue;
    if (input.limits.maxSamples) options.maxSamples = input.limits.maxSamples;
    if (input.limits.maxIntersectionPairs)
        options.maxIntersectionPairs = input.limits.maxIntersectionPairs;
    options.maxOutputBranches = std::min(options.maxOutputBranches,
        input.limits.outputBudget.maxOutputEntities);
    const bool selfIntersectingPolyline =
        LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *source);
    const LC_CurveOffsetSide side = options.mode == LC_CurveOffsetMode::RegionBoundary
        ? (selfIntersectingPolyline && definition.signedDistance < 0.0
               ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left)
        : definition.signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;

    trace.nativePrepareEntered = true;
    output.engineRuns = 1;
    LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(side, magnitude), options,
        input.limits.outputBudget);
    output.engineStatus = geometry.status;
    output.sampleUnits = geometry.exactSamples;
    if (geometry.status != LC_CurveOffsetStatus::Ok) {
        output.refusal = LC_OffsetCurveRefusal::Engine;
        return output;
    }

    LC_CurveOffsetMaterializationResult materialized = LC_CurveOffset::materializeBranches(
        *source, geometry, options, input.limits.outputBudget);
    output.engineStatus = materialized.status;
    output.sampleUnits = materialized.sampleUnits;
    output.attemptedOutputUsage = materialized.attemptedOutputUsage;
    output.attemptedDeepCountComplete = materialized.attemptedDeepCountComplete;
    if (materialized.status != LC_CurveOffsetStatus::Ok) {
        output.outputUsage = {};
        output.refusal = LC_OffsetCurveRefusal::Engine;
        return output;
    }

    if (definition.cacheReversed) {
        for (auto& entity : materialized.entities) entity->revertDirection();
        std::reverse(materialized.entities.begin(), materialized.entities.end());
    }
    output.ordinaryStatus = result::OrdinaryStatus::Complete;
    output.outputUsage = materialized.usage;
    output.ordinaryUsage = materialized.usage;
    output.ordinary.reserve(materialized.entities.size());
    for (const auto& entity : materialized.entities) {
        if (const auto* line = dynamic_cast<const RS_Line*>(entity.get())) {
            output.ordinary.emplace_back(req::Segment{line->getStartpoint(), line->getEndpoint()});
        } else if (const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                   spline && ordinarySpline(spline->getData())) {
            output.ordinary.emplace_back(spline->getData());
            // Reversing an ordinary spline negates even its unused zero fit
            // tangents. Keep their canonical representation for exact replay.
            if (definition.cacheReversed) std::get<RS_SplineData>(output.ordinary.back()).clearFitTangents();
        } else {
            output.ordinary.clear();
            output.ordinaryStatus = result::OrdinaryStatus::Unsupported;
            output.ordinaryUsage = {};
            output.outputUsage = {};
            output.refusal = LC_OffsetCurveRefusal::NotCacheRepresentable;
            return output;
        }
        if (!translateCutter(output.ordinary.back(), outputTranslation)) {
            output.ordinary.clear();
            output.ordinaryStatus = result::OrdinaryStatus::Unsupported;
            output.ordinaryUsage = {};
            output.outputUsage = {};
            output.refusal = LC_OffsetCurveRefusal::NotCacheRepresentable;
            return output;
        }
    }
    output.refusal = materialized.entities.empty()
        ? LC_OffsetCurveRefusal::NothingLeft : LC_OffsetCurveRefusal::NotCacheRepresentable;
    trace.computationCompleted = true;
    return output;
}

result::Native LC_OffsetWorkerKernel::validateSourceCache(const req::ValidateSourceCache& input, Trace& trace) {
    result::Native output;
    output.refusal = LC_OffsetCurveRefusal::NotCacheRepresentable;
    const auto generated = generateSource(req::GenerateSource{input.definition, input.limits}, trace);
    output.engineRuns = generated.engineRuns;
    output.engineStatus = generated.engineStatus;
    output.sampleUnits = generated.sampleUnits;
    output.attemptedOutputUsage = generated.attemptedOutputUsage;
    output.attemptedDeepCountComplete = generated.attemptedDeepCountComplete;
    if (generated.engineStatus != LC_CurveOffsetStatus::Ok ||
        generated.ordinaryStatus != result::OrdinaryStatus::Complete)
        return output;

    RS_SplineData expected;
    if (!LC_OffsetWorkerSourceCache::combine(generated.ordinary, expected)) return output;

    if (!sameSourceCacheWithinBoundedDrift(input.cache, expected)) return output;
    RS_Spline checked{nullptr, input.cache};
    if (!checked.validate() || !same(checked.getData(), input.cache)) return output;
    output.refusal = LC_OffsetCurveRefusal::None;
    output.changed = true;
    output.ordinaryStatus = result::OrdinaryStatus::None;
    output.ordinary.clear();
    output.ordinaryUsage = {};
    output.outputUsage = {};
    trace.computationCompleted = true;
    return output;
}

result::Native LC_OffsetWorkerKernel::validate(const req::ValidateCache& input, Trace& trace) {
    result::Native output;
    const Snapshot observed{trace, output};
    auto definition = input.definition;
    if (!geo::normaliseBasis(definition.basis)) return output;
    geo::WorkBudget budget{input.limits};
    trace.checkEntered = true;
    LC_OffsetCheckResult checked;
    try { checked = geo::checkCache(input.cache, definition, input.worldTolerance, budget); }
    catch (...) { output.checkWork = budget.consumed(); throw; }
    output.checkWork = checked.work;
    output.checkReason = checked.reason;
    output.refusal = LC_OffsetCurveRefusal::CheckFailed;
    if (!checked) return output;

    // Only a successful C result reaches the private native constructor. The
    // proof stays in this process; no pointer/issuer is serialized to the GUI.
    output.refusal = LC_OffsetCurveRefusal::NotCacheRepresentable;
    const auto display = RS_Spline::displayEntityUpperBound(input.cache);
    if (!display || *display > makeDefaultOffsetSourceBudget().maxDeepEntities) return output;
    const RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    std::unique_ptr<LC_OffsetCurve> native{new LC_OffsetCurve(attributes, input.cache, definition,
        input.worldTolerance, *checked.analysis, LC_OffsetCurve::ValidatedCache{})};
    if (!native->validate() || !same(input.cache, native->getData()) ||
        native->cachedDefinitionGrips().empty() || !geo::isFinite2D(native->getMiddlePoint()) ||
        !native->hasEditableDefinition()) return output;
    output.curve = value(*native);
    output.refusal = LC_OffsetCurveRefusal::None;
    output.changed = true;
    return output;
}

result::Native LC_OffsetWorkerKernel::checkThrough(const req::CheckThrough& input, Trace& trace) {
    result::Native output;
    const Snapshot observed{trace, output};
    auto definition = input.definition;
    if (!std::isfinite(input.worldTolerance) || input.worldTolerance <= 0 || !geo::normaliseBasis(definition.basis))
        return output;
    trace.throughEntered = true;
    output.refusal = LC_OffsetCurve::checkThroughCache(input.cache, input.worldTolerance, input.point, input.limits, output.throughWork)
        ? LC_OffsetCurveRefusal::None
        : LC_OffsetCurveRefusal::ThroughNotOnCache;
    return output;
}

result::Produced LC_OffsetWorkerKernel::produce(const req::Produce& input, Trace& trace, const LC_OffsetPreviewSnapshot* seed) {
    // Empty shells first: no update()/constructor may repair the transported raw arrays.
    class ProduceEllipse final : public RS_Ellipse {
    public:
        explicit ProduceEllipse(const req::Produce& in) {
            m_data = std::get<RS_EllipseData>(in.source);
            m_minV = in.minimum.value_or(RS_Vector{false});
            m_maxV = in.maximum.value_or(RS_Vector{false});
        }
    };
    class ProduceSpline final : public RS_Spline {
    public:
        explicit ProduceSpline(const req::Produce& in) : RS_Spline(nullptr, RS_SplineData{}) {
            getData() = std::get<RS_SplineData>(in.source);
            m_minV = in.minimum.value_or(RS_Vector{false});
            m_maxV = in.maximum.value_or(RS_Vector{false});
        }
    };
    std::unique_ptr<RS_Entity> source;
    if (input.source.index() == 0)
        source = std::make_unique<ProduceEllipse>(input);
    else if (input.source.index() == 1)
        source = std::make_unique<ProduceSpline>(input);
    else {
        const auto& geometry = std::get<LC_OffsetSourceGeometry>(input.source);
        source = input.mode == LC_OffsetMode::Area ? geometry.makeGenerationEntity() : geometry.makeEntity();
    }
    if (!source)
        throw std::logic_error("Invalid typed offset source");
    LC_OffsetPreviewCache cache;
    if (seed && !cache.restore(source.get(), *seed))
        throw std::logic_error("Invalid ordinary preview cache");
    RS_OffsetData data;
    data.coord = input.coordinate;
    data.sideFallback = input.fallback.value_or(RS_Vector{false});
    data.distance = input.distance;
    data.number = input.copies;
    data.multipleCopies = true;
    data.asOffsetCurve = input.asOffsetCurve;
    data.mode = input.mode;
    data.fillRule = input.fillRule;
    data.join = input.join;
    data.keepOriginals = true;
    LC_OffsetSourceOutcome observed;
    observed.copiesRequested = input.copies;
    std::vector<std::unique_ptr<RS_Entity>> roots;
    bool finite = true;
    for (int i = 1; i <= input.copies; ++i) finite &= std::isfinite(double(i) * input.distance);
    if (!finite || !isValidOffsetBudget(input.limits.perSource))
        observed.status = LC_OffsetSourceStatus::OffsetFailed;
    else if (std::abs(input.distance) <= RS_TOLERANCE) {
        observed.status = LC_OffsetSourceStatus::OffsetFailed; observed.detail = LC_OffsetFailureDetail::InvalidDistance;
    } else if (!input.limits.maxDeepEntitiesPerRequest)
        observed.status = LC_OffsetSourceStatus::LimitExceeded;
    else observed.status = RS_Modification::prepareOffsetSource(data, *source, input.preview,
        input.limits, input.limits.maxDeepEntitiesPerRequest, input.context, roots, observed, seed ? &cache : nullptr);
    result::Produced output;
    auto& s = output.source;
    s.status = observed.status; s.engineStatus = observed.engineStatus; s.detail = observed.detail;
    s.stoppedBy = observed.stoppedBy; s.usage = observed.usage; s.copiesMade = observed.copiesMade;
    s.copiesRequested = observed.copiesRequested; s.sourceRemoved = observed.sourceRemoved;
    s.copiesKeptPlain = observed.copiesKeptPlain; s.rebaseEngineRuns = observed.rebaseEngineRuns;
    s.cacheEngineRuns = observed.cacheEngineRuns; s.reusedCacheCopies = observed.reusedCacheCopies;
    s.sampleUnits = observed.sampleUnits; s.intersectionPairAllowance = observed.intersectionPairAllowance;
    s.attemptedOutputUsage = observed.attemptedOutputUsage; s.attemptedDeepCountComplete = observed.attemptedDeepCountComplete;
    s.adoptionAttempts = observed.adoptionAttempts; s.adoptionCheckWork = observed.adoptionCheckWork;
    s.resolvedSide = observed.resolvedSide;
    output.copyOutputCounts = std::move(observed.copyOutputCounts);
    output.keptPlain = std::move(observed.keptPlain); output.rebases = std::move(observed.rebases);
    output.reusedCopies = std::move(observed.reusedCopies);
    if (seed) {
        auto snapshot = cache.snapshot(source.get());
        if (!snapshot) throw std::overflow_error("Ordinary preview cache exceeds transport bounds");
        output.previewCache = std::move(*snapshot);
    }
    trace.checkWork = s.adoptionCheckWork;
    for (const auto& r : output.rebases) {
        trace.checkWork.cacheSpans += r.checkWork.cacheSpans; trace.checkWork.vertices += r.checkWork.vertices;
        trace.checkWork.distancePairs += r.checkWork.distancePairs;
        trace.checkWork.orderingComparisons += r.checkWork.orderingComparisons;
        trace.checkWork.deepest = std::max(trace.checkWork.deepest, r.checkWork.deepest);
    }
    trace.checkEntered = trace.checkWork.cacheSpans || trace.checkWork.vertices ||
        trace.checkWork.distancePairs || trace.checkWork.orderingComparisons || trace.checkWork.deepest;
    trace.nativePrepareEntered = s.rebaseEngineRuns || s.adoptionAttempts;
    if (s.status == LC_OffsetSourceStatus::Succeeded) output.outputStatus = result::OrdinaryStatus::Unsupported;
    // This checks diagnostics/grouping even when no output representation can be transported.
    const auto admitted = [&] {
        return seed ? result::admittedProduced(output, input, *seed) :
            result::admittedProduced(output, input);
    };
    if (!admitted()) throw std::logic_error("Invalid source preparation receipt");
    if (s.status != LC_OffsetSourceStatus::Succeeded) return output;
    if (roots.size() != s.usage.outputEntities) throw std::logic_error("Invalid source output grouping");
    const auto spanCap = output.storedSpanLimit(input);
    std::size_t spans = 0, controls = 0, knots = 0;
    const auto take = [](std::size_t& total, std::size_t n, std::size_t cap) {
        if (total > cap || n > cap - total) return false;
        total += n; return true;
    };
    output.outputs.reserve(roots.size());
    for (const auto& entity : roots) {
        std::size_t n = 0, c = 0, k = 0;
        const auto* native = dynamic_cast<const LC_OffsetCurve*>(entity.get());
        const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
        const auto* line = dynamic_cast<const RS_Line*>(entity.get());
        std::optional<LC_OffsetSourceGeometry> typed;
        bool supported = false;
        if (spline && ordinarySpline(spline->getData(), spanCap)) {
            const auto& raw = spline->getData();
            n = (raw.controlPoints.size() - 1) / raw.degree; c = raw.controlPoints.size(); k = raw.knotslist.size();
            supported = !native || (native->hasEditableDefinition() &&
                !native->cachedDefinitionGrips().empty() && native->cachedDefinitionGrips().size() <= 256);
        } else if (line) {
            n = 1; c = 2;
            supported = geo::isFinite2D(line->getStartpoint()) && geo::isFinite2D(line->getEndpoint());
        } else {
            std::optional<LC_OffsetSourceGeometry> value;
            if (const auto* arc = dynamic_cast<const RS_Arc*>(entity.get())) {
                value.emplace(LC_OffsetSourceGeometry{arc->getData()});
            } else if (const auto* circle = dynamic_cast<const RS_Circle*>(entity.get())) {
                value.emplace(LC_OffsetSourceGeometry{circle->getData()});
            } else if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity.get())) {
                LC_OffsetPolylineData data;
                data.startpoint = polyline->getStartpoint();
                data.endpoint = polyline->getEndpoint();
                data.closed = polyline->isClosed();
                data.segments.reserve(polyline->size());
                bool valid = true;
                for (const RS_Entity* child : *polyline) {
                    if (const auto* segmentLine = dynamic_cast<const RS_Line*>(child))
                        data.segments.emplace_back(segmentLine->getData());
                    else if (const auto* segmentArc = dynamic_cast<const RS_Arc*>(child))
                        data.segments.emplace_back(segmentArc->getData());
                    else {
                        valid = false;
                        break;
                    }
                }
                if (valid) value.emplace(LC_OffsetSourceGeometry{std::move(data)});
            }
            if (value && value->isWellFormedOutput()) {
                using Kind = LC_OffsetSourceGeometry::Kind;
                const auto kind = value->kind();
                if (kind == Kind::Arc || kind == Kind::Circle || kind == Kind::Polyline) {
                    if (kind == Kind::Polyline) {
                        const auto& polyline = std::get<LC_OffsetPolylineData>(value->value);
                        n = polyline.segments.size();
                        for (const auto& segment : polyline.segments)
                            if (std::holds_alternative<RS_LineData>(segment)) c += 2;
                    } else n = 1;
                    typed = std::move(value);
                    supported = true;
                }
            }
        }
        if (!supported || !take(spans, n, spanCap) || !take(controls, c, 16384) || !take(knots, k, 32768)) {
            output.outputs.clear(); return output;
        }
        if (native) output.outputs.emplace_back(value(*native));
        else if (spline) output.outputs.emplace_back(spline->getData());
        else if (line) output.outputs.emplace_back(req::Segment{line->getStartpoint(), line->getEndpoint()});
        else output.outputs.emplace_back(std::move(*typed));
    }
    output.outputStatus = result::OrdinaryStatus::Complete;
    if (!admitted()) {
        output.outputs.clear(); output.outputStatus = result::OrdinaryStatus::Unsupported;
    }
    return output;
}

result::Reply LC_OffsetWorkerKernel::run(const req::Request& input, Trace* observed) noexcept {
    Trace local;
    Trace& trace = observed ? *observed : local;
    trace = {};
    result::Reply reply;
    reply.token = input.token;
    reply.operation = input.operation.index();
    try {
        if (!req::admitted(input)) return reply;
        switch (input.operation.index()) {
        case 0: reply.result = generate(std::get<req::Generate>(input.operation), trace); break;
        case 1: reply.result = validate(std::get<req::ValidateCache>(input.operation), trace); break;
        case 2: {
            const auto& op = std::get<req::TrimCache>(input.operation);
            auto operand = cutter(op.cutter);
            trace.trimEntered = true;
            reply.result = trim::prepare(op.cache, *operand, op.pick, op.limits, {}, &trace.trimWork);
            break;
        }
        case 3: {
            const auto& op = std::get<req::TrimConic>(input.operation);
            auto operand = cutter(op.conic);
            trace.trimEntered = true;
            reply.result = trim::prepareConic(op.cache, *operand, op.conicPick, op.cachePick,
                                             op.limits, {}, &trace.trimWork);
            break;
        }
        case 4: reply.result = checkThrough(std::get<req::CheckThrough>(input.operation), trace); break;
        case 5: reply.result = produce(std::get<req::Produce>(input.operation), trace); break;
        case 6: {
            const auto& cached = std::get<req::CachedProduce>(input.operation);
            reply.result = produce(cached.produce, trace, &cached.cache); break;
        }
        case 7: reply.result = generateSource(std::get<req::GenerateSource>(input.operation), trace); break;
        case 8: reply.result = validateSourceCache(std::get<req::ValidateSourceCache>(input.operation), trace); break;
        default: return reply;
        }
        trace.computationCompleted = true;
        reply.failure = result::Failure::None;
    } catch (const std::bad_alloc&) {
        reply.result = std::monostate{};
        reply.failure = result::Failure::AllocationFailure;
    } catch (...) {
        reply.result = std::monostate{};
        reply.failure = result::Failure::InternalFailure;
    }
    return reply;
}
