/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Typed source generation and its independent geometry checks.

#include "lc_offsetworkerkernel_fixture.h"

#include <initializer_list>

namespace {
const result::Native& requireSourceOutput(const result::Reply& reply) {
    const auto& generated = native(reply, 7);
    INFO("engine=" << (generated.engineStatus ? int(*generated.engineStatus) : -1)
         << " ordinary=" << int(generated.ordinaryStatus)
         << " refusal=" << int(generated.refusal));
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    return generated;
}

const RS_SplineData& requireSplineCache(const result::Reply& reply) {
    const auto& generated = requireSourceOutput(reply);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
    return std::get<RS_SplineData>(generated.ordinary.front());
}

void checkAdmittedReply(const result::Reply& reply) {
    const auto& validated = native(reply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
}

void checkCacheAdmission(const LC_OffsetSourceDefinition& definition, const RS_SplineData& cache) {
    checkAdmittedReply(LC_OffsetWorkerKernel::run(
        {token, req::ValidateSourceCache{cache, definition, {}}}));
}

void checkTangentSource(const LC_OffsetSourceGeometry& geometry) {
    const LC_OffsetSourceDefinition definition{geometry, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = requireSourceOutput(reply);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));
    checkCacheAdmission(definition, std::get<RS_SplineData>(generated.ordinary.front()));
}

void checkInvalidTangents(const LC_OffsetSourceGeometry& geometry) {
    const LC_OffsetSourceDefinition definition{geometry, .05, 1e-4, false};
    const auto reply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{definition, {}}});
    const auto& refused = native(reply, 7);
    CHECK(refused.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(refused.ordinary.empty());
    CHECK_FALSE(refused.changed);
}

void sampleFitPoints(RS_SplineData& data) {
    RS_Spline evaluator{nullptr, data};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(evaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        data.fitPoints.push_back(jet.point);
    }
}

RS_SplineData highDegreeSpline(std::size_t degree, std::initializer_list<double> interiorKnots = {}) {
    RS_SplineData data;
    data.degree = degree;
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.savedOpenType = data.type;
    const auto lastControl = degree + interiorKnots.size();
    for (std::size_t i = 0; i <= lastControl; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(lastControl);
        data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
        data.weights.push_back(0.75 + 0.5 * t);
    }
    data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
    data.knotslist.insert(data.knotslist.end(), interiorKnots);
    data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
    return data;
}

std::vector<RS_SplineData> ordinarySplines(const result::Native& generated, const char* context) {
    std::vector<RS_SplineData> outputSplines;
    for (const auto& output : generated.ordinary) {
        if (const auto* spline = std::get_if<RS_SplineData>(&output)) {
            outputSplines.push_back(*spline);
        } else if (const auto* segment = std::get_if<req::Segment>(&output)) {
            auto line = lineCache();
            line.controlPoints = {segment->start, segment->end};
            outputSplines.push_back(std::move(line));
        } else {
            FAIL("unsupported ordinary output for " << context);
        }
    }
    return outputSplines;
}

void checkOracleDistance(const LC_OffsetSourceDefinition& definition, const RS_Spline& source,
                         const std::optional<double>& oracleDistance) {
    REQUIRE(oracleDistance);
    const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(tolerance);
    CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
    CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);
}

void checkHighDegreeCache(const RS_SplineData& data, const RS_Spline& source,
                          const LC_OffsetSourceDefinition& definition) {
    const auto reply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{definition, {}}});
    const auto& cache = requireSplineCache(reply);
    CHECK((cache.degree == 1 || cache.degree == 3));
    checkOracleDistance(definition, source,
        maximumOracleOffsetDistance(data, cache, definition.signedDistance));
    checkCacheAdmission(definition, cache);
}
} // namespace

