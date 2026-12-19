/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Operation-7 typed source generation and operation-8 source cache admission.

#include "lc_offsetworkerkernel_fixture.h"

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
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{spline.getData()}, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validation{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validation);
    const auto& checked = native(validationReply, 8);
    CHECK(checked.refusal == LC_OffsetCurveRefusal::None);
    CHECK(checked.changed);
    CHECK(checked.engineStatus == LC_CurveOffsetStatus::Ok);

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
    RS_Spline evaluator{nullptr, data};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(evaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        data.fitPoints.push_back(jet.point);
    }
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.fitTangentsMatchCurve());

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validation{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validation);
    const auto& checked = native(validationReply, 8);
    CHECK(checked.refusal == LC_OffsetCurveRefusal::None);
    CHECK(checked.changed);
    CHECK(checked.engineStatus == LC_CurveOffsetStatus::Ok);

    data.fitEndTangent *= -1.0;
    const LC_OffsetSourceDefinition inconsistent{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request refusedRequest{token,
        req::GenerateSource{inconsistent, {}}};
    const auto refusedReply = LC_OffsetWorkerKernel::run(refusedRequest);
    const auto& refused = native(refusedReply, 7);
    CHECK(refused.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(refused.ordinary.empty());
    CHECK_FALSE(refused.changed);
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
    RS_Spline evaluator{nullptr, data};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(evaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        data.fitPoints.push_back(jet.point);
    }
    RS_Spline source{nullptr, data};
    REQUIRE(source.fitTangentsMatchCurve());
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validation{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validatedReply = LC_OffsetWorkerKernel::run(validation);
    const auto& validated = native(validatedReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validation{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validation);
    const auto& validated = native(validationReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);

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
    const LC_OffsetSourceDefinition inconsistent{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request refusedRequest{token,
        req::GenerateSource{inconsistent, {}}};
    const auto refusedReply = LC_OffsetWorkerKernel::run(refusedRequest);
    const auto& refused = native(refusedReply, 7);
    CHECK(refused.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(refused.ordinary.empty());
    CHECK_FALSE(refused.changed);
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

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request request{token, req::GenerateSource{definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& generated = native(reply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    const auto wire = result::encode(reply, request);
    REQUIRE(wire);
    CHECK(result::decode(*wire, request));

    const req::Request validation{token,
        req::ValidateSourceCache{
            std::get<RS_SplineData>(generated.ordinary.front()), definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validation);
    const auto& validated = native(validationReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);

    data.fitStartTangent *= -1.0;
    const LC_OffsetSourceDefinition inconsistent{
        LC_OffsetSourceGeometry{data}, .05, 1e-4, false};
    const req::Request refusedRequest{token,
        req::GenerateSource{inconsistent, {}}};
    const auto refusedReply = LC_OffsetWorkerKernel::run(refusedRequest);
    const auto& refused = native(refusedReply, 7);
    CHECK(refused.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(refused.ordinary.empty());
    CHECK_FALSE(refused.changed);
}

TEST_CASE("offset worker generates and validates caches for degree four through six spline sources",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree]") {
    for (std::size_t degree : {4u, 5u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .02, 1e-3, false};
        REQUIRE(definition.isWellFormed());
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const req::Request generation{token,
            req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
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
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        const auto validatedWire = result::encode(validationReply, validation);
        REQUIRE(validatedWire);
        CHECK(result::decode(*validatedWire, validation));
    }
}

TEST_CASE("offset worker generates degree-four and degree-six splines with a distinct interior knot",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 1; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 1);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.push_back(.5);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 3);
        CHECK(breaks[1] == .5);

        const req::Request generation{token, req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        CHECK((cache.degree == 1 || cache.degree == 3));

        const auto oracleDistance = maximumOracleOffsetDistance(data, cache, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("offset worker generates high-degree splines with asymmetric nonuniform knots",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 2; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 2);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {.2, .7});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 4);
        CHECK(breaks[1] == .2);
        CHECK(breaks[2] == .7);

        const req::Request generation{token, req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        CHECK((cache.degree == 1 || cache.degree == 3));

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, cache, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(degree, *oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("offset worker generates degree-four and degree-six splines with a repeated knot",
          "[lc-offsetcurve][worker-kernel][source-generation][spline][high-degree][knots]") {
    for (std::size_t degree : {4u, 6u}) {
        CAPTURE(degree);
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 2; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 2);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), 2, .4);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, .01, 2e-3, false};
        REQUIRE(definition.isWellFormed());

        RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        const auto breaks = source.getBreakParameters();
        REQUIRE(breaks.size() == 3);
        CHECK(breaks[1] == .4);

        const req::Request generation{token, req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        CHECK((cache.degree == 1 || cache.degree == 3));

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, cache, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(degree, *oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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
        const auto& generated = native(generatedReply, 7);
        INFO("engine=" << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        CHECK((cache.degree == 1 || cache.degree == 3));

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, cache, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);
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
        const auto& generated = native(generatedReply, 7);
        INFO("engine=" << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 2);
        std::vector<RS_SplineData> outputSplines;
        for (const auto& output : generated.ordinary) {
            if (const auto* spline = std::get_if<RS_SplineData>(&output)) {
                outputSplines.push_back(*spline);
            } else if (const auto* segment = std::get_if<req::Segment>(&output)) {
                RS_SplineData lineCache;
                lineCache.degree = 1;
                lineCache.controlPoints = {segment->start, segment->end};
                lineCache.knotslist = {0.0, 0.0, 1.0, 1.0};
                lineCache.weights = {1.0, 1.0};
                outputSplines.push_back(std::move(lineCache));
            } else {
                FAIL("unsupported ordinary output for a C0 spline corner");
            }
        }

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, outputSplines, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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
                        const auto& generated = native(generatedReply, 7);
                        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
                        REQUIRE(generated.ordinary.size() >= 1);
                        REQUIRE(generated.ordinary.size() <= 2);
                        std::vector<RS_SplineData> outputSplines;
                        for (const auto& output : generated.ordinary) {
                            if (const auto* spline = std::get_if<RS_SplineData>(&output)) {
                                outputSplines.push_back(*spline);
                            }
                            else if (const auto* segment = std::get_if<req::Segment>(&output)) {
                                RS_SplineData lineCache;
                                lineCache.degree = 1;
                                lineCache.controlPoints = {segment->start, segment->end};
                                lineCache.knotslist = {0.0, 0.0, 1.0, 1.0};
                                lineCache.weights = {1.0, 1.0};
                                outputSplines.push_back(std::move(lineCache));
                            }
                            else {
                                FAIL("unsupported ordinary output for a rational spline corner");
                            }
                        }
                        const auto oracleDistance = maximumOracleOffsetDistance(data, outputSplines, signedDistance);
                        REQUIRE(oracleDistance);
                        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
                        REQUIRE(tolerance);
                        CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
                        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

                        RS_SplineData cache;
                        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                        const req::Request validation{token, req::ValidateSourceCache{cache, definition, {}}};
                        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
                        const auto& validated = native(validationReply, 8);
                        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                        CHECK(validated.changed);
                        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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
                            const auto &generated = native(generatedReply, 7);
                            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
                            REQUIRE_FALSE(generated.ordinary.empty());
                            std::vector<RS_SplineData> outputSplines;
                            for (const auto &output : generated.ordinary) {
                                if (const auto *spline = std::get_if<RS_SplineData>(&output)) {
                                    outputSplines.push_back(*spline);
                                } else if (const auto *segment = std::get_if<req::Segment>(&output)) {
                                    RS_SplineData lineCache;
                                    lineCache.degree = 1;
                                    lineCache.controlPoints = {segment->start, segment->end};
                                    lineCache.knotslist = {0.0, 0.0, 1.0, 1.0};
                                    lineCache.weights = {1.0, 1.0};
                                    outputSplines.push_back(std::move(lineCache));
                                } else {
                                    FAIL("unsupported ordinary output for a C1 spline join");
                                }
                            }
                            const auto oracleDistance = maximumOracleOffsetDistance(data, outputSplines, signedDistance);
                            REQUIRE(oracleDistance);
                            const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
                            REQUIRE(tolerance);
                            CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
                            CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

                            RS_SplineData cache;
                            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                            const req::Request validation{token, req::ValidateSourceCache{cache, definition, {}}};
                            const auto validationReply = LC_OffsetWorkerKernel::run(validation);
                            const auto &validated = native(validationReply, 8);
                            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                            CHECK(validated.changed);
                            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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
                    const auto& generated = native(generatedReply, 7);
                    INFO("engine=" << (generated.engineStatus ? int(*generated.engineStatus) : -1)
                         << " ordinary=" << int(generated.ordinaryStatus)
                         << " refusal=" << int(generated.refusal));
                    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);

                    std::vector<RS_SplineData> outputSplines;
                    for (const auto& output : generated.ordinary) {
                        if (const auto* spline = std::get_if<RS_SplineData>(&output)) {
                            outputSplines.push_back(*spline);
                        } else if (const auto* segment = std::get_if<req::Segment>(&output)) {
                            RS_SplineData lineCache;
                            lineCache.degree = 1;
                            lineCache.controlPoints = {segment->start, segment->end};
                            lineCache.knotslist = {0.0, 0.0, 1.0, 1.0};
                            lineCache.weights = {1.0, 1.0};
                            outputSplines.push_back(std::move(lineCache));
                        } else {
                            FAIL("unsupported ordinary output for a smooth high-degree spline");
                        }
                    }
                    REQUIRE_FALSE(outputSplines.empty());
                    const auto oracleDistance = maximumOracleOffsetDistance(
                        data, outputSplines, signedDistance);
                    REQUIRE(oracleDistance);
                    const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
                    REQUIRE(tolerance);
                    CAPTURE(*oracleDistance, tolerance->tolerance.requestedGeometry);
                    CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

                    RS_SplineData cache;
                    REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                    const req::Request validation{token,
                        req::ValidateSourceCache{cache, definition, {}}};
                    const auto validationReply = LC_OffsetWorkerKernel::run(validation);
                    const auto& validated = native(validationReply, 8);
                    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                    CHECK(validated.changed);
                    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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

        const req::Request generation{token, req::GenerateSource{definition, {}}};
        const auto generatedReply = LC_OffsetWorkerKernel::run(generation);
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        CHECK((cache.degree == 1 || cache.degree == 3));

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, cache, definition.signedDistance);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(degree, *oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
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
        const auto& generated = native(generatedReply, 7);
        INFO("degree=" << degree << " engine="
             << (generated.engineStatus ? int(*generated.engineStatus) : -1)
             << " ordinary=" << int(generated.ordinaryStatus)
             << " refusal=" << int(generated.refusal));
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());

        const auto oracleDistance = maximumOracleOffsetDistance(
            data, cache, definition.signedDistance, 262144);
        REQUIRE(oracleDistance);
        const auto tolerance = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(tolerance);
        CAPTURE(degree, *oracleDistance, tolerance->tolerance.requestedGeometry);
        CHECK(*oracleDistance <= 2.0 * tolerance->tolerance.requestedGeometry);

        const req::Request validation{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("offset worker op8 admits only canonical caches with bounded control-point drift",
          "[lc-offsetcurve][worker-kernel][source-cache]") {
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    const auto generatedRequest = req::Request{token, req::GenerateSource{definition, {}}};
    const auto generatedReply = LC_OffsetWorkerKernel::run(generatedRequest);
    const auto& generated = native(generatedReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);

    const auto makeCache = [](const result::Native& source) {
        RS_SplineData data;
        if (const auto* spline = std::get_if<RS_SplineData>(&source.ordinary.front())) return *spline;
        const auto& line = std::get<req::Segment>(source.ordinary.front());
        data.degree = 1; data.controlPoints = {line.start, line.end};
        data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
        return data;
    };
    RS_SplineData cache = makeCache(generated);
    const req::Request input{token, req::ValidateSourceCache{cache, definition, {}}};
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
    const auto& accepted = native(reply, 8);
    INFO("refusal=" << int(accepted.refusal) << " changed=" << accepted.changed << " runs=" << accepted.engineRuns
        << " status=" << (accepted.engineStatus ? int(*accepted.engineStatus) : -1)
        << " samples=" << accepted.sampleUnits << " attempted=" << accepted.attemptedOutputUsage.cubicPieces
        << "," << accepted.attemptedOutputUsage.outputEntities << "," << accepted.attemptedOutputUsage.deepEntities);
    CHECK(accepted.refusal == LC_OffsetCurveRefusal::None);
    CHECK(accepted.changed);
    CHECK(accepted.engineRuns == 1);
    CHECK(accepted.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(accepted.curve);
    CHECK(trace.nativePrepareEntered);
    CHECK(trace.computationCompleted);
    const auto wire = result::encode(reply, input);
    REQUIRE(wire);
    CHECK(result::decode(*wire, input));

    auto oneUlp = std::get<req::ValidateSourceCache>(input.operation);
    oneUlp.cache.controlPoints.front().y = std::nextafter(
        oneUlp.cache.controlPoints.front().y, std::numeric_limits<double>::infinity());
    const auto oneUlpRequest = req::Request{token, oneUlp};
    const auto oneUlpReply = LC_OffsetWorkerKernel::run(oneUlpRequest);
    const auto& oneUlpAccepted = native(oneUlpReply, 8);
    CHECK(oneUlpAccepted.refusal == LC_OffsetCurveRefusal::None);
    CHECK(oneUlpAccepted.changed);
    CHECK_FALSE(oneUlpAccepted.curve);

    auto fourUlps = std::get<req::ValidateSourceCache>(input.operation);
    for (int i = 0; i < 4; ++i) {
        fourUlps.cache.controlPoints.front().y = std::nextafter(
            fourUlps.cache.controlPoints.front().y, std::numeric_limits<double>::infinity());
    }
    const auto fourUlpsReply = LC_OffsetWorkerKernel::run(
        req::Request{token, fourUlps});
    const auto& fourUlpsAccepted = native(fourUlpsReply, 8);
    CHECK(fourUlpsAccepted.refusal == LC_OffsetCurveRefusal::None);
    CHECK(fourUlpsAccepted.changed);

    auto fiveUlps = std::get<req::ValidateSourceCache>(input.operation);
    for (int i = 0; i < 5; ++i) {
        fiveUlps.cache.controlPoints.front().y = std::nextafter(
            fiveUlps.cache.controlPoints.front().y, std::numeric_limits<double>::infinity());
    }
    const auto rejectedRequest = req::Request{token, fiveUlps};
    const auto rejectedReply = LC_OffsetWorkerKernel::run(rejectedRequest);
    const auto& rejected = native(rejectedReply, 8);
    CHECK(rejected.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(rejected.changed);
    CHECK_FALSE(rejected.curve);
    const auto rejectedWire = result::encode(rejectedReply, rejectedRequest);
    REQUIRE(rejectedWire);
    CHECK(result::decode(*rejectedWire, rejectedRequest));

    auto staleMetadata = std::get<req::ValidateSourceCache>(input.operation);
    staleMetadata.cache.knotslist.front() = std::nextafter(
        staleMetadata.cache.knotslist.front(), std::numeric_limits<double>::infinity());
    const auto staleMetadataReply = LC_OffsetWorkerKernel::run(
        req::Request{token, staleMetadata});
    const auto& staleMetadataRejected = native(staleMetadataReply, 8);
    CHECK(staleMetadataRejected.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(staleMetadataRejected.changed);

    const double ellipseAngle = 37.0 * M_PI / 180.0;
    const RS_Vector ellipseMajor{1e5 * std::cos(ellipseAngle), 1e5 * std::sin(ellipseAngle)};
    const LC_OffsetSourceDefinition highOriginDefinition{
        LC_OffsetSourceGeometry{RS_EllipseData{{1e12, -2e12}, ellipseMajor, .25, 0, 0, false}},
        2500.0, 1e-4, false};
    const auto highOriginGeneratedReply = LC_OffsetWorkerKernel::run(
        req::Request{token, req::GenerateSource{highOriginDefinition, {}}});
    const auto& highOriginGenerated = native(highOriginGeneratedReply, 7);
    REQUIRE(highOriginGenerated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(highOriginGenerated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE_FALSE(highOriginGenerated.ordinary.empty());
    auto highOrigin = req::ValidateSourceCache{
        makeCache(highOriginGenerated), highOriginDefinition, {}};
    highOrigin.cache.controlPoints.front().x = std::nextafter(
        highOrigin.cache.controlPoints.front().x, std::numeric_limits<double>::infinity());
    const auto highOriginReply = LC_OffsetWorkerKernel::run(req::Request{token, highOrigin});
    const auto& highOriginRejected = native(highOriginReply, 8);
    CHECK(highOriginRejected.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(highOriginRejected.changed);
}

TEST_CASE("offset worker op8 refuses reordered and malformed caches atomically",
          "[lc-offsetcurve][worker-kernel][source-cache][refusal][malformed]") {
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    const auto generatedReply = LC_OffsetWorkerKernel::run(
        req::Request{token, req::GenerateSource{definition, {}}});
    const auto& generated = native(generatedReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);

    RS_SplineData canonical;
    if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
        canonical = *spline;
    } else {
        const auto& line = std::get<req::Segment>(generated.ordinary.front());
        canonical.degree = 1;
        canonical.controlPoints = {line.start, line.end};
        canonical.knotslist = {0, 0, 1, 1};
        canonical.weights = {1, 1};
    }
    REQUIRE(canonical.controlPoints.size() == 2);

    const auto expectRefusal = [&](const RS_SplineData& candidate, const char* mutation,
                                   bool invalidRequest = false) {
        INFO(mutation);
        const auto before = RS_Spline::geometryFingerprint(candidate);
        const req::Request request{token, req::ValidateSourceCache{candidate, definition, {}}};
        LC_OffsetWorkerKernel::Trace trace;
        const auto reply = LC_OffsetWorkerKernel::run(request, &trace);
        if (invalidRequest) {
            CHECK(reply.failure == result::Failure::InternalFailure);
            CHECK(std::holds_alternative<std::monostate>(reply.result));
            CHECK_FALSE(trace.computationCompleted);
        } else {
            const auto& refused = native(reply, 8);
            CHECK(refused.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(refused.changed);
            CHECK_FALSE(refused.curve);
            CHECK(refused.engineRuns == 1);
            const auto wire = result::encode(reply, request);
            REQUIRE(wire);
            CHECK(result::decode(*wire, request));
        }
        CHECK(RS_Spline::geometryFingerprint(candidate) == before);
    };

    auto reordered = canonical;
    std::swap(reordered.controlPoints[0], reordered.controlPoints[1]);
    expectRefusal(reordered, "reordered control points");

    auto nonfinite = canonical;
    nonfinite.controlPoints.front().x = std::numeric_limits<double>::quiet_NaN();
    expectRefusal(nonfinite, "non-finite control coordinate", true);

    auto invalidWeight = canonical;
    invalidWeight.weights.front() = 0.0;
    expectRefusal(invalidWeight, "invalid weight");

    auto malformedKnots = canonical;
    malformedKnots.knotslist.pop_back();
    expectRefusal(malformedKnots, "truncated knot vector");
}

TEST_CASE("offset worker op8 admits exact zero-scale caches but refuses any control drift",
          "[lc-offsetcurve][worker-kernel][source-cache][degenerate]") {
    // Local-frame ellipse offsetting is stable here, but translating the small
    // generated cache back to this world origin rounds every control to the
    // same representable coordinate. The zero-bbox rule must therefore allow
    // exact serialized equality only.
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_EllipseData{{1e16, -1e16}, {.25, 0}, .5, 0, 0, false}},
        .125, 1e-4, false};
    const auto generatedReply = LC_OffsetWorkerKernel::run(
        req::Request{token, req::GenerateSource{definition, {}}});
    const auto& generated = native(generatedReply, 7);
    INFO("engine=" << (generated.engineStatus ? int(*generated.engineStatus) : -1)
         << " ordinary=" << int(generated.ordinaryStatus)
         << " refusal=" << int(generated.refusal));
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    RS_SplineData canonical;
    REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, canonical));
    REQUIRE(canonical.controlPoints.size() >= 2);
    const auto sameXY = [](const RS_Vector& a, const RS_Vector& b) {
        return a.x == b.x && a.y == b.y;
    };
    for (const auto& point : canonical.controlPoints)
        CHECK(sameXY(point, canonical.controlPoints.front()));

    const req::Request exactRequest{token,
        req::ValidateSourceCache{canonical, definition, {}}};
    const auto exactReply = LC_OffsetWorkerKernel::run(exactRequest);
    const auto& exact = native(exactReply, 8);
    CHECK(exact.refusal == LC_OffsetCurveRefusal::None);
    CHECK(exact.changed);
    CHECK_FALSE(exact.curve);

    auto drifted = canonical;
    drifted.controlPoints.front().x = std::nextafter(
        drifted.controlPoints.front().x, std::numeric_limits<double>::infinity());
    const auto before = RS_Spline::geometryFingerprint(drifted);
    const req::Request driftRequest{token,
        req::ValidateSourceCache{drifted, definition, {}}};
    const auto driftReply = LC_OffsetWorkerKernel::run(driftRequest);
    const auto& refused = native(driftReply, 8);
    CHECK(refused.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(refused.changed);
    CHECK_FALSE(refused.curve);
    CHECK(RS_Spline::geometryFingerprint(drifted) == before);
}

TEST_CASE("offset worker op8 refuses repeated-knot topology changes without mutating the saved net",
          "[lc-offsetcurve][worker-kernel][source-cache][refusal][topology]") {
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}}, .25, 1e-4, false};
    const auto generatedReply = LC_OffsetWorkerKernel::run(
        req::Request{token, req::GenerateSource{definition, {}}});
    const auto& generated = native(generatedReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
    const RS_SplineData canonical = std::get<RS_SplineData>(generated.ordinary.front());
    REQUIRE(canonical.degree == 3);

    struct KnotRun { std::size_t first; std::size_t last; double value; };
    std::vector<KnotRun> runs;
    for (std::size_t i = 0; i < canonical.knotslist.size();) {
        std::size_t end = i + 1;
        while (end < canonical.knotslist.size() && canonical.knotslist[end] == canonical.knotslist[i]) ++end;
        runs.push_back({i, end, canonical.knotslist[i]});
        i = end;
    }
    REQUIRE(runs.size() >= 5);
    RS_SplineData changedTopology = canonical;
    bool changedMultiplicity = false;
    // Transfer one knot from an interior run to its next interior run. The
    // resulting multiplicity stays within degree+1 while changing topology.
    for (std::size_t i = 1; i + 2 < runs.size(); ++i) {
        const bool firstIsInterior = runs[i].value != canonical.knotslist.front() &&
                                     runs[i].value != canonical.knotslist.back();
        const bool nextIsInterior = runs[i + 1].value != canonical.knotslist.front() &&
                                    runs[i + 1].value != canonical.knotslist.back();
        if (!firstIsInterior || !nextIsInterior || runs[i].last - runs[i].first < 2 ||
            runs[i + 1].last - runs[i + 1].first >= canonical.degree + 1) continue;
        changedTopology.knotslist[runs[i].last - 1] = runs[i + 1].value;
        changedMultiplicity = true;
        break;
    }
    REQUIRE(changedMultiplicity);
    CHECK(changedTopology.knotslist != canonical.knotslist);
    RS_Spline structurallyValid{nullptr, changedTopology};
    REQUIRE(structurallyValid.validate());
    CHECK(changedTopology.controlPoints == canonical.controlPoints);

    const auto before = RS_Spline::geometryFingerprint(changedTopology);
    const req::Request request{token,
        req::ValidateSourceCache{changedTopology, definition, {}}};
    const auto reply = LC_OffsetWorkerKernel::run(request);
    const auto& refused = native(reply, 8);
    CHECK(refused.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(refused.changed);
    CHECK_FALSE(refused.curve);
    CHECK(RS_Spline::geometryFingerprint(changedTopology) == before);
}

TEST_CASE("offset worker op8 admits bounded drift for transformed fractional sources",
          "[lc-offsetcurve][worker-kernel][source-cache][transform][fractional]") {
    const RS_Vector fractionalStart{0.125, -2.75};
    const RS_Vector fractionalEnd{4.375, 1.625};
    constexpr double angle = 37.0 * M_PI / 180.0;
    const auto transform = [&](RS_Vector point) {
        point.rotate(angle);
        point.move({13.125, -25.75});
        return point;
    };
    const std::array<LC_OffsetSourceDefinition, 2> definitions{{
        {LC_OffsetSourceGeometry{RS_LineData{fractionalStart, fractionalEnd}}, .375, 1e-4, false},
        {LC_OffsetSourceGeometry{RS_LineData{transform(fractionalStart), transform(fractionalEnd)}},
         .375, 1e-4, false}
    }};

    for (const auto& sourceDefinition : definitions) {
        const auto generatedReply = LC_OffsetWorkerKernel::run(
            req::Request{token, req::GenerateSource{sourceDefinition, {}}});
        const auto& generated = native(generatedReply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);

        RS_SplineData cache;
        if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
            cache = *spline;
        } else {
            const auto& line = std::get<req::Segment>(generated.ordinary.front());
            cache.degree = 1;
            cache.controlPoints = {line.start, line.end};
            cache.knotslist = {0, 0, 1, 1};
            cache.weights = {1, 1};
        }
        cache.controlPoints.front().x = std::nextafter(
            cache.controlPoints.front().x, std::numeric_limits<double>::infinity());

        const auto validatedReply = LC_OffsetWorkerKernel::run(
            req::Request{token, req::ValidateSourceCache{cache, sourceDefinition, {}}});
        const auto& validated = native(validatedReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK_FALSE(validated.curve);
    }
}

TEST_CASE("offset worker op8 promotes a wrapped periodic spline source when its cache is canonical",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30},
                                   RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setClosed(true);
    auto wrapped = periodic.getData();
    wrapped.weights.clear();
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{wrapped}, .25, 1e-4, false};

    const req::Request generatedRequest{token, req::GenerateSource{definition, {}}};
    const auto generatedReply = LC_OffsetWorkerKernel::run(generatedRequest);
    const auto& generated = native(generatedReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
    const auto cache = std::get<RS_SplineData>(generated.ordinary.front());

    const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
    LC_OffsetWorkerKernel::Trace trace;
    const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest, &trace);
    const auto& validated = native(validationReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
    CHECK(validated.engineRuns == 1);
    CHECK(trace.computationCompleted);

    auto oneUlpAtSeam = cache;
    oneUlpAtSeam.controlPoints.front().x = std::nextafter(
        oneUlpAtSeam.controlPoints.front().x, std::numeric_limits<double>::infinity());
    const req::Request seamDriftRequest{token,
        req::ValidateSourceCache{oneUlpAtSeam, definition, {}}};
    const auto seamDriftReply = LC_OffsetWorkerKernel::run(seamDriftRequest);
    const auto& seamDriftAccepted = native(seamDriftReply, 8);
    CHECK(seamDriftAccepted.refusal == LC_OffsetCurveRefusal::None);
    CHECK(seamDriftAccepted.changed);
    CHECK_FALSE(seamDriftAccepted.curve);

    const auto encoded = result::encode(validationReply, validationRequest);
    REQUIRE(encoded);
    CHECK(result::decode(*encoded, validationRequest));

    for (const double signedDistance : {-.5, -.25, .25, .5}) {
        CAPTURE(signedDistance);
        auto variantDefinition = definition;
        variantDefinition.signedDistance = signedDistance;
        const req::Request variantGeneration{token,
            req::GenerateSource{variantDefinition, {}}};
        const auto variantGeneratedReply = LC_OffsetWorkerKernel::run(variantGeneration);
        const auto& variantGenerated = native(variantGeneratedReply, 7);
        REQUIRE(variantGenerated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(variantGenerated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(variantGenerated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(variantGenerated.ordinary.front()));
        const auto& variantCache = std::get<RS_SplineData>(variantGenerated.ordinary.front());
        const req::Request variantValidation{token,
            req::ValidateSourceCache{variantCache, variantDefinition, {}}};
        const auto variantValidatedReply = LC_OffsetWorkerKernel::run(variantValidation);
        const auto& variantValidated = native(variantValidatedReply, 8);
        CHECK(variantValidated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(variantValidated.changed);
    }

    auto altered = cache;
    altered.controlPoints.front().x += .125;
    const req::Request alteredRequest{token, req::ValidateSourceCache{altered, definition, {}}};
    const auto alteredReply = LC_OffsetWorkerKernel::run(alteredRequest);
    const auto& refused = native(alteredReply, 8);
    CHECK(refused.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(refused.changed);
}

TEST_CASE("Trimmed high-ratio periodic spline reports bounded self-noding refusal",
          "[lc-offsetcurve][worker-kernel][produce][spline-variant][periodic][rational]") {
    RS_Spline spline{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15}, RS_Vector{55, -5}, RS_Vector{70, 20}, RS_Vector{50, 45},
                                   RS_Vector{15, 50}, RS_Vector{-15, 25}})
        spline.addControlPoint(point);
    spline.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    spline.setClosed(true);
    auto data = spline.getData();
    const std::vector<double> independentWeights{1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6};
    data.weights = independentWeights;
    data.weights.insert(data.weights.end(), independentWeights.begin(), independentWeights.begin() + data.degree);
    RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    auto directOptions = LC_CurveOffset::makeDirectOptions(source, .005);
    auto direct = LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .005),
                                                      directOptions, LC_CurveOffset::makeDirectSourceBudget());
    std::size_t directPieces = 0;
    for (const auto& branch : direct.branches)
        directPieces += branch.cubicPieces.size();
    auto options = LC_CurveOffset::makeOffsetOptions(source, .005);
    LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .005), options, LC_CurveOffset::makeDirectSourceBudget());
    CAPTURE(direct.status, direct.exactSamples, direct.branches.size(), directPieces, geometry.status, geometry.exactSamples,
            geometry.intersectionDiagnostics.stage, geometry.intersectionDiagnostics.status,
            geometry.intersectionDiagnostics.work.candidateBoxPairs, geometry.intersectionDiagnostics.work.refinementBoxPairs,
            geometry.intersectionDiagnostics.work.totalBoxPairs, geometry.intersectionDiagnostics.work.generatedLeaves,
            geometry.intersectionDiagnostics.work.bvhUnanchoredPairs, geometry.intersectionDiagnostics.work.bvhDisjointPairs,
            geometry.intersectionDiagnostics.work.bvhMonotonePathPrunes, geometry.intersectionDiagnostics.work.bvhLeafCandidates,
            geometry.intersectionDiagnostics.work.bvhExpandedPairs, geometry.intersectionDiagnostics.work.bvhInterruptedPairs,
            geometry.intersectionDiagnostics.work.generatedItems, geometry.intersectionDiagnostics.failureDepth, geometry.removedIntervals,
            geometry.branches.size());
    CHECK(direct.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(direct.branches.empty());
    CHECK(geometry.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(geometry.intersectionDiagnostics.stage == LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::OffsetSelfNoding);
    CHECK(geometry.intersectionDiagnostics.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(geometry.intersectionDiagnostics.work.totalBoxPairs == options.maxIntersectionPairs);
    CHECK(geometry.intersectionDiagnostics.work.bvhUnanchoredPairs + geometry.intersectionDiagnostics.work.bvhDisjointPairs +
              geometry.intersectionDiagnostics.work.bvhMonotonePathPrunes +
              geometry.intersectionDiagnostics.work.bvhLeafCandidates +
              geometry.intersectionDiagnostics.work.bvhExpandedPairs +
              geometry.intersectionDiagnostics.work.bvhInterruptedPairs ==
          geometry.intersectionDiagnostics.work.candidateBoxPairs);
    CHECK(geometry.intersectionDiagnostics.work.generatedLeaves <= LC_IntersectionOptions{}.maxLeaves);
    CHECK(geometry.branches.empty());
}

TEST_CASE("worker validates nonuniform periodic spline caches on both offset sides",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant][periodic][nonuniform]") {
    enum class WeightProfile {
        Mild,
        Wide,
        Alternating,
        ShiftedAlternating,
        Gradual,
        ReversedGradual
    };
    struct Variant {
        int degree;
        double scale;
        bool sevenControlQuadratic;
        WeightProfile weights = WeightProfile::Mild;
    };
    const std::vector<Variant> variants{
        {1, 1e-3, false}, {1, 1.0, false}, {1, 1e3, false},
        {2, 1.0, false}, {2, 1e-3, true}, {2, 1.0, true},
        {2, 1e3, true}, {2, 1.0, true, WeightProfile::Wide},
        {2, 1.0, true, WeightProfile::Alternating},
        {2, 1.0, true, WeightProfile::ShiftedAlternating},
        {2, 1.0, true, WeightProfile::Gradual},
        {2, 1.0, true, WeightProfile::ReversedGradual},
        {3, 1.0, false}};
    for (const auto& variant : variants) {
        const int degree = variant.degree;
        const double scale = variant.scale;
        const bool sevenControlQuadratic = variant.sevenControlQuadratic;
        const WeightProfile weightProfile = variant.weights;
        const bool wideWeights = weightProfile == WeightProfile::Wide;
        const bool conditionedWeights =
            weightProfile == WeightProfile::Alternating ||
            weightProfile == WeightProfile::ShiftedAlternating ||
            weightProfile == WeightProfile::Gradual ||
            weightProfile == WeightProfile::ReversedGradual;
        const bool gradualWeights = weightProfile == WeightProfile::Gradual ||
                                    weightProfile == WeightProfile::ReversedGradual;
        CAPTURE(degree, scale, sevenControlQuadratic, weightProfile);
        RS_Spline periodic{nullptr, RS_SplineData{degree, false}};
        const std::vector<RS_Vector> controls = sevenControlQuadratic
            ? std::vector<RS_Vector>{{0, 0}, {25, -15}, {55, -5}, {70, 20},
                                     {50, 45}, {15, 50}, {-15, 25}}
            : std::vector<RS_Vector>{{0, 0}, {30, -15}, {60, 0}, {55, 35},
                                     {20, 50}, {-15, 25}};
        for (const RS_Vector& point : controls)
            periodic.addControlPoint({point.x * scale + 1000.0 * scale,
                                      point.y * scale - 2000.0 * scale});
        if (degree == 1)
            periodic.setKnotVector({0, 0, .5, 1.5, 2.5, 4, 5, 5});
        else if (degree == 2 && sevenControlQuadratic)
            periodic.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
        else if (degree == 2)
            periodic.setKnotVector({0, 0, 0, .5, 1.75, 2.5, 3, 3, 3});
        else
            periodic.setKnotVector({0, 0, 0, 0, .5, 2, 3, 3, 3, 3});
        REQUIRE(periodic.validate());
        periodic.setClosed(true);
        auto sourceData = periodic.getData();
        const std::vector<double> independentWeights = [&] {
            switch (weightProfile) {
            case WeightProfile::Wide:
                return std::vector<double>{0.01, 100.0, 0.1, 10.0, 0.5, 2.0, 1.0};
            case WeightProfile::Alternating:
                return std::vector<double>{1e-6, 1e6, 1e-4, 1e4, 1e-2, 1e2, 1.0};
            case WeightProfile::ShiftedAlternating:
                return std::vector<double>{1e6, 1e-6, 1e4, 1e-4, 1e2, 1e-2, 1.0};
            case WeightProfile::Gradual:
                return std::vector<double>{1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6};
            case WeightProfile::ReversedGradual:
                return std::vector<double>{1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6};
            case WeightProfile::Mild:
                return sevenControlQuadratic
                    ? std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85, 1.15}
                    : std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85};
            }
            return std::vector<double>{};
        }();
        sourceData.weights = independentWeights;
        sourceData.weights.insert(sourceData.weights.end(), independentWeights.begin(),
                                  independentWeights.begin() + sourceData.degree);
        RS_Spline sourceCheck{nullptr, sourceData};
        REQUIRE(sourceCheck.validate());
        REQUIRE(sourceCheck.hasWrappedControlPoints());

        double startParameter = 0.0;
        double endParameter = 0.0;
        REQUIRE(sourceCheck.getParameterDomain(startParameter, endParameter));
        LC_CurveJet startJet;
        LC_CurveJet endJet;
        REQUIRE(sourceCheck.tryEvaluateJet(startParameter, LC_CurveEvaluationSide::Right,
                                           startJet));
        REQUIRE(sourceCheck.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left,
                                           endJet));
        CHECK(startJet.point.distanceTo(endJet.point) < 1e-8);
        if (degree > 1)
            CHECK(startJet.first.distanceTo(endJet.first) < 1e-7);

        const std::vector<double> signedDistances = gradualWeights
            ? std::vector<double>{.005 * scale, -.005 * scale}
            : degree == 1 || sevenControlQuadratic
            ? std::vector<double>{.0625 * scale, -.0625 * scale, .125 * scale,
                                  -.125 * scale, .25 * scale, -.25 * scale}
            : std::vector<double>{.125, -.125};
        for (const double signedDistance : signedDistances) {
            CAPTURE(signedDistance);
            const std::size_t lastControl = sourceData.controlPoints.size() - 1;
            const SplineOracle domainStart{startParameter};
            const SplineOracle domainEnd{endParameter};
            const std::vector<OracleSplineCusp> expectedCusps =
                conditionedWeights
                    ? oracleOffsetCusps(sourceData, domainStart, domainEnd, signedDistance)
                    : std::vector<OracleSplineCusp>{};
            if (conditionedWeights) {
                CAPTURE(weightProfile, signedDistance, expectedCusps.size());
                std::size_t expectedSampledCandidates = 0;
                if (signedDistance > 0.0) {
                    switch (weightProfile) {
                    case WeightProfile::Alternating:
                        expectedSampledCandidates = 8;
                        break;
                    case WeightProfile::ShiftedAlternating:
                        expectedSampledCandidates = 10;
                        break;
                    case WeightProfile::Gradual:
                        expectedSampledCandidates = 8;
                        break;
                    case WeightProfile::ReversedGradual:
                        expectedSampledCandidates = 7;
                        break;
                    case WeightProfile::Mild:
                    case WeightProfile::Wide:
                        break;
                    }
                }
                CHECK(expectedCusps.size() == expectedSampledCandidates);
                for (const OracleSplineCusp& cusp : expectedCusps) {
                    REQUIRE(cusp.span + 1 < sourceData.knotslist.size());
                    const SplineOracle spanStart{sourceData.knotslist[cusp.span]};
                    const SplineOracle spanEnd{sourceData.knotslist[cusp.span + 1]};
                    const SplineOracle spanWidth = spanEnd - spanStart;
                    REQUIRE(spanWidth > 0);
                    const SplineOracle probe = spanWidth * SplineOracle{"1e-7"};
                    const SplineOracle derivativeStep = spanWidth * SplineOracle{"1e-20"};
                    const SplineOracle leftParameter = std::max(
                        spanStart, cusp.parameter - probe);
                    const SplineOracle rightParameter = std::min(
                        spanEnd, cusp.parameter + probe);
                    int leftSign = 0;
                    int rightSign = 0;
                    if (leftParameter < cusp.parameter) {
                        const SplineOracle factor = oracleOffsetFactor(
                            sourceData, leftParameter, derivativeStep, domainStart,
                            domainEnd, SplineOracle{signedDistance});
                        leftSign = factor < 0 ? -1 : factor > 0 ? 1 : 0;
                        CHECK(leftSign != 0);
                    }
                    if (cusp.parameter < rightParameter) {
                        const SplineOracle factor = oracleOffsetFactor(
                            sourceData, rightParameter, derivativeStep, domainStart,
                            domainEnd, SplineOracle{signedDistance});
                        rightSign = factor < 0 ? -1 : factor > 0 ? 1 : 0;
                        CHECK(rightSign != 0);
                    }
                    CAPTURE(cusp.span, cusp.parameter, leftSign, rightSign,
                            leftParameter, rightParameter);
                    CHECK(((leftSign != 0) || (rightSign != 0)));
                }
            }
            if (degree > 1) {
                const SplineOracle seamStep{"1e-20"};
                const SplineOracle seamRight = oracleOffsetFactor(
                    sourceData, domainStart, seamStep, domainStart, domainEnd,
                    SplineOracle{signedDistance}, false);
                const SplineOracle seamLeft = oracleOffsetFactor(
                    sourceData, domainEnd, seamStep, domainStart, domainEnd,
                    SplineOracle{signedDistance}, true);
                CAPTURE(weightProfile, seamRight, seamLeft);
                CHECK((seamRight == 0) == (seamLeft == 0));
                CHECK((seamRight < 0) == (seamLeft < 0));
            }
            if (weightProfile == WeightProfile::Gradual && signedDistance > 0.0) {
                // This is a sampled sign-change inventory, not a completeness proof.
                CHECK(expectedCusps.size() == 8);
                CHECK(std::any_of(expectedCusps.begin(), expectedCusps.end(),
                                  [](const OracleSplineCusp& cusp) {
                                      return abs(cusp.parameter - SplineOracle{"0.500122"}) <
                                             SplineOracle{"1e-5"};
                                  }));
                for (const auto& cusp : expectedCusps) {
                    const bool atKnot = std::any_of(
                        sourceData.knotslist.begin(), sourceData.knotslist.end(),
                        [&](double knot) { return cusp.parameter == SplineOracle{knot}; });
                    CHECK_FALSE(atKnot);
                }

                double previousKnot = -std::numeric_limits<double>::infinity();
                for (std::size_t index = sourceData.degree + 1;
                     index <= lastControl; ++index) {
                    const double knotValue = sourceData.knotslist[index];
                    if (knotValue == previousKnot) continue;
                    previousKnot = knotValue;
                    const SplineOracle knot{knotValue};
                    SplineOracle leftWidth{};
                    SplineOracle rightWidth{};
                    for (double candidateValue : sourceData.knotslist) {
                        const SplineOracle candidate{candidateValue};
                        if (candidate < knot &&
                            (leftWidth == 0 || knot - candidate < leftWidth))
                            leftWidth = knot - candidate;
                        if (candidate > knot &&
                            (rightWidth == 0 || candidate - knot < rightWidth))
                            rightWidth = candidate - knot;
                    }
                    if (leftWidth == 0 || rightWidth == 0) continue;
                    const SplineOracle step = std::min(leftWidth, rightWidth) *
                                              SplineOracle{"1e-20"};
                    const SplineOracle leftStencil = oracleStencilStep(
                        sourceData, knot, step, true, false, 3);
                    const SplineOracle rightStencil = oracleStencilStep(
                        sourceData, knot, step, false, true, 3);
                    CHECK(3 * leftStencil < leftWidth);
                    CHECK(3 * rightStencil < rightWidth);
                    const SplineOracle left = oracleOffsetFactor(
                        sourceData, knot, step, domainStart, domainEnd,
                        SplineOracle{signedDistance}, true);
                    const SplineOracle right = oracleOffsetFactor(
                        sourceData, knot, step, domainStart, domainEnd,
                        SplineOracle{signedDistance}, false);
                    const SplineOracle leftRefined = oracleOffsetFactor(
                        sourceData, knot, step / 2, domainStart, domainEnd,
                        SplineOracle{signedDistance}, true);
                    const SplineOracle rightRefined = oracleOffsetFactor(
                        sourceData, knot, step / 2, domainStart, domainEnd,
                        SplineOracle{signedDistance}, false);
                    CHECK(abs(left - leftRefined) < SplineOracle{"1e-12"});
                    CHECK(abs(right - rightRefined) < SplineOracle{"1e-12"});
                }
            }
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4, false};
            REQUIRE(definition.isWellFormed());
            const req::Request generationRequest{token,
                req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            LC_CurveOffsetCuspIsolationDiagnostics cuspDiagnostics;
            if (conditionedWeights &&
                !(weightProfile == WeightProfile::Gradual && signedDistance > 0.0)) {
                const auto diagnosticOptions =
                    LC_OffsetWorkerTolerance::directOptions(definition, sourceCheck);
                REQUIRE(diagnosticOptions);
                LC_CurveOffsetCuspIsolationDiagnostics profileDiagnostics;
                const auto diagnostic = LC_CurveOffset::buildDirectBranches(
                    sourceCheck,
                    LC_CurveOffset::makeSideRequest(
                        signedDistance > 0.0 ? LC_CurveOffsetSide::Left
                                             : LC_CurveOffsetSide::Right,
                        std::abs(signedDistance)),
                    *diagnosticOptions, LC_CurveOffset::makeDirectSourceBudget(),
                    &profileDiagnostics);
                CAPTURE(weightProfile, signedDistance, generated.engineStatus,
                        diagnostic.status, expectedCusps.size(),
                        profileDiagnostics.candidateParameters,
                        profileDiagnostics.status,
                        profileDiagnostics.failureSpan, profileDiagnostics.failureT0,
                        profileDiagnostics.failureT1);
                REQUIRE(generated.engineStatus.has_value());
                CHECK(diagnostic.status == *generated.engineStatus);
                CHECK(profileDiagnostics.complete ==
                      (profileDiagnostics.status == LC_CurveOffsetStatus::Ok));
                LC_CurveOffsetStatus expectedStatus = LC_CurveOffsetStatus::ToleranceNotMet;
                switch (weightProfile) {
                case WeightProfile::Alternating:
                case WeightProfile::ShiftedAlternating:
                case WeightProfile::Gradual:
                case WeightProfile::ReversedGradual:
                    expectedStatus = LC_CurveOffsetStatus::Ok;
                    break;
                case WeightProfile::Mild:
                case WeightProfile::Wide:
                    break;
                }
                CHECK(diagnostic.status == expectedStatus);
                if (expectedStatus != LC_CurveOffsetStatus::Ok)
                    CHECK(diagnostic.branches.empty());

                const std::vector<OracleSplineCusp> refinedOracleCusps =
                    oracleOffsetCusps(sourceData, domainStart, domainEnd, signedDistance,
                                      SplineOracle{"1e-25"});
                CHECK(refinedOracleCusps.size() == expectedCusps.size());
                for (const OracleSplineCusp& oracleCusp : expectedCusps) {
                    double nearestRefinedParameter = std::numeric_limits<double>::infinity();
                    for (const OracleSplineCusp& refinedCusp : refinedOracleCusps) {
                        nearestRefinedParameter = std::min(
                            nearestRefinedParameter,
                            std::abs(oracleCusp.parameter.convert_to<double>() -
                                     refinedCusp.parameter.convert_to<double>()));
                    }
                    CHECK(nearestRefinedParameter < 1e-8);
                }
                std::vector<bool> matchedOracleCusps(refinedOracleCusps.size(), false);
                for (const double productionParameter : profileDiagnostics.candidateParameters) {
                    double nearestParameterError = std::numeric_limits<double>::infinity();
                    double nearestPointError = std::numeric_limits<double>::infinity();
                    std::size_t nearestOracle = 0;
                    for (std::size_t i = 0; i < refinedOracleCusps.size(); ++i) {
                        const double error = std::abs(
                            productionParameter -
                            refinedOracleCusps[i].parameter.convert_to<double>());
                        if (error < nearestParameterError) {
                            nearestParameterError = error;
                        }
                    }
                    const auto productionPoint = oracleOffsetPoint(
                        sourceData, SplineOracle{productionParameter}, SplineOracle{"1e-25"},
                        domainStart, domainEnd, SplineOracle{signedDistance});
                    const RS_Vector productionOffsetPoint{
                        productionPoint.first.convert_to<double>(),
                        productionPoint.second.convert_to<double>()};
                    for (std::size_t i = 0; i < refinedOracleCusps.size(); ++i) {
                        const double error = productionOffsetPoint.distanceTo(
                            refinedOracleCusps[i].point);
                        if (error < nearestPointError) {
                            nearestPointError = error;
                            nearestOracle = i;
                        }
                    }
                    CAPTURE(weightProfile, signedDistance, productionParameter,
                            nearestParameterError, nearestPointError);
                    CHECK(nearestParameterError < 1e-5);
                    CHECK(nearestPointError < diagnosticOptions->tolerance.requestedGeometry);
                    if (nearestPointError < diagnosticOptions->tolerance.requestedGeometry) {
                        CHECK_FALSE(matchedOracleCusps[nearestOracle]);
                        matchedOracleCusps[nearestOracle] = true;
                        std::size_t productionSpan =
                            std::numeric_limits<std::size_t>::max();
                        const std::vector<double> sourceBreaks =
                            sourceCheck.getBreakParameters();
                        for (std::size_t span = 0; span + 1 < sourceBreaks.size(); ++span) {
                            const double spanStart = sourceBreaks[span];
                            const double spanEnd = sourceBreaks[span + 1];
                            if (spanStart < productionParameter &&
                                productionParameter < spanEnd) {
                                productionSpan = span;
                                break;
                            }
                        }
                        CAPTURE(productionSpan, refinedOracleCusps[nearestOracle].span);
                        CHECK(productionSpan != std::numeric_limits<std::size_t>::max());
                        const double oracleSpanStart = sourceData.knotslist[
                            refinedOracleCusps[nearestOracle].span];
                        const double oracleSpanEnd = sourceData.knotslist[
                            refinedOracleCusps[nearestOracle].span + 1];
                        CHECK(sourceBreaks[productionSpan] == oracleSpanStart);
                        CHECK(sourceBreaks[productionSpan + 1] == oracleSpanEnd);
                        std::vector<const LC_CurveOffsetCuspCandidateBox*> boxes;
                        for (const auto& box : profileDiagnostics.candidateBoxes) {
                            if (box.parameter == productionParameter)
                                boxes.push_back(&box);
                        }
                        REQUIRE(boxes.size() == 1);
                        const LC_CurveOffsetCuspCandidateBox& box = *boxes.front();
                        CHECK(box.t0 <= productionParameter);
                        CHECK(productionParameter <= box.t1);
                        CHECK(box.t0 <= box.t1);
                        CHECK(box.span == productionSpan);
                        CHECK(box.t0 >= sourceBreaks[box.span]);
                        CHECK(box.t1 <= sourceBreaks[box.span + 1]);
                        if (diagnostic.status == LC_CurveOffsetStatus::Ok &&
                            profileDiagnostics.complete) {
                            double nearestCuspEndpoint = std::numeric_limits<double>::infinity();
                            for (const LC_OffsetBranch& branch : diagnostic.branches) {
                                if (branch.cubicPieces.empty()) continue;
                                if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
                                    nearestCuspEndpoint = std::min(
                                        nearestCuspEndpoint,
                                        branch.cubicPieces.front().bezier.front().distanceTo(
                                            refinedOracleCusps[nearestOracle].point));
                                }
                                if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
                                    nearestCuspEndpoint = std::min(
                                        nearestCuspEndpoint,
                                        branch.cubicPieces.back().bezier.back().distanceTo(
                                            refinedOracleCusps[nearestOracle].point));
                                }
                            }
                            const bool mappedToCollapse = std::any_of(
                                profileDiagnostics.collapsedTinyReversals.begin(),
                                profileDiagnostics.collapsedTinyReversals.end(),
                                [&](const LC_CurveOffsetTinyReversalCollapse& collapse) {
                                    return collapse.sourceT0 <= productionParameter &&
                                           productionParameter <= collapse.sourceT1 &&
                                           collapse.extent <= diagnosticOptions->tolerance.nodeMerge &&
                                           collapse.replacementPoint.distanceTo(
                                               refinedOracleCusps[nearestOracle].point) <=
                                               diagnosticOptions->tolerance.requestedGeometry;
                                });
                            CAPTURE(weightProfile, signedDistance, productionParameter,
                                    nearestCuspEndpoint, mappedToCollapse);
                            CHECK((nearestCuspEndpoint <=
                                       diagnosticOptions->tolerance.requestedGeometry ||
                                   mappedToCollapse));
                        }
                    }
                }
                if (diagnostic.status == LC_CurveOffsetStatus::Ok &&
                    profileDiagnostics.complete) {
                    const double parameterStart = domainStart.convert_to<double>();
                    const double parameterEnd = domainEnd.convert_to<double>();
                    const double requestedGeometry =
                        diagnosticOptions->tolerance.requestedGeometry;
                    for (const auto& collapse : profileDiagnostics.collapsedTinyReversals) {
                        CAPTURE(weightProfile, signedDistance, collapse.sourceT0,
                                collapse.sourceT1, collapse.extent,
                                collapse.boundedByCusps,
                                collapse.replacementPoint.x,
                                collapse.replacementPoint.y);
                        CHECK(std::isfinite(collapse.sourceT0));
                        CHECK(std::isfinite(collapse.sourceT1));
                        CHECK(std::isfinite(collapse.extent));
                        CHECK(parameterStart <= collapse.sourceT0);
                        CHECK(collapse.sourceT0 <= parameterEnd);
                        CHECK(parameterStart <= collapse.sourceT1);
                        CHECK(collapse.sourceT1 <= parameterEnd);
                        const double maximumExtent =
                            (collapse.boundedByCusps ? 2.0 : 1.0) *
                            diagnosticOptions->tolerance.nodeMerge;
                        CHECK(collapse.extent <= maximumExtent);

                        double nearestOutputEndpoint =
                            std::numeric_limits<double>::infinity();
                        for (const LC_OffsetBranch& branch : diagnostic.branches) {
                            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                                nearestOutputEndpoint = std::min(
                                    nearestOutputEndpoint,
                                    std::min(
                                        piece.bezier.front().distanceTo(
                                            collapse.replacementPoint),
                                        piece.bezier.back().distanceTo(
                                            collapse.replacementPoint)));
                            }
                        }
                        CHECK(nearestOutputEndpoint <= requestedGeometry);
                        if (collapse.boundedByCusps) {
                            const bool ownedByOracleCusp = std::any_of(
                                expectedCusps.begin(), expectedCusps.end(),
                                [&](const OracleSplineCusp& cusp) {
                                    const double parameter =
                                        cusp.parameter.convert_to<double>();
                                    return collapse.sourceT0 <= parameter &&
                                           parameter <= collapse.sourceT1 &&
                                           collapse.replacementPoint.distanceTo(
                                               cusp.point) <= requestedGeometry;
                                });
                            CHECK(ownedByOracleCusp);
                        }
                    }
                }
                if (profileDiagnostics.complete) {
                    CHECK(profileDiagnostics.candidateParameters.size() ==
                          refinedOracleCusps.size());
                    CHECK(profileDiagnostics.candidateBoxes.size() ==
                          profileDiagnostics.candidateParameters.size());
                    CHECK(std::all_of(matchedOracleCusps.begin(), matchedOracleCusps.end(),
                                      [](bool matched) { return matched; }));
                }
            }
            if (weightProfile == WeightProfile::Gradual && signedDistance > 0.0) {
                const auto diagnosticOptions =
                    LC_OffsetWorkerTolerance::directOptions(definition, sourceCheck);
                REQUIRE(diagnosticOptions);
                const auto diagnostic = LC_CurveOffset::buildDirectBranches(
                    sourceCheck,
                    LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left,
                                                    signedDistance),
                    *diagnosticOptions, LC_CurveOffset::makeDirectSourceBudget(),
                    &cuspDiagnostics);
                CHECK(generated.engineStatus.has_value());
                if (generated.engineStatus)
                    CHECK(diagnostic.status == *generated.engineStatus);
                CHECK(diagnostic.status == LC_CurveOffsetStatus::Ok);
                CHECK_FALSE(diagnostic.branches.empty());
                CHECK_FALSE(cuspDiagnostics.candidateParameters.empty());
                CHECK(cuspDiagnostics.complete);
                CHECK(cuspDiagnostics.candidateBoxes.size() ==
                      cuspDiagnostics.candidateParameters.size());
                const std::vector<double> sourceBreaks = sourceCheck.getBreakParameters();
                for (const double candidate : cuspDiagnostics.candidateParameters) {
                    std::vector<const LC_CurveOffsetCuspCandidateBox*> boxes;
                    for (const auto& box : cuspDiagnostics.candidateBoxes)
                        if (box.parameter == candidate) boxes.push_back(&box);
                    REQUIRE(boxes.size() == 1);
                    const LC_CurveOffsetCuspCandidateBox& box = *boxes.front();
                    CHECK(box.span + 1 < sourceBreaks.size());
                    CHECK(box.t0 <= candidate);
                    CHECK(candidate <= box.t1);
                    CHECK(sourceBreaks[box.span] <= box.t0);
                    CHECK(box.t1 <= sourceBreaks[box.span + 1]);
                }
                std::vector<bool> matchedOracleCusps(expectedCusps.size(), false);
                for (const double productionParameter : cuspDiagnostics.candidateParameters) {
                    double nearestParameterError = std::numeric_limits<double>::infinity();
                    std::size_t nearestOracle = 0;
                    for (std::size_t i = 0; i < expectedCusps.size(); ++i) {
                        const double error = std::abs(
                            productionParameter - expectedCusps[i].parameter.convert_to<double>());
                        if (error < nearestParameterError) {
                            nearestParameterError = error;
                            nearestOracle = i;
                        }
                    }
                    CAPTURE(productionParameter, nearestParameterError);
                    CHECK(nearestParameterError < 1e-6);
                    if (nearestParameterError < 1e-6) {
                        CHECK_FALSE(matchedOracleCusps[nearestOracle]);
                        matchedOracleCusps[nearestOracle] = true;
                    }
                }
                const std::size_t matchedCount = static_cast<std::size_t>(
                    std::count(matchedOracleCusps.begin(), matchedOracleCusps.end(), true));
                REQUIRE(expectedCusps.size() == 8);
                CHECK(cuspDiagnostics.candidateParameters.size() == expectedCusps.size());
                CHECK(matchedCount == expectedCusps.size());
                CHECK(std::all_of(matchedOracleCusps.begin(), matchedOracleCusps.end(),
                                  [](bool matched) { return matched; }));

                std::vector<RS_Vector> cuspEndpoints;
                for (const LC_OffsetBranch& branch : diagnostic.branches) {
                    if (branch.cubicPieces.empty()) continue;
                    if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                        cuspEndpoints.push_back(branch.cubicPieces.front().bezier.front());
                    if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                        cuspEndpoints.push_back(branch.cubicPieces.back().bezier.back());
                }
                for (std::size_t cusp = 0; cusp < expectedCusps.size(); ++cusp) {
                    double nearestEndpointError = std::numeric_limits<double>::infinity();
                    for (const RS_Vector& endpoint : cuspEndpoints)
                        nearestEndpointError = std::min(
                            nearestEndpointError, endpoint.distanceTo(expectedCusps[cusp].point));
                    CAPTURE(cusp, nearestEndpointError, cuspEndpoints.size());
                    bool representedByTinyCollapse = false;
                    for (const auto& collapse : cuspDiagnostics.collapsedTinyReversals) {
                        if (!collapse.boundedByCusps ||
                            std::min(std::abs(collapse.sourceT0 - expectedCusps[cusp].parameter.convert_to<double>()),
                                     std::abs(collapse.sourceT1 - expectedCusps[cusp].parameter.convert_to<double>())) >
                                1e-6 ||
                            collapse.replacementPoint.distanceTo(expectedCusps[cusp].point) >
                                diagnosticOptions->tolerance.requestedGeometry) {
                            continue;
                        }
                        double nearestBranchPoint = std::numeric_limits<double>::infinity();
                        for (const LC_OffsetBranch& branch : diagnostic.branches) {
                            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                                for (const RS_Vector& point : piece.bezier) {
                                    nearestBranchPoint = std::min(
                                        nearestBranchPoint, point.distanceTo(collapse.replacementPoint));
                                }
                            }
                        }
                        representedByTinyCollapse =
                            nearestBranchPoint <= diagnosticOptions->tolerance.requestedGeometry;
                        CAPTURE(collapse.sourceT0, collapse.sourceT1, collapse.extent,
                                collapse.replacementPoint.x, collapse.replacementPoint.y,
                                nearestBranchPoint);
                    }
                    CHECK((nearestEndpointError <= diagnosticOptions->tolerance.requestedGeometry ||
                           representedByTinyCollapse));
                }
            }
            CAPTURE(generated.engineStatus.has_value(),
                    generated.engineStatus
                        ? static_cast<int>(*generated.engineStatus)
                        : -1);
            if (gradualWeights) {
                CHECK((signedDistance < 0.0
                          ? generated.engineStatus == LC_CurveOffsetStatus::Ok
                          : generated.engineStatus == LC_CurveOffsetStatus::Ok));
            }
            if (generated.engineStatus != LC_CurveOffsetStatus::Ok) {
                REQUIRE((wideWeights || conditionedWeights));
                if (conditionedWeights) {
                    CHECK((generated.engineStatus == LC_CurveOffsetStatus::SingularOffset ||
                           generated.engineStatus == LC_CurveOffsetStatus::AmbiguousRegularity ||
                           generated.engineStatus == LC_CurveOffsetStatus::ToleranceNotMet));
                } else {
                    CHECK((generated.engineStatus == LC_CurveOffsetStatus::ToleranceNotMet ||
                           generated.engineStatus == LC_CurveOffsetStatus::SingularOffset));
                }
                CHECK(generated.refusal == LC_OffsetCurveRefusal::Engine);
                CHECK(generated.ordinaryStatus == result::OrdinaryStatus::None);
                CHECK(generated.ordinary.empty());
                CHECK_FALSE(generated.changed);
                const auto generatedWire = result::encode(generationReply, generationRequest);
                REQUIRE(generatedWire);
                CHECK(result::decode(*generatedWire, generationRequest));
                continue;
            }
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            const auto generatedWire = result::encode(generationReply, generationRequest);
            REQUIRE(generatedWire);
            CHECK(result::decode(*generatedWire, generationRequest));

            if (conditionedWeights) {
                CHECK(generated.ordinary.size() <= 256);
                const auto offsetOptions =
                    LC_OffsetWorkerTolerance::directOptions(definition, sourceCheck);
                REQUIRE(offsetOptions);
                const double geometryTolerance =
                    offsetOptions->tolerance.requestedGeometry;
                std::vector<RS_Vector> expectedPoints;
                std::vector<std::array<RS_Vector, 2>> expectedSegments;
                for (std::size_t span = sourceData.degree; span <= lastControl; ++span) {
                    const SplineOracle start{sourceData.knotslist[span]};
                    const SplineOracle end{sourceData.knotslist[span + 1]};
                    if (!(start < end)) continue;
                    const SplineOracle width = end - start;
                    std::vector<SplineOracle> parameters;
                    parameters.reserve(1100);
                    for (int sample = 0; sample <= 1024; ++sample)
                        parameters.push_back(start + width * sample / 1024);
                    for (int exponent = 4; exponent <= 48; ++exponent) {
                        const SplineOracle fraction{std::ldexp(1.0, -exponent)};
                        parameters.push_back(start + width * fraction);
                        parameters.push_back(end - width * fraction);
                    }
                    std::sort(parameters.begin(), parameters.end());
                    parameters.erase(std::unique(parameters.begin(), parameters.end()),
                                     parameters.end());
                    std::vector<RS_Vector> spanPoints;
                    for (const SplineOracle& t : parameters) {
                        const auto point = oracleOffsetPoint(
                            sourceData, t, width * SplineOracle{"1e-20"},
                            domainStart, domainEnd, SplineOracle{signedDistance});
                        spanPoints.emplace_back(point.first.convert_to<double>(),
                                                point.second.convert_to<double>());
                    }
                    for (std::size_t i = 1; i < spanPoints.size(); ++i)
                        expectedSegments.push_back({spanPoints[i - 1], spanPoints[i]});
                    expectedPoints.insert(expectedPoints.end(), spanPoints.begin(), spanPoints.end());
                }
                std::vector<RS_Vector> generatedPoints;
                std::vector<RS_Vector> generatedEndpoints;
                std::vector<std::array<RS_Vector, 2>> generatedSegments;
                for (const auto& item : generated.ordinary) {
                    REQUIRE(std::holds_alternative<RS_SplineData>(item));
                    RS_Spline piece{nullptr, std::get<RS_SplineData>(item)};
                    REQUIRE(piece.validate());
                    double pieceStart = 0.0;
                    double pieceEnd = 0.0;
                    REQUIRE(piece.getParameterDomain(pieceStart, pieceEnd));
                    LC_CurveJet endpoint;
                    REQUIRE(piece.tryEvaluateJet(pieceStart, LC_CurveEvaluationSide::Right,
                                                 endpoint));
                    generatedEndpoints.push_back(endpoint.point);
                    REQUIRE(piece.tryEvaluateJet(pieceEnd, LC_CurveEvaluationSide::Left,
                                                 endpoint));
                    generatedEndpoints.push_back(endpoint.point);
                    const std::vector<double> breaks = piece.getBreakParameters();
                    REQUIRE(breaks.size() >= 2);
                    for (std::size_t span = 0; span + 1 < breaks.size(); ++span) {
                        RS_Vector previousPoint;
                        for (int sample = 0; sample <= 32; ++sample) {
                            const double t = breaks[span] +
                                (breaks[span + 1] - breaks[span]) * sample / 32.0;
                            LC_CurveJet jet;
                            const auto side = sample == 32 ? LC_CurveEvaluationSide::Left
                                                           : LC_CurveEvaluationSide::Interior;
                            REQUIRE(piece.tryEvaluateJet(t, side, jet));
                            generatedPoints.push_back(jet.point);
                            if (sample > 0)
                                generatedSegments.push_back({previousPoint, jet.point});
                            previousPoint = jet.point;
                        }
                    }
                }
                REQUIRE_FALSE(expectedPoints.empty());
                REQUIRE_FALSE(generatedPoints.empty());
                struct DistanceWitness {
                    double distance = 0.0;
                    RS_Vector point;
                    RS_Vector nearest;
                };
                const auto pointToSegment = [](const RS_Vector& point,
                                               const std::array<RS_Vector, 2>& segment) {
                    const double dx = segment[1].x - segment[0].x;
                    const double dy = segment[1].y - segment[0].y;
                    const double lengthSquared = dx * dx + dy * dy;
                    const double fraction = lengthSquared > 0.0
                        ? std::clamp(((point.x - segment[0].x) * dx +
                                      (point.y - segment[0].y) * dy) / lengthSquared,
                                     0.0, 1.0)
                        : 0.0;
                    const RS_Vector nearest{segment[0].x + fraction * dx,
                                            segment[0].y + fraction * dy};
                    return std::pair{point.distanceTo(nearest), nearest};
                };
                const auto directedDistance = [&](const std::vector<RS_Vector>& from,
                                                  const std::vector<std::array<RS_Vector, 2>>& to) {
                    DistanceWitness witness;
                    for (const RS_Vector& point : from) {
                        double nearest = std::numeric_limits<double>::infinity();
                        RS_Vector nearestPoint;
                        for (const auto& segment : to)
                            if (const auto [distance, candidate] = pointToSegment(point, segment);
                                distance < nearest) {
                                nearest = distance;
                                nearestPoint = candidate;
                            }
                        if (nearest > witness.distance)
                            witness = {nearest, point, nearestPoint};
                    }
                    return witness;
                };
                const DistanceWitness forward = directedDistance(generatedPoints, expectedSegments);
                const DistanceWitness reverse = directedDistance(expectedPoints, generatedSegments);
                INFO("sampled offset Hausdorff bounds " << forward.distance << " at "
                     << forward.point.x << ", " << forward.point.y << " vs "
                     << forward.nearest.x << ", " << forward.nearest.y << "; reverse "
                     << reverse.distance << " at " << reverse.point.x << ", "
                     << reverse.point.y << " vs " << reverse.nearest.x << ", "
                     << reverse.nearest.y << "; points " << generatedPoints.size() << ", "
                     << expectedPoints.size());
                CHECK(forward.distance < geometryTolerance);
                CHECK(reverse.distance < geometryTolerance);
                double minimumCuspSeparation = std::numeric_limits<double>::infinity();
                for (std::size_t i = 0; i < expectedCusps.size(); ++i)
                    for (std::size_t j = i + 1; j < expectedCusps.size(); ++j)
                        minimumCuspSeparation = std::min(
                            minimumCuspSeparation,
                            expectedCusps[i].point.distanceTo(expectedCusps[j].point));
                INFO("oracle cusps=" << expectedCusps.size()
                     << ", minimum cusp separation=" << minimumCuspSeparation
                     << ", generated spline endpoints=" << generatedEndpoints.size());
                if (expectedCusps.size() > 1)
                    CHECK(minimumCuspSeparation > 1e-8);
                for (const OracleSplineCusp& cusp : expectedCusps) {
                    CAPTURE(cusp.parameter, weightProfile, signedDistance);
                    REQUIRE(cusp.span + 1 < sourceData.knotslist.size());
                    const SplineOracle ownerStart{sourceData.knotslist[cusp.span]};
                    const SplineOracle ownerEnd{sourceData.knotslist[cusp.span + 1]};
                    REQUIRE(ownerStart < ownerEnd);
                    CHECK(cusp.parameter >= ownerStart);
                    CHECK(cusp.parameter <= ownerEnd);
                    double nearestEndpoint = std::numeric_limits<double>::infinity();
                    RS_Vector nearestEndpointPoint;
                    for (const RS_Vector& endpoint : generatedEndpoints) {
                        const double distance = cusp.point.distanceTo(endpoint);
                        if (distance < nearestEndpoint) {
                            nearestEndpoint = distance;
                            nearestEndpointPoint = endpoint;
                        }
                    }
                    INFO("oracle cusp point=" << cusp.point.x << "," << cusp.point.y
                         << " nearest generated endpoint=" << nearestEndpointPoint.x << ","
                         << nearestEndpointPoint.y);
                    INFO("oracle cusp nearest branch endpoint=" << nearestEndpoint);
                    bool representedByTinyCollapse = false;
                    for (const auto& collapse : cuspDiagnostics.collapsedTinyReversals) {
                        const double parameter = cusp.parameter.convert_to<double>();
                        const double parameterError = std::min(std::abs(collapse.sourceT0 - parameter),
                                                               std::abs(collapse.sourceT1 - parameter));
                        const double sourceGeometryError =
                            collapse.replacementPoint.distanceTo(cusp.point);
                        if (!collapse.boundedByCusps || parameterError > 1e-6 ||
                            collapse.extent > 2.0 * offsetOptions->tolerance.nodeMerge ||
                            sourceGeometryError > geometryTolerance) {
                            continue;
                        }
                        double outputGeometryError = std::numeric_limits<double>::infinity();
                        for (const auto& segment : generatedSegments) {
                            const auto [distance, point] = pointToSegment(collapse.replacementPoint, segment);
                            (void)point;
                            outputGeometryError = std::min(outputGeometryError, distance);
                        }
                        CAPTURE(parameterError, collapse.extent, sourceGeometryError,
                                outputGeometryError);
                        representedByTinyCollapse = outputGeometryError < geometryTolerance;
                    }
                    CHECK((nearestEndpoint < geometryTolerance || representedByTinyCollapse));
                }
            }

            if ((degree == 1 || wideWeights) && generated.ordinary.size() > 1) {
                REQUIRE(generated.ordinary.size() == (degree == 1 ? 6 : 8));
                for (const auto& item : generated.ordinary) {
                    CAPTURE(item.index());
                    CHECK((std::holds_alternative<req::Segment>(item) ||
                           std::holds_alternative<RS_SplineData>(item)));
                }
            }

            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            RS_Spline checkedCache{nullptr, cache};
            REQUIRE(checkedCache.validate());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineRuns == 1);
            const auto validationWire = result::encode(validationReply, validationRequest);
            REQUIRE(validationWire);
            CHECK(result::decode(*validationWire, validationRequest));
        }
    }
}