TEST_CASE("Area circles preserve exact picks and stop at the first collapsed radius",
          "[lc-offsetcurve][worker-kernel][produce][area][closed]") {
    const auto center = GENERATE(RS_Vector{0, 0}, RS_Vector{1e9, -1e9});
    CAPTURE(center);
    RS_Circle source{nullptr, RS_CircleData{center, 2}};
    req::Produce op;
    op.mode = LC_OffsetMode::Area;
    op.source = LC_OffsetSourceGeometry{source.getData()};
    op.distance = 1.;
    op.coordinate = center + RS_Vector{2, 0};
    const auto ambiguous = seriesParity(source, op);
    CHECK(ambiguous.source.engineStatus == LC_CurveOffsetStatus::AmbiguousSide);
    op.fallback = center + RS_Vector{1.75, 0};
    op.copies = 3;
    const auto inset = seriesParity(source, op);
    REQUIRE(inset.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(inset.source.stoppedBy == LC_OffsetSourceStatus::Vanished);
    CHECK(inset.source.copiesMade == 1);
    CHECK_FALSE(inset.source.resolvedSide);
    CHECK(inset.source.cacheEngineRuns == 0);
    REQUIRE(inset.outputs.size() == 1);
    CHECK(std::get<RS_CircleData>(std::get<LC_OffsetSourceGeometry>(inset.outputs[0]).value).radius == 1.);
    auto limited = op;
    limited.limits.maxDeepEntitiesPerRequest = 1;
    const auto exhausted = seriesParity(source, limited);
    CHECK(exhausted.source.status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(exhausted.outputs.empty());
    limited.copies = 1;
    CHECK(seriesParity(source, limited).source.status == LC_OffsetSourceStatus::Succeeded);
    op.distance = 3.;
    CHECK(seriesParity(source, op).source.status == LC_OffsetSourceStatus::Vanished);
    op.distance = 1.;
    // An unambiguous outside pick takes precedence over the inside fallback.
    op.coordinate = center + RS_Vector{2.25, 0};
    const auto growth = seriesParity(source, op);
    REQUIRE(growth.outputs.size() == 3);
    for (std::size_t i = 0; i < growth.outputs.size(); ++i) {
        const auto& circle = std::get<RS_CircleData>(std::get<LC_OffsetSourceGeometry>(growth.outputs[i]).value);
        CHECK(circle.radius == 3. + i);
    }
    op.limits.maxDeepEntitiesPerRequest = 2;
    CHECK(seriesParity(source, op).source.status == LC_OffsetSourceStatus::LimitExceeded);
}

TEST_CASE("Area spline production preserves the inner loop only with EvenOdd growth",
          "[lc-offsetcurve][worker-kernel][produce][area][closed]") {
    RS_Spline source{nullptr, RS_SplineData{3, false}};
    for (int i = 0; i < 16; ++i) {
        const double angle = 2. * M_PI * i / 16.;
        const double radius = 10. + 22. * std::cos(angle);
        source.addControlPoint({radius * std::cos(angle), radius * std::sin(angle)});
    }
    source.setClosed(true);
    const auto geometry = LC_OffsetSourceGeometry::captureForGeneration(source);
    REQUIRE(geometry);
    req::Produce op;
    op.mode = LC_OffsetMode::Area;
    op.source = *geometry;
    op.distance = 1.;
    op.coordinate = {40, 0};
    for (auto rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        op.fillRule = rule;
        const auto value = seriesParity(source, op);
        REQUIRE(value.source.status == LC_OffsetSourceStatus::Succeeded);
        CHECK(value.source.resolvedSide == LC_CurveOffsetSide::Right);
        REQUIRE(value.outputs.size() == (rule == LC_CurveFillRule::NonZero ? 1u : 2u));
        for (const auto& output : value.outputs) CHECK(std::holds_alternative<RS_SplineData>(output));
    }
}

TEST_CASE("offset worker op7 generates and transports a typed source without cache authority",
          "[lc-offsetcurve][worker-kernel][source-generation]") {
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData points{false, false};
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    RS_SplineData degreeOne{1, false};
    degreeOne.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    degreeOne.knotslist = {0, 0, .5, 1, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30},
                                   RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setClosed(true);
    auto wrapped = periodic.getData();
    wrapped.weights.clear();
    const double pi = std::acos(-1.0);
    LC_OffsetPolylineData closedArcPolyline{{2, 0}, {2, 0}, true, {
        RS_ArcData{{0, 0}, 2, 0, pi / 2, false},
        RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
        RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
        RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}};
    const std::array<LC_OffsetSourceGeometry, 15> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{points},
        LC_OffsetSourceGeometry{fitPoints},
        LC_OffsetSourceGeometry{degreeOne},
        LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {0, 0}, true,
            {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
             RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}}},
        LC_OffsetSourceGeometry{wrapped},
        LC_OffsetSourceGeometry{closedArcPolyline}
    };
    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        REQUIRE(sources[i].isWellFormed());
        if (i == 4) {
            CHECK(std::get<RS_SplineData>(sources[i].value).weights.empty());
            auto materialized = sources[i].makeEntity();
            const auto* splineEntity = dynamic_cast<const RS_Spline*>(materialized.get());
            REQUIRE(splineEntity);
            CHECK(splineEntity->getData().weights == std::vector<double>{1.0, 1.0, 1.0});
        }
        const LC_OffsetSourceDefinition definition{sources[i], .25, 1e-4, false};
        const req::Request input{token, req::GenerateSource{definition, {}}};
        LC_OffsetWorkerKernel::Trace trace;
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& output = native(reply, 7);
        CHECK(output.engineRuns == 1);
        REQUIRE(output.engineStatus);
        CHECK(*output.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK_FALSE(output.curve);
        CHECK_FALSE(output.changed);
        CHECK(trace.nativePrepareEntered);
        CHECK(trace.computationCompleted);
        REQUIRE(output.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(output.ordinary.empty());
        CHECK(output.ordinaryUsage.outputEntities == output.ordinary.size());
        CHECK(output.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);

        const auto wire = result::encode(reply, input);
        REQUIRE(wire);
        const auto decoded = result::decode(*wire, input);
        REQUIRE(decoded);
        const auto& transported = native(*decoded, 7);
        CHECK_FALSE(transported.curve);
        CHECK(transported.ordinary.size() == output.ordinary.size());
        CHECK(transported.ordinaryUsage.outputEntities == output.ordinaryUsage.outputEntities);

        RS_SplineData candidate;
        bool cacheCandidateRepresentable = output.ordinary.size() == 1;
        if (cacheCandidateRepresentable) {
            if (const auto* splineOutput = std::get_if<RS_SplineData>(&output.ordinary.front())) {
                candidate = *splineOutput;
            } else if (const auto* segment = std::get_if<req::Segment>(&output.ordinary.front())) {
                candidate.degree = 1;
                candidate.controlPoints = {segment->start, segment->end};
                candidate.knotslist = {0, 0, 1, 1};
                candidate.weights = {1, 1};
            } else {
                cacheCandidateRepresentable = false;
            }
        }
        const req::Request validationInput{token,
            req::ValidateSourceCache{candidate, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationInput);
        const auto& validation = native(validationReply, 8);
        if (cacheCandidateRepresentable) {
            CHECK(validation.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validation.changed);
        } else {
            CHECK(validation.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(validation.changed);
        }
        CHECK_FALSE(validation.curve);
        CHECK(validation.ordinary.empty());
        const auto validationWire = result::encode(validationReply, validationInput);
        REQUIRE(validationWire);
        const auto validationRoundTrip = result::decode(*validationWire, validationInput);
        REQUIRE(validationRoundTrip);
        const auto& transportedValidation = native(*validationRoundTrip, 8);
        CHECK(transportedValidation.refusal == validation.refusal);
        CHECK(transportedValidation.changed == validation.changed);
        if (i == 4) {
            auto equivalent = std::get<RS_SplineData>(sources[i].value);
            equivalent.weights.assign(equivalent.controlPoints.size(), 1.0);
            const req::Request explicitWeightsInput{token, req::GenerateSource{
                LC_OffsetSourceDefinition{LC_OffsetSourceGeometry{equivalent}, .25, 1e-4, false}, {}}};
            const auto explicitWeightsReply = LC_OffsetWorkerKernel::run(explicitWeightsInput);
            const auto explicitWeightsWire = result::encode(explicitWeightsReply, explicitWeightsInput);
            REQUIRE(explicitWeightsWire);
            CHECK(*wire == *explicitWeightsWire);
        }
    }
}

TEST_CASE("offset worker refuses tangent-constrained fit interpolation for generation and cache validation",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points]") {
    LC_SplinePointsData constrained{false, false};
    constrained.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    constrained.fitTangentsConstrained = true;
    constrained.fitTolerance = 1e-10;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{constrained}, 0.5, 1e-4, false};

    const req::Request generate{token, req::GenerateSource{definition, {}}};
    LC_OffsetWorkerKernel::Trace generateTrace;
    const auto generatedReply = LC_OffsetWorkerKernel::run(generate, &generateTrace);
    const auto& generated = native(generatedReply, 7);
    CHECK(generated.refusal == LC_OffsetCurveRefusal::Engine);
    CHECK(generated.engineRuns == 1);
    CHECK(generated.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(generated.ordinaryStatus == result::OrdinaryStatus::None);
    CHECK(generated.ordinary.empty());
    CHECK_FALSE(generated.changed);
    CHECK_FALSE(generated.curve);
    CHECK(generateTrace.nativePrepareEntered);
    CHECK(generateTrace.computationCompleted);

    // This is the cache the unconstrained display approximation would produce.
    // It must not certify the source whose exact interpolation uses tangents.
    LC_SplinePointsData displayApproximation = constrained;
    displayApproximation.fitTangentsConstrained = false;
    auto displaySource = LC_OffsetSourceGeometry{displayApproximation}.makeEntity();
    REQUIRE(displaySource);
    const auto options = LC_CurveOffset::makeDirectOptions(*displaySource, 0.5, 1e-4);
    const auto branches = LC_CurveOffset::buildDirectBranches(*displaySource,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(branches.status == LC_CurveOffsetStatus::Ok);
    auto materialized = LC_CurveOffset::materializeBranches(*displaySource, branches, options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* displayCache = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(displayCache);

    const req::Request validate{token, req::ValidateSourceCache{
        displayCache->getData(), definition, {}}};
    LC_OffsetWorkerKernel::Trace validateTrace;
    const auto validatedReply = LC_OffsetWorkerKernel::run(validate, &validateTrace);
    const auto& validated = native(validatedReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK(validated.engineRuns == 1);
    CHECK(validated.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK_FALSE(validated.changed);
    CHECK_FALSE(validated.curve);
    CHECK(validateTrace.nativePrepareEntered);
    CHECK(validateTrace.computationCompleted);
}

TEST_CASE("offset worker admits cubic tangent sources only when metadata matches the curve",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points][tangents]") {
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents(
        {{0, 0}, {1, 0.4}, {3, 0.4}, {4, 0}}, {1, 1}, {1, -1}));
    REQUIRE(spline.fitTangentsMatchCurve());
    checkTangentSource({spline.getData()});

    auto inconsistent = spline.getData();
    inconsistent.fitPoints[1].y += 1.0;
    const LC_OffsetSourceDefinition refusedDefinition{
        LC_OffsetSourceGeometry{inconsistent}, .05, 1e-4, false};
    const req::Request refusedRequest{token,
        req::GenerateSource{refusedDefinition, {}}};
    const auto refusedReply = LC_OffsetWorkerKernel::run(refusedRequest);
    const auto& refused = native(refusedReply, 7);
    CHECK(refused.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(refused.ordinaryStatus == result::OrdinaryStatus::None);
    CHECK(refused.ordinary.empty());
    CHECK_FALSE(refused.changed);
}

TEST_CASE("offset worker produces closed stationary spline-point profiles",
          "[lc-offsetcurve][worker-kernel][source-generation][spline-points][closed][stationary]") {
    const std::array<std::vector<RS_Vector>, 2> profiles{{
        {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {-1, -1}},
        {{0, 0}, {0, 0}, {10, 0}, {13, 8}, {4, 13}, {0, 0}},
    }};
    for (std::size_t profile = 0; profile < profiles.size(); ++profile) {
        LC_SplinePointsData data{true, false};
        data.useControlPoints = true;
        data.controlPoints = profiles[profile];
        LC_SplinePoints source{nullptr, data};
        REQUIRE(source.isClosed());

        LC_CurveJet jet;
        const double pickParameter = profile == 0 ? 0.5 : 2.5;
        REQUIRE(source.tryEvaluateJet(pickParameter, LC_CurveEvaluationSide::Interior, jet));
        REQUIRE(jet.first.magnitude() > 0.0);
        const RS_Vector leftNormal{-jet.first.y / jet.first.magnitude(),
                                   jet.first.x / jet.first.magnitude()};

        for (const double sign : {1.0, -1.0}) {
            CAPTURE(profile, sign);
            const auto trimmed = LC_CurveOffset::createEntities(
                source,
                LC_CurveOffset::makeSideRequest(sign > 0.0 ? LC_CurveOffsetSide::Left
                                                             : LC_CurveOffsetSide::Right,
                                                0.25),
                LC_CurveOffset::makeOffsetOptions(source, 0.25),
                LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(trimmed.status, trimmed.entities.size());
            req::Produce operation;
            operation.source = LC_OffsetSourceGeometry{data};
            operation.coordinate = jet.point + leftNormal * (sign * 0.5);
            operation.distance = 0.25;
            operation.context.topLevel = true;
            const auto reply = LC_OffsetWorkerKernel::run({token, operation});
            const auto& produced = std::get<result::Produced>(reply.result);
            CAPTURE(produced.source.status, produced.source.engineStatus,
                    produced.source.detail, produced.copyOutputCounts.size());
            CHECK(produced.source.status == LC_OffsetSourceStatus::Succeeded);
            CHECK(produced.source.engineStatus == LC_CurveOffsetStatus::Ok);
            CHECK(produced.outputs.size() == 1);
        }
    }
}

TEST_CASE("offset worker handles a rotated 100-to-1 elliptic arc past its cusp radius",
          "[lc-offsetcurve][worker-kernel][source-generation][ellipse][cusp]") {
    const double angle = M_PI / 6.0;
    const RS_EllipseData ellipse{{100.0, -100.0}, {100.0 * std::cos(angle), 100.0 * std::sin(angle)}, 1e-2, -0.2, 0.2, false};
    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{ellipse}, 1.1e-2, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto encodedRequest = req::encode(request);
    REQUIRE(encodedRequest);
    const auto decodedRequest = req::decode(*encodedRequest);
    REQUIRE(decodedRequest);
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run(*decodedRequest, &trace);
    const auto& generated = native(reply, 7);
    CAPTURE(generated.engineStatus, generated.sampleUnits, generated.attemptedOutputUsage.cubicPieces,
            generated.attemptedOutputUsage.outputEntities, generated.attemptedOutputUsage.deepEntities,
            static_cast<int>(trace.nativePrepareEntered), static_cast<int>(trace.computationCompleted));
    REQUIRE(generated.engineStatus);
    CHECK(*generated.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
}

TEST_CASE("offset worker handles a rotated 10-to-1 elliptic arc past its cusp radius",
          "[lc-offsetcurve][worker-kernel][source-generation][ellipse][cusp]") {
    const double angle = M_PI / 6.0;
    const RS_EllipseData ellipse{{100.0, -100.0}, {100.0 * std::cos(angle), 100.0 * std::sin(angle)}, 1e-1, -0.2, 0.2, false};
    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{ellipse}, 1.1, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto encodedRequest = req::encode(request);
    REQUIRE(encodedRequest);
    const auto decodedRequest = req::decode(*encodedRequest);
    REQUIRE(decodedRequest);
    const auto reply = LC_OffsetWorkerKernel::run(*decodedRequest);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus);
    CHECK(*generated.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
}

TEST_CASE("offset worker admits consistent rational tangent cubic sources and validates their cache",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points][tangents][rational]") {
    RS_SplineData data{3, false};
    data.controlPoints = {{0, 0}, {2, 3}, {6, 4}, {9, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights = {1.0, 0.75, 0.8, 1.0};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-2;
    data.fitStartTangent = {2, 3};
    data.fitEndTangent = {3, -4};
    sampleFitPoints(data);
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.fitTangentsMatchCurve());

    checkTangentSource({data});

    data.fitEndTangent *= -1.0;
    checkInvalidTangents({data});
}

TEST_CASE("offset worker admits rational quadratic tangent sources and validates their cache",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points][tangents][rational][quadratic]") {
    RS_SplineData data{2, false};
    data.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights = {1.0, 0.7, 1.0};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-2;
    data.fitStartTangent = {2, 3};
    data.fitEndTangent = {3, -3};
    sampleFitPoints(data);
    RS_Spline source{nullptr, data};
    REQUIRE(source.fitTangentsMatchCurve());
    checkTangentSource({data});
}

TEST_CASE("offset worker admits consistent degree-one tangent sources and validates their cache",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points][tangents][linear]") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0, 0}, {4, 0}};
    data.knotslist = {0, 0, 1, 1};
    data.weights = {1.0, 0.5};
    data.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-8;
    data.fitStartTangent = {1, 0};
    data.fitEndTangent = {3, 0};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.fitTangentsMatchCurve());

    checkTangentSource({data});

    data.fitEndTangent = {0, 0};
    const LC_OffsetSourceDefinition oneEndedDefinition{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request oneEndedRequest{token,
        req::GenerateSource{oneEndedDefinition, {}}};
    const auto oneEndedReply = LC_OffsetWorkerKernel::run(oneEndedRequest);
    const auto& oneEndedGenerated = native(oneEndedReply, 7);
    REQUIRE(oneEndedGenerated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(oneEndedGenerated.ordinary.size() == 1);
    const req::Request oneEndedValidation{token,
        req::ValidateSourceCache{
            std::get<RS_SplineData>(oneEndedGenerated.ordinary.front()),
            oneEndedDefinition, {}}};
    const auto oneEndedValidationReply =
        LC_OffsetWorkerKernel::run(oneEndedValidation);
    const auto& oneEndedValidated = native(oneEndedValidationReply, 8);
    CHECK(oneEndedValidated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(oneEndedValidated.engineStatus == LC_CurveOffsetStatus::Ok);

    data.fitEndTangent = {-1, 0};
    checkInvalidTangents({data});
}

TEST_CASE("offset worker admits consistent tangent-constrained spline-points and validates their cache",
          "[lc-offsetcurve][worker-kernel][source-generation][fit-points][tangents][spline-points]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    LC_SplinePoints source{nullptr, data};
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(source.tryEvaluateJet(static_cast<double>(source.getSegmentCount()),
        LC_CurveEvaluationSide::Left, endJet));
    data = source.getData();
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-7;
    data.fitStartTangent = startJet.first;
    data.fitEndTangent = endJet.first;
    source.getData() = data;
    REQUIRE(source.fitTangentsMatchCurve());

    checkTangentSource({data});

    data.fitStartTangent *= -1.0;
    checkInvalidTangents({data});
}

TEST_CASE("offset worker generates and validates caches for degree four through six spline sources",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree]") {
    for (std::size_t degree : {4u, 5u, 6u}) {
        CAPTURE(degree);
        const auto data = highDegreeSpline(degree);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .02, 1e-3, false};
        REQUIRE(definition.isWellFormed());
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const req::Request generation{token,
            req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& cache = requireSplineCache(generatedReply);
        CHECK((cache.degree == 1 || cache.degree == 3));

        double domainStart = 0.0, domainEnd = 0.0;
        REQUIRE(source.getParameterDomain(domainStart, domainEnd));
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        double maximumOracleDistance = 0.0;
        for (int sample = 1; sample < 16; ++sample) {
            const double parameter = domainStart + (domainEnd - domainStart) *
                static_cast<double>(sample) / 16.0;
            const auto expected = oracleOffsetPoint(
                data, SplineOracle{parameter}, SplineOracle{"1e-20"},
                SplineOracle{domainStart}, SplineOracle{domainEnd},
                SplineOracle{definition.signedDistance});
            const RS_Vector oraclePoint{expected.first.convert_to<double>(),
                                        expected.second.convert_to<double>()};
            maximumOracleDistance = std::max(maximumOracleDistance,
                sampledSplineDistance(cache, oraclePoint, 8192));
        }
        CAPTURE(degree, maximumOracleDistance,
                options->tolerance.requestedGeometry);
        CHECK(maximumOracleDistance <=
              2.0 * options->tolerance.requestedGeometry);
        const auto encoded = result::encode(generatedReply, generation);
        REQUIRE(encoded);
        CHECK(result::decode(*encoded, generation));

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        checkAdmittedReply(validationReply);
        const auto validatedWire = result::encode(validationReply, validation);
        REQUIRE(validatedWire);
        CHECK(result::decode(*validatedWire, validation));
    }
}

TEST_CASE("offset worker generates degree-four and degree-six splines with a distinct interior knot",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        const auto data = highDegreeSpline(degree, {.5});
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 3);
        CHECK(breaks[1] == .5);

        checkHighDegreeCache(data, source, definition);
    }
}

TEST_CASE("offset worker generates high-degree splines with asymmetric nonuniform knots",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        const auto data = highDegreeSpline(degree, {.2, .7});
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 4);
        CHECK(breaks[1] == .2);
        CHECK(breaks[2] == .7);

        checkHighDegreeCache(data, source, definition);
    }
}

TEST_CASE("offset worker generates degree-four and degree-six splines with a repeated knot",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        const auto data = highDegreeSpline(degree, {.4, .4});
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 3);
        CHECK(breaks[1] == .4);

        checkHighDegreeCache(data, source, definition);
    }
}

TEST_CASE("offset worker oracle-checks multi-span rational degrees four through six with a repeated knot",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][repeated-knot][oracle]") {
    for (const std::size_t degree : {4u, 5u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        const std::size_t count = degree + 4;
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(count - 1);
            data.controlPoints.emplace_back(8.0 * t,
                2.5 * t * (1.0 - t) * (1.0 + 0.15 * (2.0 * t - 1.0)));
            data.weights.push_back(0.6 + 0.9 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {0.35, 0.65, 0.65});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .15, 2e-3, false};
        REQUIRE(definition.isWellFormed());
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const req::Request generation{token,
            req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& cache = requireSplineCache(generatedReply);
        CHECK((cache.degree == 1 || cache.degree == 3));

        checkOracleDistance(definition, source,
            maximumOracleOffsetDistance(data, cache, definition.signedDistance));
    }
}

TEST_CASE("offset worker oracle-checks degree-multiplicity rational spline corners",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][corner][oracle]") {
    for (const std::size_t degree : {4u, 5u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
            data.weights.push_back(0.75 + 0.25 * t);
        }
        for (std::size_t i = 1; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 + 4.0 * t, 2.0 * std::sin(M_PI * t));
            data.weights.push_back(1.0 + 0.25 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree, 0.5);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .1, 2e-3, false};
        REQUIRE(definition.isWellFormed());
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const req::Request generation{token,
            req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = requireSourceOutput(generatedReply);
        REQUIRE(generated.ordinary.size() == 2);
        const auto outputSplines = ordinarySplines(generated, "a C0 spline corner");

        checkOracleDistance(definition, source,
            maximumOracleOffsetDistance(data, outputSplines, definition.signedDistance));

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        checkCacheAdmission(definition, cache);
    }
}

TEST_CASE("offset worker oracle-checks acute and obtuse rational spline corners on both sides",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][corner][signed][oracle]") {
    for (const std::size_t degree : {4u, 5u, 6u}) {
        const double alpha = std::atan2(2.0 * std::sin(M_PI / static_cast<double>(degree)), 4.0 / static_cast<double>(degree));
        for (const double joinAngle : {M_PI / 6.0, M_PI / 2.0, 5.0 * M_PI / 6.0}) {
            for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                    for (const double signedDistance : {-0.1, 0.1}) {
                        CAPTURE(degree, joinAngle, signedDistance, translation, rotation);
                        RS_SplineData data;
                        data.degree = degree;
                        data.type = RS_SplineData::SplineType::ClampedOpen;
                        data.savedOpenType = data.type;
                        for (std::size_t i = 0; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            data.controlPoints.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
                            data.weights.push_back(0.75 + 0.25 * t);
                        }
                        const double cornerHeading = joinAngle - 2.0 * alpha;
                        const double cosine = std::cos(cornerHeading);
                        const double sine = std::sin(cornerHeading);
                        for (std::size_t i = 1; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            const double x = 4.0 * t;
                            const double y = 2.0 * std::sin(M_PI * t);
                            data.controlPoints.emplace_back(4.0 + cosine * x - sine * y, sine * x + cosine * y);
                            data.weights.push_back(1.0 + 0.25 * t);
                        }
                        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
                        data.knotslist.insert(data.knotslist.end(), degree, 0.5);
                        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
                        const double cosineRotation = std::cos(rotation);
                        const double sineRotation = std::sin(rotation);
                        for (RS_Vector& point : data.controlPoints) {
                            point = {cosineRotation * point.x - sineRotation * point.y + translation.x,
                                     sineRotation * point.x + cosineRotation * point.y + translation.y};
                        }
                        const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 2e-3, false};
                        REQUIRE(definition.isWellFormed());
                        const RS_Spline source{nullptr, data};
                        REQUIRE(source.validate());

                        const req::Request generation{token, req::GenerateSource{definition, {}}};
                        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
                        const auto& generated = requireSourceOutput(generatedReply);
                        REQUIRE(generated.ordinary.size() >= 1);
                        REQUIRE(generated.ordinary.size() <= 2);
                        const auto outputSplines = ordinarySplines(generated, "a rational spline corner");
                        checkOracleDistance(definition, source,
                            maximumOracleOffsetDistance(data, outputSplines, signedDistance));

                        RS_SplineData cache;
                        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                        checkCacheAdmission(definition, cache);
                    }
                }
            }
        }
    }
}

TEST_CASE("offset worker oracle-checks degree-minus-one repeated knots on both sides", "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree]["
                                                                                       "c1][oracle]") {
    constexpr std::array<double, 7> broadWeights{0.45, 2.1, 0.6, 1.8, 0.8, 1.4, 2.4};
    for (const std::size_t degree : {4u, 5u, 6u}) {
        for (const std::size_t weightProfile : {0u, 1u}) {
            for (const double interiorKnot : {0.05, 0.15, 0.37, 0.63, 0.85, 0.95}) {
                for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                    for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                        for (const double signedDistance : {-0.1, 0.1}) {
                            CAPTURE(degree, weightProfile, signedDistance, interiorKnot, translation, rotation);
                            RS_SplineData data;
                            data.degree = degree;
                            data.type = RS_SplineData::SplineType::ClampedOpen;
                            data.savedOpenType = data.type;
                            std::vector<RS_Vector> firstSpan;
                            for (std::size_t i = 0; i <= degree; ++i) {
                                const double t = static_cast<double>(i) / static_cast<double>(degree);
                                firstSpan.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
                            }
                            data.controlPoints = firstSpan;
                            const RS_Vector joint = firstSpan.back();
                            const RS_Vector derivativeControl = joint - firstSpan[firstSpan.size() - 2];
                            const RS_Vector secondHandle = joint + derivativeControl * ((1.0 - interiorKnot) / interiorKnot);
                            const RS_Vector endpoint{8.0, 1.0};
                            for (std::size_t i = 2; i <= degree; ++i) {
                                const double t = static_cast<double>(i - 1) / static_cast<double>(degree - 1);
                                data.controlPoints.push_back(secondHandle + (endpoint - secondHandle) * t);
                            }
                            data.weights.resize(data.controlPoints.size());
                            for (std::size_t i = 0; i < data.weights.size(); ++i) {
                                data.weights[i] = weightProfile == 0 ? 0.65 + 0.17 * static_cast<double>(i % 5) : broadWeights[i % broadWeights.size()];
                            }
                            const double cosine = std::cos(rotation);
                            const double sine = std::sin(rotation);
                            for (RS_Vector &point : data.controlPoints) {
                                point = {cosine * point.x - sine * point.y + translation.x, sine * point.x + cosine * point.y + translation.y};
                            }
                            data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
                            data.knotslist.insert(data.knotslist.end(), degree - 1, interiorKnot);
                            data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
                            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 2e-3, false};
                            REQUIRE(definition.isWellFormed());
                            const RS_Spline source{nullptr, data};
                            REQUIRE(source.validate());

                            LC_CurveJet leftJet;
                            LC_CurveJet rightJet;
                            REQUIRE(source.tryEvaluateJet(interiorKnot, LC_CurveEvaluationSide::Left, leftJet));
                            REQUIRE(source.tryEvaluateJet(interiorKnot, LC_CurveEvaluationSide::Right, rightJet));
                            CHECK(leftJet.point.distanceTo(rightJet.point) < 1e-10);
                            CHECK(leftJet.first.normalized().distanceTo(rightJet.first.normalized()) < 1e-10);

                            const req::Request generation{token, req::GenerateSource{definition, {}}};
                            const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
                            const auto& generated = requireSourceOutput(generatedReply);
                            REQUIRE_FALSE(generated.ordinary.empty());
                            const auto outputSplines = ordinarySplines(generated, "a C1 spline join");
                            checkOracleDistance(definition, source,
                                maximumOracleOffsetDistance(data, outputSplines, signedDistance));

                            RS_SplineData cache;
                            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                            checkCacheAdmission(definition, cache);
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("high-degree rational spline offsets match an independent repeated-knot oracle",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][rational][interior-knot][oracle][transform]") {
    for (const std::size_t degree : {4u, 6u}) {
        for (const std::size_t multiplicityCase : {1u, 2u, 3u}) {
            const std::size_t multiplicity = multiplicityCase == 3 ? degree - 1 : multiplicityCase;
            for (const bool transformed : {false, true}) {
                for (const double signedDistance : {-0.02, 0.02}) {
                    const int weightProfile = transformed ? 1 : 0;
                    const double interiorKnot = transformed ? 0.37 : 0.5;
                    CAPTURE(degree, multiplicity, transformed, signedDistance,
                            weightProfile, interiorKnot);
                    RS_SplineData data;
                    data.degree = degree;
                    data.type = RS_SplineData::SplineType::ClampedOpen;
                    data.savedOpenType = data.type;
                    const std::size_t controlCount = degree + multiplicity + 1;
                    const double angle = transformed ? 0.37 : 0.0;
                    const RS_Vector origin = transformed ? RS_Vector{2.0, -3.0} : RS_Vector{0.0, 0.0};
                    const double cosine = std::cos(angle);
                    const double sine = std::sin(angle);
                    for (std::size_t i = 0; i < controlCount; ++i) {
                        const double t = static_cast<double>(i) /
                                         static_cast<double>(controlCount - 1);
                        const double x = 4.0 * t;
                        const double y = 1.2 * t * (1.0 - t) + 0.1 * t;
                        data.controlPoints.emplace_back(
                            cosine * x - sine * y + origin.x,
                            sine * x + cosine * y + origin.y);
                        data.weights.push_back(weightProfile == 0
                            ? 0.75 + 0.5 * t : (i % 2 == 0 ? 0.7 : 1.3));
                    }
                    data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
                    data.knotslist.insert(data.knotslist.end(), multiplicity, interiorKnot);
                    data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
                    const LC_OffsetSourceDefinition definition{
                        LC_OffsetSourceGeometry{data}, signedDistance, 2e-3, false};
                    REQUIRE(definition.isWellFormed());
                    const RS_Spline source{nullptr, data};
                    REQUIRE(source.validate());

                    const req::Request generation{token, req::GenerateSource{definition, {}}};
                    const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
                    const auto& generated = requireSourceOutput(generatedReply);

                    const auto outputSplines = ordinarySplines(generated, "a smooth high-degree spline");
                    REQUIRE_FALSE(outputSplines.empty());
                    checkOracleDistance(definition, source,
                        maximumOracleOffsetDistance(data, outputSplines, signedDistance));

                    RS_SplineData cache;
                    REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                    checkCacheAdmission(definition, cache);
                }
            }
        }
    }
}

TEST_CASE("offset worker generates asymmetric rational degree-four and degree-six sources", "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][asymmetric]") {
    constexpr std::array<double, 8> yValues{0.0, 1.5, -.4, 2.2, .3, 1.1, -1.0, .5};
    constexpr std::array<double, 8> weights{.7, 1.5, .6, 1.8, .85, 1.3, 2.0, .9};
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 1; ++i) {
            data.controlPoints.emplace_back(.8 * static_cast<double>(i) + .04 * (i % 2), yValues[i]);
            data.weights.push_back(weights[i]);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.push_back(degree == 4 ? .3 : .62);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());
        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        checkHighDegreeCache(data, source, definition);
    }
}

TEST_CASE("offset worker generates periodic degree-four and degree-six spline sources",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][periodic]") {
    for (const std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        const std::size_t controls = degree + 3;
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(controls);
            data.controlPoints.emplace_back(10.0 * std::cos(angle), 7.0 * std::sin(angle));
        }
        data.weights.assign(controls, 1.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        source.setClosed(true);
        REQUIRE(source.validate());
        data = source.getData();
        REQUIRE(data.type == RS_SplineData::SplineType::WrappedClosed);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        const req::Request generation{token, req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& cache = requireSplineCache(generatedReply);

        checkOracleDistance(definition, source,
            maximumOracleOffsetDistance(data, cache, definition.signedDistance, 262144));

        checkCacheAdmission(definition, cache);
    }
}
