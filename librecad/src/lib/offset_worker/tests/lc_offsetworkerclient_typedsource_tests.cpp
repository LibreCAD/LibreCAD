/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Worker client typed sources: generation for every source family, fit points and edits.

#include "lc_offsetworkerclient_fixture.h"

TEST_CASE("Worker client completes a tiny offset of a high-origin thin reversed ellipse arc",
          "[lc-offsetcurve][worker-client][ellipse][regression]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("thin reversed ellipse")};
    const RS_EllipseData ellipse{{1.0e4, -1.0e4},
        {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)},
        1.0e-3, 0.2, 0.0, true};
    RS_Ellipse source{&owner, ellipse};
    source.setLayer(&layer);

    RS_OffsetData offset;
    offset.coord = ellipse.center + ellipse.majorP * 2.0;
    offset.sideFallback = offset.coord;
    offset.distance = 5.0e-7;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
    LC_DocumentModificationBatch batch;
    if (prepared.advance(batch)) {
        CHECK(prepared.outcome().sources.size() == 1);
        if (!prepared.outcome().sources.empty())
            CHECK(prepared.outcome().sources.front().complete());
        prepared.release();
        qDeleteAll(batch.entitiesToAdd);
        return;
    }

    const auto request = prepared.request(token(1));
    REQUIRE(request);
    Receipts receipts;
    REQUIRE(owned.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    const auto* produced = std::get_if<Reply::Produced>(&completion.reply().result);
    REQUIRE(produced);
    CAPTURE(produced->source.status, produced->source.engineStatus,
            produced->source.detail, produced->outputs.size());
    CHECK(produced->source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(produced->source.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().complete());
    CHECK_FALSE(batch.entitiesToAdd.empty());
    prepared.release();
    qDeleteAll(batch.entitiesToAdd);
}

TEST_CASE("Fit tolerance similarity scaling rounds outward and refuses overflow",
          "[lc-offsetcurve][worker-client][typed-source][tangents][transform][tolerance]") {
    using LC_OffsetCurveDetail::scaleToleranceOutward;
    double down = 0x1.b7cdfd9d7bdbbp-34; // binary64 1e-10; exact product rounds down
    REQUIRE(scaleToleranceOutward(down, 3.0));
    CHECK(down == 0x1.49da7e361ce4dp-32);
    double up = 0x1.a36e2eb1c432dp-14; // binary64 1e-4; exact product rounds up
    REQUIRE(scaleToleranceOutward(up, 3.0));
    CHECK(up == 0x1.3a92a30553262p-12);
    double exact = 0.125;
    REQUIRE(scaleToleranceOutward(exact, 2.0));
    CHECK(exact == 0.25);
    double overflow = std::numeric_limits<double>::max();
    CHECK_FALSE(scaleToleranceOutward(overflow, 2.0));
    CHECK(overflow == std::numeric_limits<double>::max());
    double underflow = std::numeric_limits<double>::denorm_min();
    CHECK_FALSE(scaleToleranceOutward(underflow, 0.25));
    CHECK(underflow == std::numeric_limits<double>::denorm_min());
}

TEST_CASE("Typed offset similarities transport constrained source tangents",
          "[lc-offsetcurve][worker-client][typed-source][tangents][transform]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {4, 0}}};

    RS_SplineData splineData{1, false};
    splineData.controlPoints = {{0, 0}, {4, 0}};
    splineData.knotslist = {0, 0, 1, 1};
    splineData.weights = {1, 1};
    // This sample is deliberately off the curve but within the retained fit
    // tolerance; scaling must preserve that relationship.
    splineData.fitPoints = {{0, 0}, {2, 0.75}, {4, 0}};
    splineData.fitTangentsConstrained = true;
    splineData.fitTolerance = 1.0;
    splineData.fitStartTangent = {4, 0};
    splineData.fitEndTangent = {4, 0};
    RS_Spline spline{nullptr, splineData};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());

    LC_SplinePointsData pointsData{false, false};
    pointsData.splinePoints = {{0, 0}, {2, 0}, {4, 0}};
    pointsData.fitTangentsConstrained = true;
    pointsData.fitTolerance = 1e-10;
    pointsData.fitStartTangent = {1, 0};
    pointsData.fitEndTangent = {1, 0};
    LC_SplinePoints points{nullptr, pointsData};
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(points.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(points.tryEvaluateJet(static_cast<double>(points.getSegmentCount()),
                                  LC_CurveEvaluationSide::Left, endJet));
    points.getData().fitStartTangent = startJet.first;
    points.getData().fitEndTangent = endJet.first;
    REQUIRE(points.fitTangentsMatchCurve());

    const std::array<LC_OffsetSourceGeometry, 2> sources{{
        LC_OffsetSourceGeometry{spline.getData()},
        LC_OffsetSourceGeometry{points.getData()}
    }};
    qint64 requestId = 1;
    for (const auto& source : sources) {
        CAPTURE(source.kind());
        const LC_OffsetSourceDefinition definition{source, 0.5, 1e-4, false};
        Receipts receipts;
        REQUIRE(owned.get().submit({token(requestId), Req::GenerateSource{definition, {}}},
                                  Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId++, 7);
        auto native = completion.nativeSource(attributes);
        REQUIRE(native);
        REQUIRE(native->hasGeneralizedSourceDefinition());

        for (int transform = 0; transform != 7; ++transform) {
            CAPTURE(transform);
            std::unique_ptr<RS_Entity> cloned{native->clone()};
            auto* curve = dynamic_cast<LC_OffsetCurve*>(cloned.get());
            REQUIRE(curve);
            auto expected = source.makeEntity();
            REQUIRE(expected);
            const auto apply = [transform](RS_Entity& entity) {
                if (transform == 0) entity.move({2, 3});
                if (transform == 1) entity.rotate({0, 0}, RS_Vector{0, 1});
                if (transform == 2) entity.mirror({0, 0}, {0, 1});
                if (transform == 3) entity.scale({0, 0}, {2, 2});
                if (transform == 4) entity.scale({0, 0}, {0.5, 0.5});
                if (transform == 5) entity.scale({0, 0}, {-2, -2});
                if (transform == 6) entity.scale({0, 0}, {3, 3});
            };
            apply(*expected);
            apply(*curve);
            REQUIRE(curve->hasGeneralizedSourceDefinition());
            auto actual = curve->sourceDefinition()->source.makeEntity();
            REQUIRE(actual);
            if (const auto* expectedSpline = dynamic_cast<const RS_Spline*>(expected.get())) {
                const auto* actualSpline = dynamic_cast<const RS_Spline*>(actual.get());
                REQUIRE(actualSpline);
                CHECK(actualSpline->getData().fitStartTangent == expectedSpline->getData().fitStartTangent);
                CHECK(actualSpline->getData().fitEndTangent == expectedSpline->getData().fitEndTangent);
                const double scale = transform == 3 || transform == 5 ? 2.0 : transform == 4 ? 0.5 : transform == 6 ? 3.0 : 1.0;
                CHECK(actualSpline->getData().fitTolerance == splineData.fitTolerance * scale);
                CHECK(actualSpline->fitTangentsMatchCurve());
            } else {
                const auto* expectedPoints = dynamic_cast<const LC_SplinePoints*>(expected.get());
                const auto* actualPoints = dynamic_cast<const LC_SplinePoints*>(actual.get());
                REQUIRE(expectedPoints);
                REQUIRE(actualPoints);
                CHECK(actualPoints->getData().fitStartTangent == expectedPoints->getData().fitStartTangent);
                CHECK(actualPoints->getData().fitEndTangent == expectedPoints->getData().fitEndTangent);
                const double scale = transform == 3 || transform == 5 ? 2.0 : transform == 4 ? 0.5 : transform == 6 ? 3.0 : 1.0;
                const double expectedTolerance = transform == 6
                    ? std::nextafter(pointsData.fitTolerance * scale, std::numeric_limits<double>::infinity())
                    : pointsData.fitTolerance * scale;
                CHECK(actualPoints->getData().fitTolerance == expectedTolerance);
                CHECK(actualPoints->fitTangentsMatchCurve());
            }

            // Exercise the transported definition through the actual helper,
            // where inconsistent source tangents reject regeneration.
            const LC_OffsetSourceDefinition transported = *curve->sourceDefinition();
            Receipts regeneratedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{transported, {}}},
                Client::Mode::Commit, regeneratedReceipts.into(0)));
            rt.until([&] { return regeneratedReceipts.calls[0] != 0; });
            const auto& regeneratedCompletion =
                completed(regeneratedReceipts.at(0), requestId++, 7);
            const auto& regeneratedReply =
                std::get<Reply::Native>(regeneratedCompletion.reply().result);
            REQUIRE(regeneratedReply.engineStatus);
            CHECK(*regeneratedReply.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(regeneratedReply.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            auto regenerated = regeneratedCompletion.nativeSource(attributes);
            REQUIRE(regenerated);
            REQUIRE(regenerated->hasGeneralizedSourceDefinition());
            REQUIRE(regenerated->sourceDefinition());
            const auto transportedEncoding = Req::Values::encodeSourceDefinition(transported);
            const auto regeneratedEncoding =
                Req::Values::encodeSourceDefinition(*regenerated->sourceDefinition());
            REQUIRE(transportedEncoding);
            REQUIRE(regeneratedEncoding);
            CHECK(*regeneratedEncoding == *transportedEncoding);
            CHECK(owned.get().healthyAndIdle());
            if (transform == 6) {
                const auto& originalCache = native->getData();
                const auto& scaledCache = curve->getData();
                REQUIRE(scaledCache.controlPoints.size() == originalCache.controlPoints.size());
                CHECK(scaledCache.knotslist == originalCache.knotslist);
                CHECK(scaledCache.weights == originalCache.weights);
                for (std::size_t i = 0; i < originalCache.controlPoints.size(); ++i) {
                    CHECK(scaledCache.controlPoints[i].x == originalCache.controlPoints[i].x * 3.0);
                    CHECK(scaledCache.controlPoints[i].y == originalCache.controlPoints[i].y * 3.0);
                }
                // The stored bound must be the least binary64 value that is
                // no smaller than the exact scaled bound on this platform.
                using Exact = boost::multiprecision::cpp_rational;
                const Exact scaledBound = Exact(native->checkedWorldTolerance()) * 3;
                const double transportedBound = curve->checkedWorldTolerance();
                CHECK(Exact(transportedBound) >= scaledBound);
                CHECK(Exact(std::nextafter(transportedBound, 0.0)) < scaledBound);

                Receipts validationReceipts;
                const qint64 validationId = requestId++;
                REQUIRE(owned.get().submit(
                    {token(validationId), Req::ValidateSourceCache{curve->getData(), transported, {}}},
                    Client::Mode::Commit, validationReceipts.into(0)));
                rt.until([&] { return validationReceipts.calls[0] != 0; });
                auto& validationCompletion = completed(validationReceipts.at(0), validationId, 8);
                const auto& validationReply = std::get<Reply::Native>(validationCompletion.reply().result);
                CHECK(validationReply.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validationReply.changed);
                auto revalidated = validationCompletion.nativeValidatedSource(attributes);
                REQUIRE(revalidated);
                CHECK(revalidated->isConsistent());

                REQUIRE(lc::test::ensureSettings());
                lc::test::OutputDirectory outDir("offset-scaled-tolerance");
                for (const auto format : {RS2::FormatDXFRW2018, RS2::FormatDWG2018}) {
                    RS_Graphic graphic;
                    graphic.initForNewDocument();
                    auto persisted = std::unique_ptr<RS_Entity>{curve->clone()};
                    REQUIRE(persisted);
                    RS_Layer* layer = graphic.findLayer("0");
                    REQUIRE(layer);
                    persisted->setParent(&graphic);
                    persisted->setLayer(layer);
                    graphic.addEntity(persisted.release());
                    const auto path = outDir.file(format == RS2::FormatDXFRW2018 ? "scaled.dxf" : "scaled.dwg");
                    REQUIRE(lc::test::exportDrawing(graphic, path, format));
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, format));
                    const LC_OffsetCurve* readback = nullptr;
                    for (const auto* item : reopened) {
                        if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(item)) {
                            REQUIRE(readback == nullptr);
                            readback = candidate;
                        }
                    }
                    REQUIRE(readback);
                    REQUIRE(readback->sourceDefinition());
                    CHECK(readback->isConsistent());
                    CHECK(RS_Spline::geometryFingerprint(readback->getData()) ==
                          RS_Spline::geometryFingerprint(curve->getData()));
                    CHECK(Req::Values::encodeSourceDefinition(*readback->sourceDefinition()) == transportedEncoding);
                }
            }
        }
    }

    // An overflowing retained fit tolerance must refuse the similarity
    // without changing the constrained source spline or its geometry.
    auto largeToleranceData = splineData;
    largeToleranceData.fitTolerance = std::numeric_limits<double>::max();
    RS_Spline largeNative(nullptr, largeToleranceData);
    REQUIRE(largeNative.hasCurrentFitDefinition());
    const auto beforeGeometry = RS_Spline::geometryFingerprint(largeNative.getData());
    const auto beforeMin = largeNative.getMin();
    const auto beforeMax = largeNative.getMax();
    const auto beforeChildren = largeNative.count();
    CHECK_FALSE(largeNative.tryScale({0, 0}, {2, 2}));
    CHECK(largeNative.getData().fitTolerance == std::numeric_limits<double>::max());
    CHECK(RS_Spline::geometryFingerprint(largeNative.getData()) == beforeGeometry);
    CHECK(largeNative.getMin() == beforeMin);
    CHECK(largeNative.getMax() == beforeMax);
    CHECK(largeNative.count() == beforeChildren);
    CHECK(largeNative.validate());
}

TEST_CASE("Worker client joins typed source generation for every modeled source family", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("typed source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData points{false, false};
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    LC_SplinePointsData tangentFitPoints{false, false};
    tangentFitPoints.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    tangentFitPoints.fitTangentsConstrained = true;
    tangentFitPoints.fitTolerance = 1e-10;
    LC_SplinePoints tangentFitPointEntity{nullptr, tangentFitPoints};
    LC_CurveJet tangentFitStart;
    LC_CurveJet tangentFitEnd;
    REQUIRE(tangentFitPointEntity.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, tangentFitStart));
    REQUIRE(tangentFitPointEntity.tryEvaluateJet(
        static_cast<double>(tangentFitPointEntity.getSegmentCount()),
        LC_CurveEvaluationSide::Left, tangentFitEnd));
    tangentFitPointEntity.getData().fitStartTangent = tangentFitStart.first;
    tangentFitPointEntity.getData().fitEndTangent = tangentFitEnd.first;
    REQUIRE(tangentFitPointEntity.fitTangentsMatchCurve());
    tangentFitPoints = tangentFitPointEntity.getData();
    LC_SplinePoints reversedTangentFitPointEntity{nullptr, tangentFitPoints};
    reversedTangentFitPointEntity.revertDirection();
    REQUIRE(reversedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData reversedTangentFitPoints =
        reversedTangentFitPointEntity.getData();
    const auto makeTangentFitPoints = [](std::vector<RS_Vector> points) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = std::move(points);
        data.fitTangentsConstrained = true;
        data.fitTolerance = 1e-10;
        LC_SplinePoints entity{nullptr, data};
        LC_CurveJet start;
        LC_CurveJet end;
        REQUIRE(entity.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
        REQUIRE(entity.tryEvaluateJet(static_cast<double>(entity.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left, end));
        entity.getData().fitStartTangent = start.first;
        entity.getData().fitEndTangent = end.first;
        REQUIRE(entity.fitTangentsMatchCurve());
        return entity.getData();
    };
    const LC_SplinePointsData threePointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {2, 3}, {4, 0}});
    const LC_SplinePointsData fivePointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 2}, {3, 1.5}, {4, 0}, {6, -2}});
    const LC_SplinePointsData sixPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 1}, {2, 2}, {3, 1}, {4, -1}, {5, 0}});
    const LC_SplinePointsData sevenPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 2}, {2, 2.5}, {3, 1.5}, {4, 0},
                              {5, -1}, {6, 0}});
    const LC_SplinePointsData eightPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 1.5}, {2, 2}, {3, 1}, {4, -1},
                              {5, -2}, {6, -1}, {7, 0}});
    LC_SplinePoints transformedTangentFitPointEntity{nullptr, tangentFitPoints};
    transformedTangentFitPointEntity.rotate({0, 0}, M_PI / 4.0);
    transformedTangentFitPointEntity.scale({0, 0}, {1.5, 1.5});
    transformedTangentFitPointEntity.move({1e4, -1e4});
    REQUIRE(transformedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData transformedTangentFitPoints =
        transformedTangentFitPointEntity.getData();
    LC_SplinePoints nonuniformTangentFitPointEntity{nullptr, tangentFitPoints};
    nonuniformTangentFitPointEntity.scale({0, 0}, {1.5, 0.75});
    REQUIRE(nonuniformTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData nonuniformTangentFitPoints =
        nonuniformTangentFitPointEntity.getData();
    LC_SplinePoints shearedTangentFitPointEntity{nullptr, tangentFitPoints};
    shearedTangentFitPointEntity.shear(0.4);
    REQUIRE(shearedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData shearedTangentFitPoints =
        shearedTangentFitPointEntity.getData();
    LC_SplinePointsData startOnlyTangentFitPoints = tangentFitPoints;
    startOnlyTangentFitPoints.fitEndTangent = {0, 0};
    LC_SplinePoints startOnlyTangentFitEntity{nullptr, startOnlyTangentFitPoints};
    REQUIRE(startOnlyTangentFitEntity.fitTangentsMatchCurve());
    startOnlyTangentFitPoints = startOnlyTangentFitEntity.getData();
    LC_SplinePointsData endOnlyTangentFitPoints = tangentFitPoints;
    endOnlyTangentFitPoints.fitStartTangent = {0, 0};
    LC_SplinePoints endOnlyTangentFitEntity{nullptr, endOnlyTangentFitPoints};
    REQUIRE(endOnlyTangentFitEntity.fitTangentsMatchCurve());
    endOnlyTangentFitPoints = endOnlyTangentFitEntity.getData();
    LC_SplinePointsData closedFitPoints{true, false};
    closedFitPoints.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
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
    RS_Spline periodicLinear{nullptr, RS_SplineData{1, false}};
    for (const RS_Vector& point :
         {RS_Vector{0, 0}, RS_Vector{30, -15}, RS_Vector{60, 0}, RS_Vector{55, 35}, RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodicLinear.addControlPoint(point);
    periodicLinear.setKnotVector({0, 0, .5, 1.5, 2.5, 4, 5, 5});
    periodicLinear.setClosed(true);
    auto wrappedLinear = periodicLinear.getData();
    wrappedLinear.weights.clear();
    const double pi = std::acos(-1.0);
    LC_OffsetPolylineData closedArcPolyline{{2, 0},
                                            {2, 0},
                                            true,
                                            {RS_ArcData{{0, 0}, 2, 0, pi / 2, false}, RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
                                             RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
                                             RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}};
    const auto clampedRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 2.0 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto multiSpanRationalSpline = [](const std::size_t degree) {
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
        return data;
    };
    RS_Spline tangentConstrainedSpline{nullptr, RS_SplineData{3, false}};
    REQUIRE(tangentConstrainedSpline.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    const LC_ParabolaData endpointTangentParabola = LC_ParabolaData::FromEndPointsTangents(
        {RS_Vector{7, -2}, RS_Vector{-5, 0.5}},
        {RS_Vector{-2, 9.25}, RS_Vector{-10, -6.75}});
    REQUIRE(endpointTangentParabola.isValid());
    const std::array<RS_Vector, 3> reconstructedControls{{{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}}};
    const auto reconstructedQuadraticAt = [&reconstructedControls](const double t) {
        const double u = 1.0 - t;
        return reconstructedControls[0] * (u * u) + reconstructedControls[1] * (2.0 * u * t) +
               reconstructedControls[2] * (t * t);
    };
    const std::vector<RS_Vector> reconstructedSamples{
        reconstructedQuadraticAt(0.0), reconstructedQuadraticAt(0.3),
        reconstructedQuadraticAt(0.7), reconstructedQuadraticAt(1.0)};
    const auto reconstructedParabolas = LC_ParabolaData::From4Points(reconstructedSamples);
    const auto reconstructedParabola = std::find_if(
        reconstructedParabolas.begin(), reconstructedParabolas.end(),
        [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(reconstructedParabola != reconstructedParabolas.end());
    const std::array<RS_Vector, 3> secondParabolaControls{{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}};
    const auto secondParabolaAt = [&secondParabolaControls](const double t) {
        const double u = 1.0 - t;
        return secondParabolaControls[0] * (u * u) + secondParabolaControls[1] * (2.0 * u * t) + secondParabolaControls[2] * (t * t);
    };
    const std::vector<RS_Vector> secondParabolaSamples{secondParabolaAt(0.0), secondParabolaAt(0.3), secondParabolaAt(0.7),
                                                       secondParabolaAt(1.0)};
    const auto secondParabolas = LC_ParabolaData::From4Points(secondParabolaSamples);
    const auto secondParabola =
        std::find_if(secondParabolas.begin(), secondParabolas.end(), [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(secondParabola != secondParabolas.end());
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, .2);
    mixedBulgePolyline.addVertex({8, 0}, -.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgeSource = LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgeSource);
    REQUIRE(mixedBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const LC_HyperbolaData reversedBoundsHyperbolaData{{-5.0, 9.0}, {6.128355544951824, -5.142300877492315}, 1.5, 1.7, -1.9, false};
    const LC_HyperbolaData translatedThinLeftHyperbolaData{{350.0, -275.0}, {17.32050807568877, 10.0}, 0.2, -1.4, 1.8, true};
    std::vector<LC_OffsetSourceGeometry> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{points},
        LC_OffsetSourceGeometry{fitPoints},
        LC_OffsetSourceGeometry{degreeOne},
        LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{*reconstructedParabola},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{
            LC_OffsetPolylineData{{0, 0}, {2, 2}, false, {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{
            {0, 0},
            {0, 0},
            true,
            {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}}, RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}}},
        LC_OffsetSourceGeometry{wrapped},
        LC_OffsetSourceGeometry{closedArcPolyline},
        LC_OffsetSourceGeometry{wrappedLinear},
        LC_OffsetSourceGeometry{clampedRationalSpline(4)},
        LC_OffsetSourceGeometry{clampedRationalSpline(5)},
        LC_OffsetSourceGeometry{clampedRationalSpline(6)},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{12, -7}, {3, 1}, 1.2, -2.0, 1.8, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {100, 0}, .03, 0, 0, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, .25, 1.5, true}},
        LC_OffsetSourceGeometry{closedFitPoints},
        LC_OffsetSourceGeometry{RS_CircleData{{5, -2}, 2}},
        LC_OffsetSourceGeometry{RS_ArcData{{3, -4}, 4, .25, 1.5, true}},
        LC_OffsetSourceGeometry{RS_LineData{{1.0e9, -2.0e9}, {1.0e9 + 1000.0, -2.0e9 + 250.0}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{4.0, -3.0}, RS_Vector{15.0, 3.0}, RS_Vector{19.0, -5.0}}}},
        LC_OffsetSourceGeometry{endpointTangentParabola},
        LC_OffsetSourceGeometry{tangentConstrainedSpline.getData()},
        *mixedBulgeSource,
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0.0, 0.0}, {17.32050807568877, 10.0}, 0.2, -1.4, 1.8, true}},
        LC_OffsetSourceGeometry{*secondParabola}};
    struct MultiSpanRationalFixture { std::size_t index; std::size_t degree; };
    std::vector<MultiSpanRationalFixture> multiSpanRationalFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        multiSpanRationalFixtures.push_back({sources.size(), degree});
        sources.emplace_back(LC_OffsetSourceGeometry{multiSpanRationalSpline(degree)});
    }
    struct DegreeMultiplicityCornerFixture {
        std::size_t index;
        std::size_t degree;
        double joinAngle;
        double signedDistance;
        RS_Vector translation;
        double rotation;
    };
    std::vector<DegreeMultiplicityCornerFixture> degreeMultiplicityCornerFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        const double alpha = std::atan2(2.0 * std::sin(M_PI / static_cast<double>(degree)), 4.0 / static_cast<double>(degree));
        for (const double joinAngle : {M_PI / 6.0, M_PI / 2.0, 5.0 * M_PI / 6.0}) {
            for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                    for (const double signedDistance : {-0.1, 0.1}) {
                        RS_SplineData corner;
                        corner.degree = degree;
                        corner.type = RS_SplineData::SplineType::ClampedOpen;
                        corner.savedOpenType = corner.type;
                        for (std::size_t i = 0; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            corner.controlPoints.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
                            corner.weights.push_back(0.75 + 0.25 * t);
                        }
                        const double cornerHeading = joinAngle - 2.0 * alpha;
                        const double cosine = std::cos(cornerHeading);
                        const double sine = std::sin(cornerHeading);
                        for (std::size_t i = 1; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            const double x = 4.0 * t;
                            const double y = 2.0 * std::sin(M_PI * t);
                            corner.controlPoints.emplace_back(4.0 + cosine * x - sine * y, sine * x + cosine * y);
                            corner.weights.push_back(1.0 + 0.25 * t);
                        }
                        corner.knotslist.insert(corner.knotslist.end(), degree + 1, 0.0);
                        corner.knotslist.insert(corner.knotslist.end(), degree, 0.5);
                        corner.knotslist.insert(corner.knotslist.end(), degree + 1, 1.0);
                        const double cosineRotation = std::cos(rotation);
                        const double sineRotation = std::sin(rotation);
                        for (RS_Vector& point : corner.controlPoints) {
                            point = {cosineRotation * point.x - sineRotation * point.y + translation.x,
                                     sineRotation * point.x + cosineRotation * point.y + translation.y};
                        }
                        degreeMultiplicityCornerFixtures.push_back(
                            {sources.size(), degree, joinAngle, signedDistance, translation, rotation});
                        sources.emplace_back(LC_OffsetSourceGeometry{corner});
                    }
                }
            }
        }
    }
    constexpr std::array<double, 7> broadWeights{0.45, 2.1, 0.6, 1.8, 0.8, 1.4, 2.4};
    const auto degreeMinusOneMultiplicitySpline = [&broadWeights](const std::size_t degree, const double interiorKnot, const std::size_t weightProfile) {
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
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree - 1, interiorKnot);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    struct DegreeMinusOneMultiplicityFixture {
        std::size_t index;
        std::size_t degree;
        double signedDistance;
        RS_Vector translation;
        double rotation;
    };
    std::vector<DegreeMinusOneMultiplicityFixture> degreeMinusOneMultiplicityFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        for (const std::size_t weightProfile : {0U, 1U}) {
            for (const double interiorKnot : {0.05, 0.15, 0.37, 0.63, 0.85, 0.95}) {
                for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                    for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                        for (const double signedDistance : {-0.1, 0.1}) {
                                const bool nearEndKnot = interiorKnot == 0.05 || interiorKnot == 0.15 ||
                                    interiorKnot == 0.85 || interiorKnot == 0.95;
                                if (nearEndKnot &&
                                    (weightProfile != 0 || translation.x != 0.0 || translation.y != 0.0 || rotation != 0.0))
                                    continue;
                            RS_SplineData spline = degreeMinusOneMultiplicitySpline(degree, interiorKnot, weightProfile);
                            const double cosine = std::cos(rotation);
                            const double sine = std::sin(rotation);
                            for (RS_Vector& point : spline.controlPoints) {
                                point = {cosine * point.x - sine * point.y + translation.x, sine * point.x + cosine * point.y + translation.y};
                            }
                            degreeMinusOneMultiplicityFixtures.push_back({sources.size(), degree, signedDistance, translation, rotation});
                            sources.emplace_back(LC_OffsetSourceGeometry{spline});
                        }
                    }
                }
            }
        }
    }
    const std::size_t rotatedWideAxisEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, 1.4, false}});
    const std::size_t rotatedWideAxisReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 1.4, 0.2, true}});
    const std::size_t rotatedWideAxisNearCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisAtCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisOverCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisOutwardNearCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisNearCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisReversedNearCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t rotatedWideAxisAtCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisOverCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisAtCuspReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t rotatedWideAxisOverCuspReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t tangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{tangentFitPoints});
    const std::size_t reversedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTangentFitPoints});
    const std::size_t transformedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{transformedTangentFitPoints});
    const std::size_t nonuniformTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{nonuniformTangentFitPoints});
    const std::size_t shearedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{shearedTangentFitPoints});
    const std::size_t startOnlyTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{startOnlyTangentFitPoints});
    const std::size_t endOnlyTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{endOnlyTangentFitPoints});
    const std::size_t threePointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{threePointTangentFitPoints});
    const std::size_t fivePointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{fivePointTangentFitPoints});
    const std::size_t sixPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{sixPointTangentFitPoints});
    const std::size_t sevenPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{sevenPointTangentFitPoints});
    const std::size_t eightPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{eightPointTangentFitPoints});
    const std::size_t reversedBoundsHyperbolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t reversedBoundsHyperbolaFarFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t translatedThinHyperbolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t translatedThinHyperbolaFarFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t smallCircleFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{{0.0, 0.0}, 2e-4}});
    const std::size_t largeCircleFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{{1e10, -1e10}, 2e4}});
    const LC_ParabolaData nearParallelParabola = LC_ParabolaData::FromEndPointsTangents(
        {{{0.0, 0.0}, {10.0, 0.0}}}, {{{1.0, 1e-8}, {1.0, -1e-8}}});
    REQUIRE(nearParallelParabola.isValid());
    const std::size_t nearParallelParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{nearParallelParabola});
    constexpr double largeOriginParabolaScale = 1e4;
    const RS_Vector largeOriginParabolaOrigin{1e6, -2e6};
    const LC_ParabolaData largeOriginParabola{
        {largeOriginParabolaOrigin, largeOriginParabolaOrigin + RS_Vector{5.0 * largeOriginParabolaScale, 10.0 * largeOriginParabolaScale},
         largeOriginParabolaOrigin + RS_Vector{10.0 * largeOriginParabolaScale, 0.0}}};
    REQUIRE(largeOriginParabola.isValid());
    const std::size_t largeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    constexpr double translatedSmallParabolaScale = 1e-3;
    const RS_Vector translatedSmallParabolaOrigin{10.0, -20.0};
    const LC_ParabolaData translatedSmallParabola{
        {translatedSmallParabolaOrigin,
         translatedSmallParabolaOrigin + RS_Vector{5.0 * translatedSmallParabolaScale, 10.0 * translatedSmallParabolaScale},
         translatedSmallParabolaOrigin + RS_Vector{10.0 * translatedSmallParabolaScale, 0.0}}};
    REQUIRE(translatedSmallParabola.isValid());
    const std::size_t translatedSmallParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    constexpr double smallLargeOriginParabolaScale = 1e-2;
    const RS_Vector smallLargeOriginParabolaOrigin{1e6, -2e6};
    const LC_ParabolaData smallLargeOriginParabola{
        {smallLargeOriginParabolaOrigin,
         smallLargeOriginParabolaOrigin + RS_Vector{5.0 * smallLargeOriginParabolaScale, 10.0 * smallLargeOriginParabolaScale},
         smallLargeOriginParabolaOrigin + RS_Vector{10.0 * smallLargeOriginParabolaScale, 0.0}}};
    REQUIRE(smallLargeOriginParabola.isValid());
    const std::size_t smallLargeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{smallLargeOriginParabola});
    constexpr double rotatedSmallLargeOriginParabolaScale = 1e-2;
    constexpr double rotatedSmallLargeOriginParabolaAngle = 0.6435011087932844;
    const RS_Vector rotatedSmallLargeOriginParabolaOrigin{1e6, -2e6};
    const auto rotateScaleTranslateParabolaPoint = [&](const RS_Vector& point) {
        return rotatedSmallLargeOriginParabolaOrigin +
               (point * rotatedSmallLargeOriginParabolaScale).rotated(rotatedSmallLargeOriginParabolaAngle);
    };
    const LC_ParabolaData rotatedSmallLargeOriginParabola{{rotateScaleTranslateParabolaPoint({0.0, 0.0}),
                                                           rotateScaleTranslateParabolaPoint({5.0, 10.0}),
                                                           rotateScaleTranslateParabolaPoint({10.0, 0.0})}};
    REQUIRE(rotatedSmallLargeOriginParabola.isValid());
    const std::size_t rotatedSmallLargeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{rotatedSmallLargeOriginParabola});
    const RS_Vector reversedTraversalParabolaOrigin{2.0, -3.0};
    const LC_ParabolaData reversedTraversalParabola{
        {reversedTraversalParabolaOrigin + RS_Vector{10.0, 0.0},
         reversedTraversalParabolaOrigin + RS_Vector{5.0, 10.0}, reversedTraversalParabolaOrigin}};
    REQUIRE(reversedTraversalParabola.isValid());
    const std::size_t reversedTraversalParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTraversalParabola});
    const double arcSeam = 1e-4;
    const std::size_t nearFullArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{
        RS_ArcData{{3.0, -4.0}, 4.0, arcSeam, 2.0 * M_PI - arcSeam, false}});
    constexpr double narrowArcSeam = 1e-8;
    const RS_ArcData narrowSeamArc{{3.0, -4.0}, 4.0,
        narrowArcSeam, 2.0 * M_PI - narrowArcSeam, false};
    REQUIRE(narrowSeamArc.isValid());
    const std::size_t narrowSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{narrowSeamArc});
    const RS_ArcData reversedNarrowSeamArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - narrowArcSeam, narrowArcSeam, true};
    REQUIRE(reversedNarrowSeamArc.isValid());
    const std::size_t reversedNarrowSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedNarrowSeamArc});
    const RS_ArcData shortSeamCrossingArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - arcSeam, arcSeam, false};
    REQUIRE(shortSeamCrossingArc.isValid());
    const std::size_t shortSeamCrossingArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{shortSeamCrossingArc});
    const RS_ArcData narrowShortSeamArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - narrowArcSeam, narrowArcSeam, false};
    REQUIRE(narrowShortSeamArc.isValid());
    const std::size_t narrowShortSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{narrowShortSeamArc});
    const RS_ArcData reversedNarrowShortSeamArc{{3.0, -4.0}, 4.0,
        narrowArcSeam, 2.0 * M_PI - narrowArcSeam, true};
    REQUIRE(reversedNarrowShortSeamArc.isValid());
    const std::size_t reversedNarrowShortSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedNarrowShortSeamArc});
    const std::size_t scaledLineFixtureStart = sources.size();
    const std::size_t mixedBulgeFixture = scaledLineFixtureStart - 4;
    std::vector<double> scaledLineScales;
    std::vector<double> scaledLineDistances;
    const std::array<std::pair<RS_Vector, RS_Vector>, 3> lineProfiles{{
        {{0.0, 0.0}, {10.0, 0.0}},
        {{0.0, 0.0}, {6.0, 8.0}},
        {{6.0, 8.0}, {0.0, 0.0}},
    }};
    for (const double scale : {1e-6, 1e-8, 1.0, 1e8, 1e10}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (const auto& [start, end] : lineProfiles) {
                sources.emplace_back(LC_OffsetSourceGeometry{
                    RS_LineData{start * scale + translation, end * scale + translation}});
                scaledLineScales.push_back(scale);
                scaledLineDistances.push_back(.02 * scale);
            }
        }
    }
    const std::size_t scaledLineFixtureEnd = sources.size();
    struct ScaledCircleFixture {
        std::size_t fixture;
        double scale;
        bool inward;
    };
    std::vector<ScaledCircleFixture> scaledCircleFixtures;
    for (const double scale : {1e-6, 1e-4, 1.0, 1e4, 1e8}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector center{translationRatio * scale, -translationRatio * scale};
            for (const bool inward : {false, true}) {
                const std::size_t fixture = sources.size();
                sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{center, 2.0 * scale}});
                scaledCircleFixtures.push_back({fixture, scale, inward});
            }
        }
    }
    std::vector<std::pair<std::size_t, double>> thinEllipseFixtures;
    for (const double major : {10.0, 100.0}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{{0.0, 0.0}, {major, 0.0}, 1e-4, 0.0, 0.0, false}});
        thinEllipseFixtures.emplace_back(fixture, 0.001 * major);
    }
    std::vector<std::pair<std::size_t, double>> thinEllipseCuspFixtures;
    std::vector<std::pair<std::size_t, std::size_t>> expectedVanishingThinCuspFixtures;
    std::vector<std::size_t> expectedSingularThinCuspFixtures;
    std::vector<std::size_t> expectedLimitExceededProduceFixtures;
    std::vector<std::size_t> expectedAmbiguousTopologyProduceFixtures;
    // This exact-curvature interior offset may be conservatively refused on some platforms.
    std::vector<std::size_t> platformDependentAmbiguousTopologyProduceFixtures;
    expectedLimitExceededProduceFixtures.push_back(rotatedWideAxisAtCuspEllipseFixture);
    std::vector<std::size_t> reversed100To1InteriorPickFixtures;
    std::vector<std::size_t> reversed100To1ExteriorPickFixtures;
    std::vector<std::size_t> reversed1000To1ExteriorPickFixtures;
    std::vector<std::size_t> reversed1000To1InteriorPickFixtures;
    const std::array<RS_EllipseData, 79> thinCuspEllipses{{
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false},
        {{100.0, -100.0}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {0.0, 100.0}, 1e-4, 0.0, 0.0, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.0, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-3, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, 0.0, true},
        {{1e7, -1e7}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, 0.0, true},
        {{1e7, -1e7}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, 0.0, true},
    }};
    for (std::size_t profile = 0; profile < thinCuspEllipses.size(); ++profile) {
        const RS_EllipseData& ellipse = thinCuspEllipses[profile];
        std::vector<double> cuspDistances;
        switch (profile) {
            case 0:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 1:
                cuspDistances = {1.0e-6};
                break;
            case 7:
            case 8:
                cuspDistances = {1.1e-6};
                break;
            case 9:
                cuspDistances = {-1.1e-6};
                break;
            case 11:
                cuspDistances = {-0.5e-6};
                break;
            case 12:
                cuspDistances = {1.0e-6};
                break;
            case 13:
            case 14:
                cuspDistances = {-1.0e-6};
                break;
            case 15:
                cuspDistances = {0.9e-4};
                break;
            case 16:
                cuspDistances = {1.0e-4};
                break;
            case 17:
                cuspDistances = {1.1e-4};
                break;
            case 18:
                cuspDistances = {0.9e-2};
                break;
            case 19:
                cuspDistances = {1.0e-2};
                break;
            case 20:
                cuspDistances = {1.1e-2};
                break;
            case 21:
                cuspDistances = {0.9e-6};
                break;
            case 22:
                cuspDistances = {1.0e-6};
                break;
            case 23:
                cuspDistances = {1.1e-6};
                break;
            case 24:
                cuspDistances = {0.9e-6};
                break;
            case 25:
                cuspDistances = {1.0e-6};
                break;
            case 26:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 27:
                cuspDistances = {-0.9e-6, -1.0e-6, -1.1e-6};
                break;
            case 28:
                cuspDistances = {0.9};
                break;
            case 29:
                cuspDistances = {1.0};
                break;
            case 30:
                cuspDistances = {1.1};
                break;
            case 31:
                cuspDistances = {0.9 * 100.0 / 9.0};
                break;
            case 32:
                cuspDistances = {100.0 / 9.0};
                break;
            case 33:
                cuspDistances = {1.1 * 100.0 / 9.0};
                break;
            case 34:
                cuspDistances = {22.5};
                break;
            case 35:
                cuspDistances = {25.0};
                break;
            case 36:
                cuspDistances = {27.5};
                break;
            case 37:
                cuspDistances = {40.0};
                break;
            case 38:
                cuspDistances = {400.0 / 9.0};
                break;
            case 39:
                cuspDistances = {440.0 / 9.0};
                break;
            case 40:
                cuspDistances = {57.6};
                break;
            case 41:
                cuspDistances = {64.0};
                break;
            case 42:
                cuspDistances = {70.4};
                break;
            case 43:
                cuspDistances = {9000.0 / 121.0};
                break;
            case 44:
                cuspDistances = {11000.0 / 121.0};
                break;
            case 45:
                cuspDistances = {10000.0 / 121.0};
                break;
            case 46:
                cuspDistances = {36000.0 / 441.0};
                break;
            case 47:
                cuspDistances = {40000.0 / 441.0};
                break;
            case 48:
                cuspDistances = {44000.0 / 441.0};
                break;
            case 49:
                cuspDistances = {144000.0 / 1681.0};
                break;
            case 50:
                cuspDistances = {160000.0 / 1681.0};
                break;
            case 51:
                cuspDistances = {176000.0 / 1681.0};
                break;
            case 52:
                cuspDistances = {576000.0 / 6561.0};
                break;
            case 53:
                cuspDistances = {640000.0 / 6561.0};
                break;
            case 54:
                cuspDistances = {704000.0 / 6561.0};
                break;
            case 55:
                cuspDistances = {2304000.0 / 25921.0};
                break;
            case 56:
                cuspDistances = {2560000.0 / 25921.0};
                break;
            case 57:
                cuspDistances = {2816000.0 / 25921.0};
                break;
            case 58:
                cuspDistances = {9216000.0 / 103041.0};
                break;
            case 59:
                cuspDistances = {10240000.0 / 103041.0};
                break;
            case 60:
                cuspDistances = {11264000.0 / 103041.0};
                break;
            case 61:
                cuspDistances = {36864000.0 / 410881.0};
                break;
            case 62:
                cuspDistances = {40960000.0 / 410881.0};
                break;
            case 63:
                cuspDistances = {45056000.0 / 410881.0};
                break;
            case 64:
                cuspDistances = {147456000.0 / 1640961.0};
                break;
            case 65:
                cuspDistances = {163840000.0 / 1640961.0};
                break;
            case 66:
                cuspDistances = {180224000.0 / 1640961.0};
                break;
            case 67:
                cuspDistances = {90.0};
                break;
            case 68:
                cuspDistances = {100.0};
                break;
            case 69:
                cuspDistances = {110.0};
                break;
            case 70:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 71:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 72:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 73:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 74:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 75:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 76:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 77:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 78:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            default:
                cuspDistances = {0.5e-6};
                break;
        }
        for (const double cuspDistance : cuspDistances) {
            const std::size_t fixture = sources.size();
            sources.emplace_back(LC_OffsetSourceGeometry{ellipse});
            thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
            if (profile == 36) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 3);
            }
            else if (profile == 39) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 42) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 44) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 48) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 51) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 54) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 57) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 60) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 63) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 66) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 69) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 68) {
                expectedSingularThinCuspFixtures.push_back(fixture);
            }
            else if (profile == 75 && cuspDistance >= 1.0e-6) {
                expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
            }
            else if (profile == 78 && cuspDistance >= 1.0e-6) {
                expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
            }
        }
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[70]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[71]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[71]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[72]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[72]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[73]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[73]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
        if (cuspDistance == 1.0e-4)
            platformDependentAmbiguousTopologyProduceFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[74]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[74]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-6, 1.0e-6, 1.1e-6}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[75]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-6, 1.0e-6, 1.1e-6}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[75]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        if (cuspDistance >= 1.0e-6)
            expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[76]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[76]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[77]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[77]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    const std::size_t translatedThinEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{{1e8, -1e8}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false}});
    thinEllipseFixtures.emplace_back(translatedThinEllipseFixture, 0.1);
    std::vector<std::pair<std::size_t, double>> thinEllipseArcFixtures;
    const std::array<RS_EllipseData, 15> thinEllipseArcs{{
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.25, 1.5, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 1.5, 0.25, true},
        {{1e8, -1e8}, {100.0, 0.0}, 1e-4, 0.25, 1.5, false},
        {{1e8, -1e8}, {100.0, 0.0}, 1e-4, 1.5, 0.25, true},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.25, 1.5, false},
        {{1e8, -1e8}, {50.0, 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 1.5, 0.25, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 2.0 * M_PI - 0.1, 0.1, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.1, 2.0 * M_PI - 0.1, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 2.0 * M_PI - 0.1, 0.1, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .1, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .2, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .4, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .1, -.45, .75, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .2, -.45, .75, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .4, -.45, .75, true},
    }};
    for (const RS_EllipseData& arc : thinEllipseArcs) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{arc});
        thinEllipseArcFixtures.emplace_back(fixture, 0.1);
    }
    std::vector<std::size_t> negativeSplinePointsFixtures;
    auto appendNegativeSplinePointsFixture = [&](const LC_SplinePointsData& source) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{source});
        negativeSplinePointsFixtures.push_back(fixture);
    };
    LC_SplinePointsData stationarySplinePoints{false, false};
    stationarySplinePoints.useControlPoints = true;
    stationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}};
    const std::size_t stationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{stationarySplinePoints});
    appendNegativeSplinePointsFixture(stationarySplinePoints);
    LC_SplinePointsData multipleStationarySplinePoints{false, false};
    multipleStationarySplinePoints.useControlPoints = true;
    multipleStationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                                                    {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    const std::size_t multipleStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{multipleStationarySplinePoints});
    appendNegativeSplinePointsFixture(multipleStationarySplinePoints);
    LC_SplinePointsData stationaryPlateauSplinePoints{false, false};
    stationaryPlateauSplinePoints.useControlPoints = true;
    stationaryPlateauSplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                                                    {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    const std::size_t stationaryPlateauSplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{stationaryPlateauSplinePoints});
    appendNegativeSplinePointsFixture(stationaryPlateauSplinePoints);
    LC_SplinePointsData leadingStationarySplinePoints{false, false};
    leadingStationarySplinePoints.useControlPoints = true;
    leadingStationarySplinePoints.controlPoints = {{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    const std::size_t leadingStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{leadingStationarySplinePoints});
    appendNegativeSplinePointsFixture(leadingStationarySplinePoints);
    LC_SplinePointsData trailingStationarySplinePoints{false, false};
    trailingStationarySplinePoints.useControlPoints = true;
    trailingStationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}};
    const std::size_t trailingStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{trailingStationarySplinePoints});
    appendNegativeSplinePointsFixture(trailingStationarySplinePoints);
    const std::size_t negativeTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(tangentFitPoints);
    const std::size_t negativeReversedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(reversedTangentFitPoints);
    const std::size_t negativeTransformedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(transformedTangentFitPoints);
    const std::size_t negativeNonuniformTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(nonuniformTangentFitPoints);
    const std::size_t negativeShearedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(shearedTangentFitPoints);
    const std::size_t negativeStartOnlyTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(startOnlyTangentFitPoints);
    const std::size_t negativeEndOnlyTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(endOnlyTangentFitPoints);
    const std::size_t negativeThreePointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(threePointTangentFitPoints);
    const std::size_t negativeFivePointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(fivePointTangentFitPoints);
    const std::size_t negativeSixPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(sixPointTangentFitPoints);
    const std::size_t negativeSevenPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(sevenPointTangentFitPoints);
    const std::size_t negativeEightPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(eightPointTangentFitPoints);
    struct ClosedStationaryFixture {
        std::size_t positive;
        std::size_t negative;
        double pickParameter;
    };
    std::vector<ClosedStationaryFixture> closedStationarySplinePointsFixtures;
    const std::array<std::vector<RS_Vector>, 2> closedStationaryProfiles{{
        {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {-1, -1}},
        {{0, 0}, {0, 0}, {10, 0}, {13, 8}, {4, 13}, {0, 0}},
    }};
    for (std::size_t profile = 0; profile < closedStationaryProfiles.size(); ++profile) {
        LC_SplinePointsData closedStationary{true, false};
        closedStationary.useControlPoints = true;
        closedStationary.controlPoints = closedStationaryProfiles[profile];
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{closedStationary});
        const std::size_t negativeFixture = sources.size();
        appendNegativeSplinePointsFixture(closedStationary);
        closedStationarySplinePointsFixtures.push_back(
            {fixture, negativeFixture, profile == 0 ? 0.5 : 2.5});
    }
    LC_SplinePointsData closedControlPoints{true, false};
    closedControlPoints.useControlPoints = true;
    closedControlPoints.controlPoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    const std::size_t closedControlPointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{closedControlPoints});
    for (const double bulge : {0.2, 2.0}) {
        RS_Polyline openArcLine;
        openArcLine.addVertex({0.0, 0.0}, bulge);
        openArcLine.addVertex({2.0, 0.0});
        openArcLine.addVertex({2.0, 2.0});
        openArcLine.endPolyline();
        const auto openArcLineSource = LC_OffsetSourceGeometry::capture(openArcLine);
        REQUIRE(openArcLineSource);
        sources.emplace_back(*openArcLineSource);
    }
    RS_Polyline scaledMajorSweep;
    scaledMajorSweep.addVertex({1e6, -2e6}, 2.0);
    scaledMajorSweep.addVertex({1e6 + 2e4, -2e6});
    scaledMajorSweep.addVertex({1e6 + 2e4, -2e6 + 2e4});
    scaledMajorSweep.endPolyline();
    const auto scaledMajorSweepSource = LC_OffsetSourceGeometry::capture(scaledMajorSweep);
    REQUIRE(scaledMajorSweepSource);
    const std::size_t scaledMajorSweepFixture = sources.size();
    sources.emplace_back(*scaledMajorSweepSource);
    RS_Polyline scaledCorner;
    scaledCorner.addVertex({10.0, -20.0}, 0.2);
    scaledCorner.addVertex({10.002, -20.0});
    scaledCorner.addVertex({10.002, -19.998});
    scaledCorner.endPolyline();
    const auto scaledCornerSource = LC_OffsetSourceGeometry::capture(scaledCorner);
    REQUIRE(scaledCornerSource);
    const std::size_t scaledCornerFixture = sources.size();
    sources.emplace_back(*scaledCornerSource);
    RS_Polyline scaledCornerAtLargerScale;
    scaledCornerAtLargerScale.addVertex({10.0, -20.0}, 0.2);
    scaledCornerAtLargerScale.addVertex({10.02, -20.0});
    scaledCornerAtLargerScale.addVertex({10.02, -19.98});
    scaledCornerAtLargerScale.endPolyline();
    const auto scaledCornerAtLargerScaleSource = LC_OffsetSourceGeometry::capture(scaledCornerAtLargerScale);
    REQUIRE(scaledCornerAtLargerScaleSource);
    const std::size_t scaledCornerAtLargerScaleFixture = sources.size();
    sources.emplace_back(*scaledCornerAtLargerScaleSource);
    RS_Polyline scaledCornerLarge;
    scaledCornerLarge.addVertex({1e6, -2e6}, 0.2);
    scaledCornerLarge.addVertex({1e6 + 2e4, -2e6});
    scaledCornerLarge.addVertex({1e6 + 2e4, -2e6 + 2e4});
    scaledCornerLarge.endPolyline();
    const auto scaledCornerLargeSource = LC_OffsetSourceGeometry::capture(scaledCornerLarge);
    REQUIRE(scaledCornerLargeSource);
    const std::size_t scaledCornerLargeFixture = sources.size();
    sources.emplace_back(*scaledCornerLargeSource);
    const std::array<std::size_t, 2> initialCircleFixtures{{smallCircleFixture, largeCircleFixture}};
    std::vector<std::pair<LC_OffsetSourceDefinition, RS_SplineData>> cacheCandidates;
    std::size_t multiBranchCacheCount = 0;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        const qint64 requestId = static_cast<qint64>(i + 1);
        const auto scaledCircle = std::find_if(scaledCircleFixtures.begin(), scaledCircleFixtures.end(),
            [i](const auto& fixture) { return fixture.fixture == i; });
        const auto thinEllipse =
            std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseCusp = std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                                  [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseArc = std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                                 [i](const auto& fixture) { return fixture.first == i; });
        const bool negativeSplinePoints = std::find(negativeSplinePointsFixtures.begin(),
                                                    negativeSplinePointsFixtures.end(), i) !=
            negativeSplinePointsFixtures.end();
        const auto multiSpanRational = std::find_if(multiSpanRationalFixtures.begin(),
            multiSpanRationalFixtures.end(), [i](const MultiSpanRationalFixture& fixture) {
                return fixture.index == i;
            });
        const auto degreeMultiplicityCorner = std::find_if(
            degreeMultiplicityCornerFixtures.begin(), degreeMultiplicityCornerFixtures.end(),
            [i](const DegreeMultiplicityCornerFixture& fixture) { return fixture.index == i; });
        const auto degreeMinusOneMultiplicity = std::find_if(
            degreeMinusOneMultiplicityFixtures.begin(), degreeMinusOneMultiplicityFixtures.end(),
            [i](const DegreeMinusOneMultiplicityFixture& fixture) { return fixture.index == i; });
        const double sourceDistance = negativeSplinePoints                                                      ? -.25
            : i >= scaledLineFixtureStart && i < scaledLineFixtureEnd
            ? scaledLineDistances[i - scaledLineFixtureStart]
            : degreeMinusOneMultiplicity != degreeMinusOneMultiplicityFixtures.end()        ? degreeMinusOneMultiplicity->signedDistance
            : degreeMultiplicityCorner != degreeMultiplicityCornerFixtures.end()             ? degreeMultiplicityCorner->signedDistance
            : multiSpanRational != multiSpanRationalFixtures.end()                           ? .15
            : scaledCircle != scaledCircleFixtures.end()                                 ? 0.2 * scaledCircle->scale
            : thinEllipseCusp != thinEllipseCuspFixtures.end()                           ? thinEllipseCusp->second
            : thinEllipse != thinEllipseFixtures.end()                                   ? thinEllipse->second
            : thinEllipseArc != thinEllipseArcFixtures.end()                             ? thinEllipseArc->second
            : (i == narrowShortSeamArcFixture || i == reversedNarrowShortSeamArcFixture) ? 1e-6
            : i == mixedBulgeFixture                                                     ? -.25
            : i == smallCircleFixture                                                    ? 2e-5
            : i == largeCircleFixture                                                    ? 2e3
            : i == nearParallelParabolaFixture                                           ? .01
            : i == rotatedWideAxisEllipseArcFixture ||
                  i == rotatedWideAxisReversedEllipseArcFixture                          ? .1
            : i == rotatedWideAxisNearCuspEllipseFixture                                 ? 2.4
            : i == rotatedWideAxisAtCuspEllipseFixture                                   ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspEllipseFixture                                 ? 1.1 * (16.0 / 6.0)
            : i == rotatedWideAxisOutwardNearCuspEllipseFixture                          ? 2.4
            : i == rotatedWideAxisNearCuspEllipseArcFixture                              ? 2.4
            : i == rotatedWideAxisReversedNearCuspEllipseArcFixture                      ? 2.4
            : i == rotatedWideAxisAtCuspEllipseArcFixture                                ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspEllipseArcFixture                              ? 1.1 * (16.0 / 6.0)
            : i == rotatedWideAxisAtCuspReversedEllipseArcFixture                        ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspReversedEllipseArcFixture                      ? 1.1 * (16.0 / 6.0)
            : i == largeOriginParabolaFixture                                            ? 2500.0
            : i == translatedSmallParabolaFixture                                        ? 0.00025
            : i == smallLargeOriginParabolaFixture                                       ? 0.0005
            : i == rotatedSmallLargeOriginParabolaFixture                               ? 0.0005
            : i == reversedTraversalParabolaFixture                                     ? 0.25
            : i == reversedBoundsHyperbolaNearFixture                                    ? .9
            : i == reversedBoundsHyperbolaFarFixture                                     ? 3.6
            : i == translatedThinHyperbolaNearFixture                                    ? .04
            : i == translatedThinHyperbolaFarFixture                                     ? .16
            : i == 21                                                                    ? .1
            : i == 24                                                                    ? 1.9
            : i == scaledMajorSweepFixture                                               ? 2500.0
            : i == scaledCornerLargeFixture                                              ? 2500.0
            : i == scaledCornerAtLargerScaleFixture                                      ? 0.0025
            : i == scaledCornerFixture                                                   ? 0.00025
                                                                                         : .25;
        const Req::Request input{token(requestId),
                                 Req::GenerateSource{LC_OffsetSourceDefinition{sources[i], sourceDistance, 1e-4, false}, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(input, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        CAPTURE(i, result.ordinary.size());
        REQUIRE(result.engineStatus);
        const auto expectedSingular = std::find(expectedSingularThinCuspFixtures.begin(), expectedSingularThinCuspFixtures.end(), i);
        if (expectedSingular != expectedSingularThinCuspFixtures.end()) {
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::SingularOffset);
            CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::None);
            CHECK(result.ordinary.empty());
            CHECK_FALSE(completion.native(attributes));
            CHECK_FALSE(completion.ordinary(attributes));
            continue;
        }
        CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        if (i == stationarySplinePointsFixture || i == multipleStationarySplinePointsFixture ||
            i == stationaryPlateauSplinePointsFixture || i == leadingStationarySplinePointsFixture ||
            i == trailingStationarySplinePointsFixture ||
            std::any_of(closedStationarySplinePointsFixtures.begin(), closedStationarySplinePointsFixtures.end(),
                        [i](const ClosedStationaryFixture& fixture) { return fixture.positive == i; }) ||
            std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
                negativeSplinePointsFixtures.end()) {
            if (std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
                negativeSplinePointsFixtures.end()) {
                REQUIRE_FALSE(result.ordinary.empty());
                for (const auto& branch : result.ordinary)
                    CHECK(((std::holds_alternative<RS_SplineData>(branch)) ||
                           (std::holds_alternative<Req::Segment>(branch))));
            }
            else {
                CHECK(result.ordinary.size() == 1);
                REQUIRE(result.ordinary.size() == 1);
                CHECK(std::holds_alternative<RS_SplineData>(result.ordinary.front()));
            }
        }
        if (i == closedControlPointsFixture) {
            REQUIRE(result.ordinary.size() == 1);
            CHECK(std::holds_alternative<RS_SplineData>(result.ordinary.front()));
        }
        const auto expectedVanished = std::find_if(expectedVanishingThinCuspFixtures.begin(), expectedVanishingThinCuspFixtures.end(),
                                                   [i](const auto& fixture) { return fixture.first == i; });
        if (expectedVanished != expectedVanishingThinCuspFixtures.end()) {
            REQUIRE(result.ordinary.size() == expectedVanished->second);
            CHECK_FALSE(completion.native(attributes));
            auto branches = completion.ordinary(attributes);
            REQUIRE(branches);
            CHECK(branches->size() == expectedVanished->second);
            continue;
        }
        if (i == 13) {
            REQUIRE(result.ordinary.size() == 1);
            const auto* cache = std::get_if<RS_SplineData>(&result.ordinary.front());
            REQUIRE(cache);
            auto directSource = sources[i].makeEntity();
            REQUIRE(directSource);
            const LC_OffsetSourceDefinition directDefinition{sources[i], .25, 1e-4, false};
            const auto directOptionsValue = LC_OffsetWorkerTolerance::directOptions(directDefinition, *directSource);
            REQUIRE(directOptionsValue);
            const auto directOptions = *directOptionsValue;
            const auto directGeometry =
                LC_CurveOffset::buildDirectBranches(*directSource, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .25),
                                                    directOptions, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(directGeometry.status == LC_CurveOffsetStatus::Ok);
            const auto directMaterialized =
                LC_CurveOffset::materializeBranches(*directSource, directGeometry, directOptions, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(directMaterialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(directMaterialized.entities.size() == 1);
            const auto* directSpline = dynamic_cast<const RS_Spline*>(directMaterialized.entities.front().get());
            REQUIRE(directSpline);
            const auto& directCache = directSpline->getData();
            INFO("direct controls=" << directCache.controlPoints.size() << " knots=" << directCache.knotslist.size()
                                    << " weights=" << directCache.weights.size() << " degree=" << directCache.degree
                                    << " type=" << static_cast<int>(directCache.type));
            CHECK(directSpline->validate());
            CHECK(directCache.knotslist.size() == directCache.controlPoints.size() + static_cast<std::size_t>(directCache.degree) + 1);
            CHECK(directCache.weights.size() == directCache.controlPoints.size());
            exactCache(directCache, *cache);
        }
        CHECK_FALSE(completion.native(attributes));
        auto entities = completion.ordinary(attributes);
        REQUIRE(entities);
        REQUIRE_FALSE(entities->empty());
        for (const auto& entity : *entities) {
            CHECK(entity->getParent() == &owner);
            CHECK(entity->getLayer(false) == &layer);
            CHECK((entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline));
        }
        auto editable = completion.nativeSource(attributes);
        RS_SplineData canonicalCache;
        const bool cacheRepresentable = LC_OffsetWorkerSourceCache::combine(result.ordinary, canonicalCache);
        if (i == 13 || i == 15 || i == 20 || i == smallCircleFixture || i == largeCircleFixture || i == nearParallelParabolaFixture ||
            i == nearFullArcFixture || i == narrowSeamArcFixture || i == reversedNarrowSeamArcFixture || i == shortSeamCrossingArcFixture ||
            i == narrowShortSeamArcFixture || i == reversedNarrowShortSeamArcFixture || i == reversedBoundsHyperbolaNearFixture ||
            i == reversedBoundsHyperbolaFarFixture || i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaFarFixture ||
            i == smallLargeOriginParabolaFixture || i == rotatedSmallLargeOriginParabolaFixture ||
            i == reversedTraversalParabolaFixture ||
            i + 3 >= sources.size() || (i >= scaledLineFixtureStart && i < scaledLineFixtureEnd) ||
            multiSpanRational != multiSpanRationalFixtures.end() ||
            scaledCircle != scaledCircleFixtures.end() || thinEllipse != thinEllipseFixtures.end() ||
            thinEllipseCusp != thinEllipseCuspFixtures.end() || thinEllipseArc != thinEllipseArcFixtures.end() ||
            i == rotatedWideAxisEllipseFixture || i == rotatedWideAxisEllipseArcFixture ||
            i == rotatedWideAxisReversedEllipseArcFixture ||
            i == rotatedWideAxisNearCuspEllipseFixture ||
            i == rotatedWideAxisAtCuspEllipseFixture ||
            i == rotatedWideAxisOverCuspEllipseFixture ||
            i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
            i == rotatedWideAxisNearCuspEllipseArcFixture ||
            i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspEllipseArcFixture ||
            i == rotatedWideAxisOverCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
            i == rotatedWideAxisOverCuspReversedEllipseArcFixture)
            REQUIRE(cacheRepresentable);
        CHECK(static_cast<bool>(editable) == cacheRepresentable);
        if (cacheRepresentable) {
            if (result.ordinary.size() > 1)
                ++multiBranchCacheCount;
            REQUIRE(editable);
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK_FALSE(editable->hasEditableDefinition());
            exactCache(editable->getData(), canonicalCache);
            REQUIRE(editable->sourceDefinition());
            cacheCandidates.emplace_back(*editable->sourceDefinition(), editable->getData());
            auto toleranceSource = editable->sourceDefinition()->source.makeEntity();
            REQUIRE(toleranceSource);
            const auto expectedOptions = LC_OffsetWorkerTolerance::directOptions(*editable->sourceDefinition(), *toleranceSource);
            REQUIRE(expectedOptions);
            CHECK(editable->checkedWorldTolerance() == expectedOptions->tolerance.requestedGeometry);
            CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(std::get<Req::GenerateSource>(input.operation).definition));
            std::unique_ptr<RS_Entity> cloned{editable->clone()};
            const auto* clonedOffset = dynamic_cast<const LC_OffsetCurve*>(cloned.get());
            REQUIRE(clonedOffset);
            CHECK(clonedOffset->hasGeneralizedSourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*clonedOffset->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(*editable->sourceDefinition()));
            const auto cacheStamp = RS_Spline::geometryFingerprint(editable->getData());
            const auto sourceBeforeMove = Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source);
            CHECK(editable->setDistance(.5).refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            editable->move({2, 3});
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK(editable->sourceDefinition()->signedDistance == sourceDistance);
            const bool movedExactly = RS_Spline::geometryFingerprint(editable->getData()) != cacheStamp;
            auto movedSource = std::get<Req::GenerateSource>(input.operation).definition.source.makeEntity();
            REQUIRE(movedSource);
            movedSource->move({2, 3});
            const auto expectedSource = LC_OffsetSourceGeometry::capture(*movedSource);
            REQUIRE(expectedSource);
            if (movedExactly) {
                if (thinEllipseArc != thinEllipseArcFixtures.end() || thinEllipseCusp != thinEllipseCuspFixtures.end()) {
                    const auto* actual = std::get_if<RS_EllipseData>(&editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<RS_EllipseData>(&expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    const auto ulp = [](const double value) {
                        return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                    };
                    const auto checkCoordinate = [&](const double value, const double reference) {
                        CHECK(std::abs(value - reference) <= std::max(1e-12 * 100.0, 8.0 * ulp(reference)));
                    };
                    checkCoordinate(actual->center.x, expected->center.x);
                    checkCoordinate(actual->center.y, expected->center.y);
                    checkCoordinate(actual->majorP.x, expected->majorP.x);
                    checkCoordinate(actual->majorP.y, expected->majorP.y);
                    CHECK(actual->ratio == expected->ratio);
                    CHECK(actual->angle1 == expected->angle1);
                    CHECK(actual->angle2 == expected->angle2);
                    CHECK(actual->reversed == expected->reversed);
                }
                else if (i == transformedTangentFitPointFixture ||
                         i == negativeTransformedTangentFitPointFixture ||
                         i == reversedTangentFitPointFixture ||
                         i == negativeReversedTangentFitPointFixture ||
                         i == nonuniformTangentFitPointFixture ||
                         i == negativeNonuniformTangentFitPointFixture ||
                         i == shearedTangentFitPointFixture ||
                         i == negativeShearedTangentFitPointFixture) {
                    const auto* actual = std::get_if<LC_SplinePointsData>(
                        &editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<LC_SplinePointsData>(
                        &expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    CHECK(actual->closed == expected->closed);
                    CHECK(actual->cut == expected->cut);
                    CHECK(actual->useControlPoints == expected->useControlPoints);
                    CHECK(actual->fitTangentsConstrained == expected->fitTangentsConstrained);
                    CHECK(actual->fitTolerance == expected->fitTolerance);
                    const auto checkPoints = [](const std::vector<RS_Vector>& lhs,
                                                const std::vector<RS_Vector>& rhs) {
                        REQUIRE(lhs.size() == rhs.size());
                        for (std::size_t point = 0; point < lhs.size(); ++point) {
                            const double scale = std::max({1.0, std::abs(lhs[point].x),
                                std::abs(lhs[point].y), std::abs(rhs[point].x),
                                std::abs(rhs[point].y)});
                            CHECK(lhs[point].distanceTo(rhs[point]) <=
                                  256.0 * std::numeric_limits<double>::epsilon() * scale);
                        }
                    };
                    checkPoints(actual->splinePoints, expected->splinePoints);
                    checkPoints(actual->controlPoints, expected->controlPoints);
                    const double tangentScale = std::max({1.0,
                        actual->fitStartTangent.magnitude(),
                        actual->fitEndTangent.magnitude(),
                        expected->fitStartTangent.magnitude(),
                        expected->fitEndTangent.magnitude()});
                    const double tangentTolerance = 256.0 *
                        std::numeric_limits<double>::epsilon() * tangentScale;
                    CHECK(actual->fitStartTangent.distanceTo(expected->fitStartTangent) <=
                          tangentTolerance);
                    CHECK(actual->fitEndTangent.distanceTo(expected->fitEndTangent) <=
                          tangentTolerance);
                }
                else if (i == rotatedWideAxisEllipseFixture || i == rotatedWideAxisEllipseArcFixture ||
                         i == rotatedWideAxisReversedEllipseArcFixture ||
                         i == rotatedWideAxisNearCuspEllipseFixture ||
                         i == rotatedWideAxisAtCuspEllipseFixture ||
                         i == rotatedWideAxisOverCuspEllipseFixture ||
                         i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
                         i == rotatedWideAxisNearCuspEllipseArcFixture ||
                         i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
                         i == rotatedWideAxisAtCuspEllipseArcFixture ||
                         i == rotatedWideAxisOverCuspEllipseArcFixture ||
                         i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
                         i == rotatedWideAxisOverCuspReversedEllipseArcFixture) {
                    const auto* actual = std::get_if<RS_EllipseData>(
                        &editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<RS_EllipseData>(
                        &expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    auto actualCanonical = *actual;
                    auto expectedCanonical = *expected;
                    REQUIRE(Geo::normaliseBasis(actualCanonical));
                    REQUIRE(Geo::normaliseBasis(expectedCanonical));
                    CHECK(Req::Values::encodeSourceGeometry(
                              LC_OffsetSourceGeometry{actualCanonical}) ==
                          Req::Values::encodeSourceGeometry(
                              LC_OffsetSourceGeometry{expectedCanonical}));
                }
                else {
                    CHECK(Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source) ==
                          Req::Values::encodeSourceGeometry(*expectedSource));
                }
            }
            else {
                CHECK(RS_Spline::geometryFingerprint(editable->getData()) == cacheStamp);
                CHECK(Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source) == sourceBeforeMove);
            }
            const auto previousDirection = editable->sourceDefinition()->cacheReversed;
            if (result.ordinary.size() > 1) {
                Geo::WorkBudget layoutBudget;
                const auto layout = Geo::inspectCacheLayout(editable->getData(), layoutBudget);
                CHECK(layout.status == Geo::CacheLayoutStatus::Ok);
                INFO("composite layout=" << static_cast<int>(layout.status) << " controls=" << editable->getData().controlPoints.size()
                                         << " knots=" << editable->getData().knotslist.size()
                                         << " midpoint valid=" << Geo::isFinite2D(editable->getMiddlePoint()));
                auto reversedData = editable->getData();
                const double knotSum = reversedData.knotslist.front() + reversedData.knotslist.back();
                for (double& knot : reversedData.knotslist)
                    knot = knotSum - knot;
                std::reverse(reversedData.knotslist.begin(), reversedData.knotslist.end());
                std::reverse(reversedData.controlPoints.begin(), reversedData.controlPoints.end());
                std::reverse(reversedData.weights.begin(), reversedData.weights.end());
                RS_Spline reversedCheck{nullptr, reversedData};
                CHECK(reversedCheck.validate());
            }
            editable->revertDirection();
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK(editable->sourceDefinition()->cacheReversed == !previousDirection);
        }
        else
            CHECK_FALSE(editable);
    }
    CHECK(multiBranchCacheCount > 0);

    // A dyadic linear spline and offset have exactly representable geometry,
    // so this case proves typed movement succeeds when the cache certificate
    // can be transported exactly rather than only testing refusal behavior.
    RS_SplineData linear;
    linear.degree = 1;
    linear.controlPoints = {{0, 0}, {2, 0}};
    linear.knotslist = {0, 0, 1, 1};
    linear.weights = {1, 1};
    const LC_OffsetSourceDefinition linearDefinition{LC_OffsetSourceGeometry{linear}, .25, 0, false};
    REQUIRE_FALSE(cacheCandidates.empty());
    qint64 nextRequestId = static_cast<qint64>(sources.size() + 1);
    std::size_t replacementsApplied = 0;
    std::vector<LC_OffsetSourceGeometry::Kind> replacementRefusals;
    for (const auto& [sourceDefinition, cache] : cacheCandidates) {
        const Req::Request validationInput{token(nextRequestId), Req::ValidateSourceCache{cache, sourceDefinition, {}}};
        Receipts validationReceipts;
        REQUIRE(owned.get().submit(validationInput, Client::Mode::Commit, validationReceipts.into(0)));
        rt.until([&] { return validationReceipts.calls[0] != 0; });
        auto& validationCompletion = completed(validationReceipts.at(0), nextRequestId, 8);
        const auto& validation = std::get<Reply::Native>(validationCompletion.reply().result);
        CHECK(validation.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validation.changed);
        auto validatedNative = validationCompletion.nativeValidatedSource(attributes);
        REQUIRE(validatedNative);
        REQUIRE(validatedNative->sourceDefinition());
        auto toleranceSource = validatedNative->sourceDefinition()->source.makeEntity();
        REQUIRE(toleranceSource);
        const auto expectedOptions = LC_OffsetWorkerTolerance::directOptions(*validatedNative->sourceDefinition(), *toleranceSource);
        REQUIRE(expectedOptions);
        CHECK(validatedNative->checkedWorldTolerance() == expectedOptions->tolerance.requestedGeometry);
        CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) ==
              Req::Values::encodeSourceDefinition(sourceDefinition));
        exactCache(validatedNative->getData(), cache);

        auto replacementDefinition = *validatedNative->sourceDefinition();
        auto replacementSource = replacementDefinition.source.makeEntity();
        REQUIRE(replacementSource);
        replacementSource->move({2, 3});
        const auto replacementGeometry = LC_OffsetSourceGeometry::capture(*replacementSource);
        REQUIRE(replacementGeometry);
        replacementDefinition.source = *replacementGeometry;
        const auto previousFingerprint = RS_Spline::geometryFingerprint(validatedNative->getData());
        const auto previousDefinition = Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition());
        auto edit = LC_OffsetWorkerEdit::prepareSourceDefinition(*validatedNative, replacementDefinition, {});
        REQUIRE(edit.generateSource());
        const qint64 replacementId = nextRequestId + 1;
        Receipts editReceipts;
        REQUIRE(owned.get().submit({token(replacementId), *edit.generateSource()}, Client::Mode::Commit,
            editReceipts.into(0)));
        rt.until([&] { return editReceipts.calls[0] != 0; });
        const auto& editCompletion = completed(editReceipts.at(0), replacementId, 7);
        const auto editOutcome = editCompletion.apply(*validatedNative);
        if (editOutcome) {
            ++replacementsApplied;
            CHECK(editOutcome.changed);
            REQUIRE(validatedNative->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) ==
                Req::Values::encodeSourceDefinition(replacementDefinition));
            CHECK(RS_Spline::geometryFingerprint(validatedNative->getData()) != previousFingerprint);
        } else {
            CAPTURE(sourceDefinition.source.kind(), editOutcome.refusal);
            CHECK(editOutcome.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            replacementRefusals.push_back(sourceDefinition.source.kind());
            CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) == previousDefinition);
            CHECK(RS_Spline::geometryFingerprint(validatedNative->getData()) == previousFingerprint);
        }
        nextRequestId += 2;
    }
    CHECK(replacementsApplied + replacementRefusals.size() == cacheCandidates.size());
    CHECK(replacementsApplied == cacheCandidates.size());
    CHECK(replacementRefusals.empty());

    const std::size_t scaledCornerOppositeFixture = sources.size();
    sources.emplace_back(*scaledCornerSource);
    const std::size_t scaledCornerOppositeAtLargerScaleFixture = sources.size();
    sources.emplace_back(*scaledCornerAtLargerScaleSource);
    const std::size_t scaledCornerLargeOppositeFixture = sources.size();
    sources.emplace_back(*scaledCornerLargeSource);
    const std::size_t largeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t largeOriginParabolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t largeOriginParabolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t translatedSmallParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t translatedSmallParabolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t translatedSmallParabolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t smallLargeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{smallLargeOriginParabola});
    const std::size_t rotatedSmallLargeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{rotatedSmallLargeOriginParabola});
    const std::size_t reversedTraversalParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTraversalParabola});
    const std::size_t reversedBoundsHyperbolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t reversedBoundsHyperbolaFarOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t translatedThinHyperbolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t translatedThinHyperbolaFarOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});

    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory persistenceDirectory("offset-worker-produced-legacy-roundtrip");
    RS_Graphic persistenceGraphic;
    persistenceGraphic.initForNewDocument();
    auto* persistenceLayer = persistenceGraphic.findLayer("0");
    REQUIRE(persistenceLayer);
    struct PersistedGeometry {
        std::size_t sourceFixture;
        RS2::EntityType type;
        RS_Vector start;
        RS_Vector end;
        RS_Vector minimum;
        RS_Vector maximum;
        RS_VectorSolutions references;
        double length = 0.0;
        bool reversedArc = false;
        std::optional<RS_SplineData> splineData;
    };
    std::vector<PersistedGeometry> persistedGeometry;
    std::array<std::optional<LC_CurveOffsetSide>, 2> reversedBoundsHyperbolaResolvedSides{};
    std::array<std::optional<LC_CurveOffsetSide>, 2> translatedThinHyperbolaResolvedSides{};
    const auto persistenceGeometry = [](const RS_Entity& entity, const std::size_t sourceFixture) {
        PersistedGeometry result{sourceFixture, entity.rtti(), entity.getStartpoint(), entity.getEndpoint(),
                                 entity.getMin(), entity.getMax(), entity.getRefPoints(), entity.getLength(), false,
                                 std::nullopt};
        if (const auto* arc = dynamic_cast<const RS_Arc*>(&entity))
            result.reversedArc = arc->getData().reversed;
        if (const auto* spline = dynamic_cast<const RS_Spline*>(&entity))
            result.splineData = spline->getData();
        return result;
    };
    struct OppositeLineFixture {
        std::size_t fixture;
        std::size_t profile;
    };
    std::vector<OppositeLineFixture> oppositeLineFixtures;
    for (std::size_t profile = 0; profile < scaledLineFixtureEnd - scaledLineFixtureStart; ++profile) {
        const std::size_t fixture = sources.size();
        sources.push_back(sources[scaledLineFixtureStart + profile]);
        oppositeLineFixtures.push_back({fixture, profile});
    }
    const auto scaledLineProfile = [&](const std::size_t fixture) -> std::optional<std::size_t> {
        if (fixture >= scaledLineFixtureStart && fixture < scaledLineFixtureEnd)
            return fixture - scaledLineFixtureStart;
        const auto found = std::find_if(oppositeLineFixtures.begin(), oppositeLineFixtures.end(),
            [fixture](const OppositeLineFixture& candidate) { return candidate.fixture == fixture; });
        if (found == oppositeLineFixtures.end()) return std::nullopt;
        return found->profile;
    };
    std::vector<std::size_t> allScaledLineFixtures;
    allScaledLineFixtures.reserve((scaledLineFixtureEnd - scaledLineFixtureStart) + oppositeLineFixtures.size());
    for (std::size_t fixture = scaledLineFixtureStart; fixture < scaledLineFixtureEnd; ++fixture)
        allScaledLineFixtures.push_back(fixture);
    for (const OppositeLineFixture& fixture : oppositeLineFixtures)
        allScaledLineFixtures.push_back(fixture.fixture);
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i, sources[i].kind());
        const auto expectedVanished = std::find_if(expectedVanishingThinCuspFixtures.begin(), expectedVanishingThinCuspFixtures.end(),
                                                   [i](const auto& fixture) { return fixture.first == i; });
        auto entity = sources[i].makeEntity();
        REQUIRE(entity);
        const bool reversedBoundsHyperbolaFixture = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaFarFixture ||
            i == reversedBoundsHyperbolaNearOppositeFixture || i == reversedBoundsHyperbolaFarOppositeFixture;
        const bool reversedBoundsHyperbolaOpposite =
            i == reversedBoundsHyperbolaNearOppositeFixture || i == reversedBoundsHyperbolaFarOppositeFixture;
        const bool translatedThinHyperbolaFixture = i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaFarFixture ||
            i == translatedThinHyperbolaNearOppositeFixture || i == translatedThinHyperbolaFarOppositeFixture;
        const bool translatedThinHyperbolaOpposite =
            i == translatedThinHyperbolaNearOppositeFixture || i == translatedThinHyperbolaFarOppositeFixture;
        const auto scaledCircle =
            std::find_if(scaledCircleFixtures.begin(), scaledCircleFixtures.end(),
                         [i](const auto& fixture) { return fixture.fixture == i; });
        const auto thinEllipse =
            std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseCusp = std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                                  [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseArc = std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                                 [i](const auto& fixture) { return fixture.first == i; });
        const bool interiorPick = std::find(reversed100To1InteriorPickFixtures.begin(), reversed100To1InteriorPickFixtures.end(), i) !=
            reversed100To1InteriorPickFixtures.end();
        const bool exterior100To1Pick =
            std::find(reversed100To1ExteriorPickFixtures.begin(), reversed100To1ExteriorPickFixtures.end(), i) !=
            reversed100To1ExteriorPickFixtures.end();
        const bool exteriorPick = std::find(reversed1000To1ExteriorPickFixtures.begin(), reversed1000To1ExteriorPickFixtures.end(), i) !=
            reversed1000To1ExteriorPickFixtures.end();
        const bool interior1000To1Pick =
            std::find(reversed1000To1InteriorPickFixtures.begin(), reversed1000To1InteriorPickFixtures.end(), i) !=
            reversed1000To1InteriorPickFixtures.end();
        RS_OffsetData offset;
        offset.coord = {3, 2};
        offset.sideFallback = {10, 10};
        offset.distance = .25;
        if (scaledCircle != scaledCircleFixtures.end()) {
            const auto& circle = std::get<RS_CircleData>(sources[i].value);
            offset.distance = 0.2 * scaledCircle->scale;
            const double pickRadius = (scaledCircle->inward ? 1.5 : 2.5) * scaledCircle->scale;
            offset.coord = circle.center + RS_Vector{pickRadius, 0.0};
            offset.sideFallback = offset.coord;
        }
        const auto lineProfile = scaledLineProfile(i);
        const auto oppositeLine = std::find_if(oppositeLineFixtures.begin(), oppositeLineFixtures.end(),
            [i](const OppositeLineFixture& fixture) { return fixture.fixture == i; });
        if (lineProfile) {
            const auto& line = std::get<RS_LineData>(sources[i].value);
            const double scale = scaledLineScales[*lineProfile];
            const RS_Vector tangent = (line.endpoint - line.startpoint).normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            const RS_Vector midpoint = (line.startpoint + line.endpoint) * 0.5;
            const double side = oppositeLine == oppositeLineFixtures.end() ? 1.0 : -1.0;
            offset.distance = scaledLineDistances[*lineProfile];
            offset.coord = midpoint + leftNormal * (side * 4.0 * scale);
            offset.sideFallback = offset.coord;
        }
        const auto multiSpanRational = std::find_if(multiSpanRationalFixtures.begin(),
            multiSpanRationalFixtures.end(), [i](const MultiSpanRationalFixture& fixture) {
                return fixture.index == i;
            });
        const auto degreeMultiplicityCorner = std::find_if(
            degreeMultiplicityCornerFixtures.begin(), degreeMultiplicityCornerFixtures.end(),
            [i](const DegreeMultiplicityCornerFixture& fixture) { return fixture.index == i; });
        const auto degreeMinusOneMultiplicity = std::find_if(
            degreeMinusOneMultiplicityFixtures.begin(), degreeMinusOneMultiplicityFixtures.end(),
            [i](const DegreeMinusOneMultiplicityFixture& fixture) { return fixture.index == i; });
        if (multiSpanRational != multiSpanRationalFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = 0.15;
            offset.coord = jet.point + leftNormal;
            offset.sideFallback = offset.coord;
        }
        if (degreeMultiplicityCorner != degreeMultiplicityCornerFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.25, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = std::abs(degreeMultiplicityCorner->signedDistance);
            const double side = degreeMultiplicityCorner->signedDistance > 0.0 ? 1.0 : -1.0;
            offset.coord = jet.point + leftNormal * (side * 0.2);
            offset.sideFallback = offset.coord;
        }
        if (degreeMinusOneMultiplicity != degreeMinusOneMultiplicityFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.2, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = std::abs(degreeMinusOneMultiplicity->signedDistance);
            const double side = degreeMinusOneMultiplicity->signedDistance > 0.0 ? 1.0 : -1.0;
            offset.coord = jet.point + leftNormal * (side * 0.2);
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisEllipseFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const RS_Vector majorDirection = ellipse.majorP.normalized();
            offset.distance = 0.25;
            offset.coord = ellipse.center + ellipse.majorP + majorDirection * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            const double parameter = (ellipse.angle1 + ellipse.angle2) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) +
                 minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = 0.1;
            offset.coord = point + outward * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisReversedEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            const double parameter = (ellipse.angle1 + ellipse.angle2) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) +
                 minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = 0.1;
            offset.coord = point + outward * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisNearCuspEllipseFixture ||
            i == rotatedWideAxisAtCuspEllipseFixture ||
            i == rotatedWideAxisOverCuspEllipseFixture ||
            i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
            i == rotatedWideAxisNearCuspEllipseArcFixture ||
            i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspEllipseArcFixture ||
            i == rotatedWideAxisOverCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
            i == rotatedWideAxisOverCuspReversedEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            offset.distance = i == rotatedWideAxisNearCuspEllipseFixture ? 2.4
                : i == rotatedWideAxisAtCuspEllipseFixture ? 16.0 / 6.0
                : i == rotatedWideAxisOverCuspEllipseFixture ? 1.1 * (16.0 / 6.0)
                : 2.4;
            offset.coord = i == rotatedWideAxisOutwardNearCuspEllipseFixture
                ? ellipse.center + ellipse.majorP.normalized() * (ellipse.majorP.magnitude() + offset.distance)
                : ellipse.center;
            offset.sideFallback = offset.coord;
        }
        if (thinEllipse != thinEllipseFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            offset.distance = thinEllipse->second;
            offset.coord = ellipse.center + ellipse.majorP * ((major + offset.distance) / major);
            offset.sideFallback = offset.coord;
        }
        if (thinEllipseCusp != thinEllipseCuspFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            offset.distance = thinEllipseCusp->second;
            offset.coord = ellipse.center;
            if ((ellipse.reversed && ellipse.ratio == 1e-2 && !interiorPick) || exterior100To1Pick ||
                (ellipse.reversed && ellipse.ratio == 1e-3 && !interior1000To1Pick) || exteriorPick)
                offset.coord += ellipse.majorP * 2.0;
            offset.sideFallback = offset.coord;
        }
        if (thinEllipseArc != thinEllipseArcFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            double end = ellipse.angle2;
            if (!ellipse.reversed && end < ellipse.angle1)
                end += 2.0 * M_PI;
            else if (ellipse.reversed && end > ellipse.angle1)
                end -= 2.0 * M_PI;
            const double parameter = (ellipse.angle1 + end) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) + minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = thinEllipseArc->second;
            offset.coord = point;
            offset.sideFallback = point + outward * offset.distance;
        }
        if (i == scaledCornerFixture || i == scaledCornerAtLargerScaleFixture) {
            const double scale = i == scaledCornerFixture ? 1e-3 : 1e-2;
            offset.distance = 0.25 * scale;
            offset.coord = {10.0 + 3.0 * scale, -20.0 + 2.0 * scale};
            offset.sideFallback = offset.coord;
        }
        if (i == scaledCornerLargeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 3e4, -2e6 + 2e4};
            offset.sideFallback = offset.coord;
        }
        if (i == scaledCornerLargeOppositeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 1e4, -2e6 + 3e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 5.3e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaOppositeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 4.7e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaNearFixture) {
            offset.distance = 500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 5.07e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaNearOppositeFixture) {
            offset.distance = 500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 4.93e4};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaFixture) {
            offset.distance = 0.00025;
            offset.coord = {10.005, -19.9947};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaOppositeFixture) {
            offset.distance = 0.00025;
            offset.coord = {10.005, -19.9953};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaNearFixture) {
            offset.distance = 0.00005;
            offset.coord = {10.005, -19.99494};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaNearOppositeFixture) {
            offset.distance = 0.00005;
            offset.coord = {10.005, -19.99506};
            offset.sideFallback = offset.coord;
        }
        if (i == smallLargeOriginParabolaFixture || i == smallLargeOriginParabolaOppositeFixture) {
            offset.distance = 0.0005;
            offset.coord = {1e6 + 0.05, -2e6 + (i == smallLargeOriginParabolaFixture ? 0.053 : 0.047)};
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedSmallLargeOriginParabolaFixture || i == rotatedSmallLargeOriginParabolaOppositeFixture) {
            offset.distance = 0.0005;
            const auto& data = std::get<LC_ParabolaData>(sources[i].value);
            const RS_Vector midpoint = (data.m_controlPoints[0] + data.m_controlPoints[1] * 2.0 + data.m_controlPoints[2]) * 0.25;
            const RS_Vector tangent = (data.m_controlPoints[2] - data.m_controlPoints[0]).normalized();
            const RS_Vector normal{-tangent.y, tangent.x};
            const double side = i == rotatedSmallLargeOriginParabolaFixture ? 1.0 : -1.0;
            offset.coord = midpoint + normal * (side * 0.003);
            offset.sideFallback = offset.coord;
        }
        if (i == reversedTraversalParabolaFixture || i == reversedTraversalParabolaOppositeFixture) {
            offset.distance = 0.25;
            const auto& data = std::get<LC_ParabolaData>(sources[i].value);
            const RS_Vector midpoint = (data.m_controlPoints[0] + data.m_controlPoints[1] * 2.0 + data.m_controlPoints[2]) * 0.25;
            const RS_Vector tangent = (data.m_controlPoints[2] - data.m_controlPoints[0]).normalized();
            const RS_Vector normal{-tangent.y, tangent.x};
            const double side = i == reversedTraversalParabolaFixture ? 1.0 : -1.0;
            offset.coord = midpoint + normal * (side * 1.5);
            offset.sideFallback = offset.coord;
        }
        if (reversedBoundsHyperbolaFixture || translatedThinHyperbolaFixture) {
            const auto& data = std::get<LC_HyperbolaData>(sources[i].value);
            const double a = data.majorP.magnitude();
            const double b = a * data.ratio;
            const double branchSign = data.reversed ? -1.0 : 1.0;
            const RS_Vector vertex = data.center + RS_Vector{branchSign * a, 0.0}.rotated(data.majorP.angle());
            const double traversalSign = data.angle2 >= data.angle1 ? 1.0 : -1.0;
            const RS_Vector tangent = (RS_Vector{0.0, b}.rotated(data.majorP.angle()) * traversalSign).normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            const bool near = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture ||
                i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaNearOppositeFixture;
            offset.distance = (i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture) ? .9 : 3.6;
            if (translatedThinHyperbolaFixture)
                offset.distance = near ? .04 : .16;
            offset.coord = vertex +
                leftNormal * (offset.distance * ((reversedBoundsHyperbolaOpposite || translatedThinHyperbolaOpposite) ? -2.0 : 2.0));
            offset.sideFallback = offset.coord;
        }
        if (i == tangentFitPointFixture || i == negativeTangentFitPointFixture ||
            i == reversedTangentFitPointFixture ||
            i == negativeReversedTangentFitPointFixture ||
            i == transformedTangentFitPointFixture ||
            i == negativeTransformedTangentFitPointFixture ||
            i == nonuniformTangentFitPointFixture ||
            i == negativeNonuniformTangentFitPointFixture ||
            i == shearedTangentFitPointFixture ||
            i == negativeShearedTangentFitPointFixture ||
            i == startOnlyTangentFitPointFixture ||
            i == negativeStartOnlyTangentFitPointFixture ||
            i == endOnlyTangentFitPointFixture ||
            i == negativeEndOnlyTangentFitPointFixture ||
            i == threePointTangentFitPointFixture ||
            i == negativeThreePointTangentFitPointFixture ||
            i == fivePointTangentFitPointFixture ||
            i == negativeFivePointTangentFitPointFixture ||
            i == sixPointTangentFitPointFixture ||
            i == negativeSixPointTangentFitPointFixture ||
            i == sevenPointTangentFitPointFixture ||
            i == negativeSevenPointTangentFitPointFixture ||
            i == eightPointTangentFitPointFixture ||
            i == negativeEightPointTangentFitPointFixture) {
            const auto* spline = dynamic_cast<const LC_SplinePoints*>(entity.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            const double pickParameter =
                i == threePointTangentFitPointFixture ||
                i == negativeThreePointTangentFitPointFixture ? 0.5 :
                i == sixPointTangentFitPointFixture ||
                i == negativeSixPointTangentFitPointFixture ||
                i == sevenPointTangentFitPointFixture ||
                i == negativeSevenPointTangentFitPointFixture ||
                i == eightPointTangentFitPointFixture ||
                i == negativeEightPointTangentFitPointFixture ? 2.5 : 1.5;
            REQUIRE(spline->tryEvaluateJet(pickParameter,
                                           LC_CurveEvaluationSide::Interior, jet));
            const double speed = jet.first.magnitude();
            REQUIRE(speed > 0.0);
            const RS_Vector normal{-jet.first.y / speed, jet.first.x / speed};
            const double pickSide =
                i == tangentFitPointFixture || i == reversedTangentFitPointFixture ||
                i == transformedTangentFitPointFixture ||
                i == nonuniformTangentFitPointFixture || i == shearedTangentFitPointFixture ||
                i == startOnlyTangentFitPointFixture || i == endOnlyTangentFitPointFixture ||
                i == threePointTangentFitPointFixture || i == fivePointTangentFitPointFixture ||
                i == sixPointTangentFitPointFixture ||
                i == sevenPointTangentFitPointFixture ||
                i == eightPointTangentFitPointFixture
                    ? 1.0 : -1.0;
            offset.coord = jet.point + normal * (pickSide * 0.5);
            offset.sideFallback = offset.coord;
        }
        const auto closedStationaryFixture = std::find_if(
            closedStationarySplinePointsFixtures.begin(), closedStationarySplinePointsFixtures.end(),
            [i](const ClosedStationaryFixture& fixture) {
                return fixture.positive == i || fixture.negative == i;
            });
        if (closedStationaryFixture != closedStationarySplinePointsFixtures.end()) {
            const auto* spline = dynamic_cast<const LC_SplinePoints*>(entity.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(closedStationaryFixture->pickParameter,
                                           LC_CurveEvaluationSide::Interior, jet));
            const double speed = jet.first.magnitude();
            REQUIRE(speed > 0.0);
            const RS_Vector normal{-jet.first.y / speed, jet.first.x / speed};
            const double pickSide = closedStationaryFixture->positive == i ? 1.0 : -1.0;
            offset.coord = jet.point + normal * (pickSide * 0.5);
            offset.sideFallback = offset.coord;
        }
            if (i == scaledCornerOppositeFixture || i == scaledCornerOppositeAtLargerScaleFixture) {
                const double scale = i == scaledCornerOppositeFixture ? 1e-3 : 1e-2;
                offset.distance = 0.25 * scale;
                offset.coord = {10.0 + scale, -20.0 + 3.0 * scale};
                offset.sideFallback = offset.coord;
            }
        if (std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
            negativeSplinePointsFixtures.end())
            offset.distance = -0.25;
            offset.number = 1;
            offset.multipleCopies = true;
            offset.keepOriginals = true;
            LC_OffsetBatchPreparation prepared{offset, {entity.get()}, false, {}};
            LC_DocumentModificationBatch batch;
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Polyline) {
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                for (const RS_Entity* generated : batch.entitiesToAdd) {
                    REQUIRE(generated);
                    CHECK(generated->rtti() == RS2::EntityPolyline);
                    const auto geometry = persistenceGeometry(*generated, i);
                    std::unique_ptr<RS_Entity> copy{generated->clone()};
                    REQUIRE(copy);
                    copy->setLayer(persistenceLayer);
                    persistedGeometry.push_back(geometry);
                    persistenceGraphic.addEntity(copy.release());
                }
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                continue;
            }
            REQUIRE_FALSE(prepared.advance(batch));
            const qint64 requestId = nextRequestId++;
            const auto workerRequest = prepared.request(token(requestId));
            REQUIRE(workerRequest);
            REQUIRE(std::holds_alternative<Req::Produce>(workerRequest->operation));
            const auto& produce = std::get<Req::Produce>(workerRequest->operation);
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Ellipse) {
                CHECK(produce.source.index() == 0);
            }
            else if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Spline) {
                CHECK(produce.source.index() == 1);
            }
            else {
                REQUIRE(produce.source.index() == 2);
                const auto* typed = std::get_if<LC_OffsetSourceGeometry>(&produce.source);
                REQUIRE(typed);
                CHECK(typed->kind() == sources[i].kind());
            }
            CHECK(Req::admitted(*workerRequest));
            const auto sourceBefore = Req::Values::encodeSourceGeometry(sources[i]);
            REQUIRE(sourceBefore);
            Receipts producedReceipts;
            REQUIRE(owned.get().submit(*workerRequest, Client::Mode::Commit, producedReceipts.into(0)));
            rt.until([&] { return producedReceipts.calls[0] != 0; });
            const auto& produced = completed(producedReceipts.at(0), requestId, 5);
            const auto& producedReply = produced.reply();
            const auto* producedValue = std::get_if<Reply::Produced>(&producedReply.result);
            REQUIRE(producedValue);
            CAPTURE(i, producedValue->outputStatus, producedValue->source.status, producedValue->source.copiesMade,
                    producedValue->source.engineStatus, producedValue->source.detail, producedValue->outputs.size());
            INFO("worker diagnostics: " << producedReceipts.at(0).diagnostics.toStdString());
            const auto expectedSingular = std::find(expectedSingularThinCuspFixtures.begin(), expectedSingularThinCuspFixtures.end(), i);
            if (expectedSingular != expectedSingularThinCuspFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::SingularOffset);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(expectedLimitExceededProduceFixtures.begin(), expectedLimitExceededProduceFixtures.end(), i) !=
                expectedLimitExceededProduceFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::LimitExceeded);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::LimitExceeded);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(expectedAmbiguousTopologyProduceFixtures.begin(), expectedAmbiguousTopologyProduceFixtures.end(), i) !=
                expectedAmbiguousTopologyProduceFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(platformDependentAmbiguousTopologyProduceFixtures.begin(),
                          platformDependentAmbiguousTopologyProduceFixtures.end(), i) !=
                    platformDependentAmbiguousTopologyProduceFixtures.end() &&
                producedValue->source.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Line) {
                REQUIRE(producedValue->outputs.size() == 1);
                CHECK(std::holds_alternative<Req::Segment>(producedValue->outputs.front()));
                if (lineProfile) {
                    const auto& line = std::get<RS_LineData>(sources[i].value);
                    const double scale = scaledLineScales[*lineProfile];
                    const RS_Vector tangent = (line.endpoint - line.startpoint).normalized();
                    const RS_Vector leftNormal{-tangent.y, tangent.x};
                    const double side = oppositeLine == oppositeLineFixtures.end() ? 1.0 : -1.0;
                    const RS_Vector displacement = leftNormal * (side * scaledLineDistances[*lineProfile]);
                    const auto* segment = std::get_if<Req::Segment>(&producedValue->outputs.front());
                    REQUIRE(segment);
                    const auto exactOffsetPoint = [scale](const RS_Vector& actual, const RS_Vector& expected) {
                        const double coordinateScale = std::max({1.0, std::abs(expected.x), std::abs(expected.y)});
                        const double tolerance = std::max(1e-12 * scale,
                            64.0 * std::numeric_limits<double>::epsilon() * coordinateScale);
                        CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <= tolerance);
                    };
                    exactOffsetPoint(segment->start, line.startpoint + displacement);
                    exactOffsetPoint(segment->end, line.endpoint + displacement);
                }
            }
            else if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Arc ||
                     sources[i].kind() == LC_OffsetSourceGeometry::Kind::Circle ||
                     sources[i].kind() == LC_OffsetSourceGeometry::Kind::Polyline) {
                REQUIRE(producedValue->outputs.size() == 1);
                const auto* output = std::get_if<LC_OffsetSourceGeometry>(&producedValue->outputs.front());
                REQUIRE(output);
                CHECK(output->kind() == sources[i].kind());
            }
            REQUIRE(prepared.accept(produced));
            REQUIRE(prepared.advance(batch));
            REQUIRE(prepared.outcome().sources.size() == 1);
            const auto* diagnosticEllipse = std::get_if<RS_EllipseData>(&sources[i].value);
            CAPTURE(i, static_cast<int>(sources[i].kind()), diagnosticEllipse != nullptr,
                    diagnosticEllipse ? diagnosticEllipse->center.x : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->center.y : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->majorP.x : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->majorP.y : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->ratio : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->angle1 : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->angle2 : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->reversed : false,
                    offset.distance, offset.coord.x, offset.coord.y,
                    offset.sideFallback.x, offset.sideFallback.y);
            if (expectedVanished != expectedVanishingThinCuspFixtures.end()) {
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::Vanished);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::Vanished);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            CHECK(prepared.outcome().sources.front().source == entity.get());
            CHECK(prepared.outcome().sources.front().complete());
            if (reversedBoundsHyperbolaFixture || translatedThinHyperbolaFixture) {
                REQUIRE(prepared.outcome().sources.front().resolvedSide);
                const std::size_t sideSlot = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture ||
                        i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaNearOppositeFixture
                    ? 0
                    : 1;
                auto& resolvedSides =
                    translatedThinHyperbolaFixture ? translatedThinHyperbolaResolvedSides : reversedBoundsHyperbolaResolvedSides;
                auto& firstSide = resolvedSides[sideSlot];
                if (reversedBoundsHyperbolaOpposite || translatedThinHyperbolaOpposite) {
                    REQUIRE(firstSide);
                    CHECK(*prepared.outcome().sources.front().resolvedSide != *firstSide);
                }
                else {
                    firstSide = prepared.outcome().sources.front().resolvedSide;
                }
            }
            CHECK(Req::Values::encodeSourceGeometry(sources[i]) == sourceBefore);
            REQUIRE_FALSE(batch.entitiesToAdd.empty());
            RS2::EntityType expectedOutputType = RS2::EntitySpline;
            switch (sources[i].kind()) {
                case LC_OffsetSourceGeometry::Kind::Line:
                    expectedOutputType = RS2::EntityLine;
                    break;
                case LC_OffsetSourceGeometry::Kind::Arc:
                    expectedOutputType = RS2::EntityArc;
                    break;
                case LC_OffsetSourceGeometry::Kind::Circle:
                    expectedOutputType = RS2::EntityCircle;
                    break;
                case LC_OffsetSourceGeometry::Kind::Polyline:
                    expectedOutputType = RS2::EntityPolyline;
                    break;
                default:
                    break;
            }
            for (const RS_Entity* generated : batch.entitiesToAdd) {
                REQUIRE(generated);
                CAPTURE(i, sources[i].kind(), expectedOutputType, generated->rtti());
                CHECK(generated->rtti() == expectedOutputType);
                const auto geometry = persistenceGeometry(*generated, i);
                std::unique_ptr<RS_Entity> copy{generated->clone()};
                REQUIRE(copy);
                copy->setLayer(persistenceLayer);
                persistedGeometry.push_back(geometry);
                persistenceGraphic.addEntity(copy.release());
            }
            prepared.release();
            qDeleteAll(batch.entitiesToAdd);
        }

    REQUIRE_FALSE(persistedGeometry.empty());
    CHECK(reversedBoundsHyperbolaResolvedSides[0]);
    CHECK(reversedBoundsHyperbolaResolvedSides[1]);
    CHECK(translatedThinHyperbolaResolvedSides[0]);
    CHECK(translatedThinHyperbolaResolvedSides[1]);
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> persistenceLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : persistenceLanes) {
        CAPTURE(lane.extension);
        const auto path = persistenceDirectory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(persistenceGraphic, path, lane.format));
#ifdef DWGSUPPORT
        if (!libreDwgReader.isEmpty() &&
            (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
            QProcess reader;
            reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
            REQUIRE(reader.waitForStarted());
            REQUIRE(reader.waitForFinished(30000));
            INFO(reader.readAllStandardError().toStdString());
            REQUIRE(reader.exitStatus() == QProcess::NormalExit);
            REQUIRE(reader.exitCode() == 0);
            const QByteArray output = reader.readAllStandardOutput();
            REQUIRE_FALSE(output.isEmpty());
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
            REQUIRE(parseError.error == QJsonParseError::NoError);
            REQUIRE(document.isObject());
            const QJsonArray objects = document.object().value("OBJECTS").toArray();
            const auto ulp = [](const double value) {
                return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
            };
            for (const std::size_t fixture : allScaledLineFixtures) {
                const auto profile = scaledLineProfile(fixture);
                REQUIRE(profile);
                const PersistedGeometry* expected = nullptr;
                for (const PersistedGeometry& candidate : persistedGeometry) {
                    if (candidate.sourceFixture != fixture)
                        continue;
                    REQUIRE(candidate.type == RS2::EntityLine);
                    REQUIRE(expected == nullptr);
                    expected = &candidate;
                }
                REQUIRE(expected);
                const double scale = scaledLineScales[*profile];
                const auto matchesPoint = [&](const QJsonArray& actual, const RS_Vector& point) {
                    if (actual.size() != 3)
                        return false;
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(point.x), 64.0 * ulp(point.y), 64.0 * ulp(point.z)});
                    return std::abs(actual[0].toDouble() - point.x) <= tolerance && std::abs(actual[1].toDouble() - point.y) <= tolerance &&
                        std::abs(actual[2].toDouble() - point.z) <= tolerance;
                };
                QJsonObject externalLine;
                std::size_t matchingLines = 0;
                for (const QJsonValue& value : objects) {
                    const QJsonObject candidate = value.toObject();
                    if (candidate.value("entity").toString() != "LINE")
                        continue;
                    if (!matchesPoint(candidate.value("start").toArray(), expected->start) ||
                        !matchesPoint(candidate.value("end").toArray(), expected->end))
                        continue;
                    externalLine = candidate;
                    ++matchingLines;
                }
                CAPTURE(fixture, lane.extension, scale);
                REQUIRE(matchingLines == 1);
                const QJsonArray start = externalLine.value("start").toArray();
                const QJsonArray end = externalLine.value("end").toArray();
                const std::array<QJsonArray, 2> actualPoints{start, end};
                const std::array<RS_Vector, 2> expectedPoints{expected->start, expected->end};
                for (std::size_t pointIndex = 0; pointIndex < actualPoints.size(); ++pointIndex) {
                    const auto& expectedPoint = expectedPoints[pointIndex];
                    const std::array<double, 3> coordinates{expectedPoint.x, expectedPoint.y, expectedPoint.z};
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(expectedPoint.x),
                        64.0 * ulp(expectedPoint.y), 64.0 * ulp(expectedPoint.z)});
                    for (std::size_t coordinate = 0; coordinate < coordinates.size(); ++coordinate) {
                        CHECK(std::abs(actualPoints[pointIndex][static_cast<qsizetype>(coordinate)].toDouble() -
                                       coordinates[coordinate]) <= tolerance);
                    }
                }
            }
            std::vector<std::size_t> circleFixtures(initialCircleFixtures.begin(), initialCircleFixtures.end());
            for (const auto& fixture : scaledCircleFixtures) {
                circleFixtures.push_back(fixture.fixture);
            }
            for (const std::size_t fixture : circleFixtures) {
                const PersistedGeometry* expected = nullptr;
                for (const PersistedGeometry& candidate : persistedGeometry) {
                    if (candidate.sourceFixture != fixture) continue;
                    REQUIRE(candidate.type == RS2::EntityCircle);
                    REQUIRE(expected == nullptr);
                    expected = &candidate;
                }
                REQUIRE(expected);
                const RS_Vector center{0.5 * (expected->minimum.x + expected->maximum.x),
                                       0.5 * (expected->minimum.y + expected->maximum.y)};
                const double radius = expected->length / (2.0 * M_PI);
                const double centerTolerance = std::max({1e-12 * radius, 64.0 * ulp(center.x),
                                                         64.0 * ulp(center.y)});
                const double radiusTolerance = std::max(1e-12 * radius, 64.0 * ulp(radius));
                QJsonObject externalCircle;
                std::size_t matchingCircles = 0;
                for (const QJsonValue& value : objects) {
                    const QJsonObject candidate = value.toObject();
                    if (candidate.value("entity").toString() != "CIRCLE") continue;
                    const QJsonArray actualCenter = candidate.value("center").toArray();
                    if (actualCenter.size() != 3 ||
                        std::abs(actualCenter[0].toDouble() - center.x) > centerTolerance ||
                        std::abs(actualCenter[1].toDouble() - center.y) > centerTolerance ||
                        std::abs(candidate.value("radius").toDouble() - radius) > radiusTolerance)
                        continue;
                    externalCircle = candidate;
                    ++matchingCircles;
                }
                CAPTURE(fixture, lane.extension, center.x, center.y, radius,
                        centerTolerance, radiusTolerance);
                REQUIRE(matchingCircles == 1);
                const QJsonArray actualCenter = externalCircle.value("center").toArray();
                CHECK(std::abs(actualCenter[0].toDouble() - center.x) <= centerTolerance);
                CHECK(std::abs(actualCenter[1].toDouble() - center.y) <= centerTolerance);
                CHECK(std::abs(externalCircle.value("radius").toDouble() - radius) <= radiusTolerance);
            }
        }
#endif
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        std::vector<PersistedGeometry> reopenedGeometry;
        for (const RS_Entity* entity : reopened) {
            if (entity->isDeleted()) continue;
            CAPTURE(entity->rtti());
            reopenedGeometry.push_back(persistenceGeometry(*entity, 0));
        }
        REQUIRE(reopenedGeometry.size() == persistedGeometry.size());
        for (std::size_t i = 0; i < persistedGeometry.size(); ++i) {
            CAPTURE(i, persistedGeometry[i].sourceFixture, persistedGeometry[i].type, reopenedGeometry[i].type);
            CHECK(reopenedGeometry[i].type == persistedGeometry[i].type);
            // Bulge-derived coordinates can accumulate a small extra rounding delta on text DXF round-trips.
            const double coordinateTolerance = persistedGeometry[i].type == RS2::EntityPolyline ? 1.1e-8 : 1e-8;
            const bool canonicalArcOrder = persistedGeometry[i].reversedArc &&
                persistedGeometry[i].type == RS2::EntityArc;
            const auto checkVector = [coordinateTolerance](const RS_Vector& actual, const RS_Vector& expected,
                                                            const char* field) {
                INFO("geometry field=" << field);
                const double scale = std::max({1.0, std::abs(expected.x), std::abs(expected.y)});
                CHECK(std::abs(actual.x - expected.x) <= coordinateTolerance * scale);
                CHECK(std::abs(actual.y - expected.y) <= coordinateTolerance * scale);
            };
            // DXF/DWG ARC has canonical CCW endpoint order; reversed LibreCAD arcs
            // round-trip with the same locus but swapped start/end references.
            checkVector(reopenedGeometry[i].start,
                        canonicalArcOrder ? persistedGeometry[i].end : persistedGeometry[i].start, "start");
            checkVector(reopenedGeometry[i].end,
                        canonicalArcOrder ? persistedGeometry[i].start : persistedGeometry[i].end, "end");
            if (persistedGeometry[i].type != RS2::EntitySpline) {
                checkVector(reopenedGeometry[i].minimum, persistedGeometry[i].minimum, "minimum");
                checkVector(reopenedGeometry[i].maximum, persistedGeometry[i].maximum, "maximum");
            }
            REQUIRE(reopenedGeometry[i].references.size() == persistedGeometry[i].references.size());
            for (std::size_t point = 0; point < persistedGeometry[i].references.size(); ++point) {
                std::size_t expectedPoint = point;
                if (canonicalArcOrder && point == 0) expectedPoint = persistedGeometry[i].references.size() - 1;
                else if (canonicalArcOrder && point + 1 == persistedGeometry[i].references.size()) expectedPoint = 0;
                checkVector(reopenedGeometry[i].references[point], persistedGeometry[i].references[expectedPoint], "reference");
            }
            const double lengthScale = std::max(1.0, std::abs(persistedGeometry[i].length));
            CHECK(std::abs(reopenedGeometry[i].length - persistedGeometry[i].length) <= 1e-8 * lengthScale);
            REQUIRE(reopenedGeometry[i].splineData.has_value() == persistedGeometry[i].splineData.has_value());
            if (persistedGeometry[i].splineData) {
                const auto& expected = *persistedGeometry[i].splineData;
                const auto& actual = *reopenedGeometry[i].splineData;
                CAPTURE(expected.degree, expected.type, expected.controlPoints.size(), expected.knotslist.size(),
                        expected.weights.size(), actual.degree, actual.type, actual.controlPoints.size(),
                        actual.knotslist.size(), actual.weights.size());
                CHECK(actual.degree == expected.degree);
                CHECK(actual.type == expected.type);
                CHECK(actual.fitTolerance == expected.fitTolerance);
                CHECK(actual.fitTangentsConstrained == expected.fitTangentsConstrained);
                checkVector(actual.fitStartTangent, expected.fitStartTangent, "fit start tangent");
                checkVector(actual.fitEndTangent, expected.fitEndTangent, "fit end tangent");
                REQUIRE(actual.controlPoints.size() == expected.controlPoints.size());
                REQUIRE(actual.knotslist.size() == expected.knotslist.size());
                REQUIRE(actual.weights.size() == expected.weights.size());
                REQUIRE(actual.fitPoints.size() == expected.fitPoints.size());
                for (std::size_t point = 0; point < expected.controlPoints.size(); ++point)
                    checkVector(actual.controlPoints[point], expected.controlPoints[point], "spline control");
                for (std::size_t point = 0; point < expected.fitPoints.size(); ++point)
                    checkVector(actual.fitPoints[point], expected.fitPoints[point], "spline fit point");
                for (std::size_t knot = 0; knot < expected.knotslist.size(); ++knot)
                    CHECK(std::abs(actual.knotslist[knot] - expected.knotslist[knot]) <=
                          1e-8 * std::max(1.0, std::abs(expected.knotslist[knot])));
                for (std::size_t weight = 0; weight < expected.weights.size(); ++weight)
                    CHECK(std::abs(actual.weights[weight] - expected.weights[weight]) <=
                          1e-8 * std::max(1.0, std::abs(expected.weights[weight])));
                const auto thinEllipse = std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [&](const auto& fixture) {
                    return fixture.first == persistedGeometry[i].sourceFixture;
                });
                const auto thinEllipseCusp =
                    std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                 [&](const auto& fixture) { return fixture.first == persistedGeometry[i].sourceFixture; });
                const auto thinEllipseArc =
                    std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                 [&](const auto& fixture) { return fixture.first == persistedGeometry[i].sourceFixture; });
                if (thinEllipse != thinEllipseFixtures.end() || thinEllipseCusp != thinEllipseCuspFixtures.end() ||
                    thinEllipseArc != thinEllipseArcFixtures.end()) {
                    double distance = 0.0;
                    if (thinEllipseCusp != thinEllipseCuspFixtures.end()) {
                        distance = thinEllipseCusp->second;
                    }
                    else if (thinEllipse != thinEllipseFixtures.end()) {
                        distance = thinEllipse->second;
                    }
                    else {
                        REQUIRE(thinEllipseArc != thinEllipseArcFixtures.end());
                        distance = thinEllipseArc->second;
                    }
                    const double major = 1000.0 * std::abs(distance);
                    const auto ulp = [](const double value) {
                        return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                    };
                    const auto checkLocalPoint = [&](const RS_Vector& actualPoint, const RS_Vector& expectedPoint) {
                        const double tolerance = std::max({1e-9 * major, 64.0 * ulp(expectedPoint.x), 64.0 * ulp(expectedPoint.y)});
                        CHECK(std::abs(actualPoint.x - expectedPoint.x) <= tolerance);
                        CHECK(std::abs(actualPoint.y - expectedPoint.y) <= tolerance);
                    };
                    for (std::size_t point = 0; point < expected.controlPoints.size(); ++point)
                        checkLocalPoint(actual.controlPoints[point], expected.controlPoints[point]);
                    for (std::size_t point = 0; point < expected.fitPoints.size(); ++point)
                        checkLocalPoint(actual.fitPoints[point], expected.fitPoints[point]);
                }
            }
            const auto lineProfile = scaledLineProfile(persistedGeometry[i].sourceFixture);
            if (lineProfile) {
                REQUIRE(persistedGeometry[i].type == RS2::EntityLine);
                const double scale = scaledLineScales[*lineProfile];
                const auto ulp = [](const double value) {
                    return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                };
                const auto checkScaledLineVector = [&](const RS_Vector& actual, const RS_Vector& expected) {
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(expected.x), 64.0 * ulp(expected.y)});
                    CHECK(std::abs(actual.x - expected.x) <= tolerance);
                    CHECK(std::abs(actual.y - expected.y) <= tolerance);
                };
                checkScaledLineVector(reopenedGeometry[i].start, persistedGeometry[i].start);
                checkScaledLineVector(reopenedGeometry[i].end, persistedGeometry[i].end);
            }
        }
    }

    const qint64 linearRequestId = nextRequestId;
    Receipts linearReceipts;
    REQUIRE(owned.get().submit({token(linearRequestId), Req::GenerateSource{linearDefinition, {}}}, Client::Mode::Commit,
                               linearReceipts.into(0)));
    rt.until([&] { return linearReceipts.calls[0] != 0; });
    auto& linearCompletion = completed(linearReceipts.at(0), linearRequestId, 7);
    auto linearEditable = linearCompletion.nativeSource(attributes);
    REQUIRE(linearEditable);
    REQUIRE(linearEditable->hasGeneralizedSourceDefinition());
    auto linearToleranceSource = linearDefinition.source.makeEntity();
    REQUIRE(linearToleranceSource);
    const auto linearOptions = LC_OffsetWorkerTolerance::directOptions(
        linearDefinition, *linearToleranceSource);
    REQUIRE(linearOptions);
    CHECK(linearEditable->checkedWorldTolerance() ==
          linearOptions->tolerance.requestedGeometry);
    const auto linearCacheStamp = RS_Spline::geometryFingerprint(linearEditable->getData());
    linearEditable->move({2, 3});
    REQUIRE(linearEditable->hasGeneralizedSourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(linearEditable->getData()) != linearCacheStamp);
    auto movedLinearSource = linearDefinition.source.makeEntity();
    REQUIRE(movedLinearSource);
    movedLinearSource->move({2, 3});
    const auto expectedLinearSource = LC_OffsetSourceGeometry::capture(*movedLinearSource);
    REQUIRE(expectedLinearSource);
    CHECK(Req::Values::encodeSourceGeometry(linearEditable->sourceDefinition()->source) ==
        Req::Values::encodeSourceGeometry(*expectedLinearSource));
    CHECK(owned.get().healthyAndIdle());
    }

TEST_CASE("Worker preserves signed line offsets across scale and translation", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const std::array<std::pair<RS_Vector, RS_Vector>, 3> profiles{{
        {{0, 0}, {10, 0}},
        {{0, 0}, {6, 8}},
        {{6, 8}, {0, 0}},
    }};
    qint64 requestId = 1;
    for (const double scale : {1e-8, 1.0, 1e8}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (const auto& [rawStart, rawEnd] : profiles) {
                const RS_Vector start = rawStart * scale + translation;
                const RS_Vector end = rawEnd * scale + translation;
                const RS_Vector direction = (end - start).normalized();
                const RS_Vector leftNormal{-direction.y, direction.x};
                const LC_OffsetSourceGeometry source{RS_LineData{start, end}};
                for (const double sign : {1.0, -1.0}) {
                    const double signedDistance = sign * 0.02 * scale;
                    CAPTURE(scale, translationRatio, rawStart, rawEnd, signedDistance);
                    const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
                    Receipts receipts;
                    REQUIRE(owned.get().submit(
                        {token(requestId), Req::GenerateSource{definition, {}}},
                        Client::Mode::Commit, receipts.into(0)));
                    rt.until([&] { return receipts.calls[0] != 0; });
                    const auto& completion = completed(receipts.at(0), requestId, 7);
                    const auto& result = std::get<Reply::Native>(completion.reply().result);
                    REQUIRE(result.engineStatus);
                    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
                    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                    REQUIRE(result.ordinary.size() == 1);
                    const auto* segment = std::get_if<Req::Segment>(&result.ordinary.front());
                    REQUIRE(segment);
                    const RS_Vector expectedStart = start + leftNormal * signedDistance;
                    const RS_Vector expectedEnd = end + leftNormal * signedDistance;
                    const auto withinRounding = [scale](const RS_Vector& actual, const RS_Vector& expected) {
                        const double tolerance = std::max({1e-12 * scale,
                            64.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(expected.x)),
                            64.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(expected.y))});
                        return std::hypot(actual.x - expected.x, actual.y - expected.y) <= tolerance;
                    };
                    CHECK(withinRounding(segment->start, expectedStart));
                    CHECK(withinRounding(segment->end, expectedEnd));
                    const auto editable = completion.nativeSource(attributes);
                    REQUIRE(editable);
                    REQUIRE(editable->sourceDefinition());
                    CHECK(editable->sourceDefinition()->signedDistance == signedDistance);
                    CHECK(owned.get().healthyAndIdle());
                    ++requestId;
                }
            }
        }
    }
}

TEST_CASE("Worker joined op8 validates a typed native source cache before materialization", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};

    Receipts generatedReceipts;
    REQUIRE(owned.get().submit({token(1), Req::GenerateSource{definition, {}}},
        Client::Mode::Commit, generatedReceipts.into(0)));
    rt.until([&] { return generatedReceipts.calls[0] != 0; });
    const auto& generated = completed(generatedReceipts.at(0), 1, 7);
    const auto& generatedResult = std::get<Reply::Native>(generated.reply().result);
    REQUIRE(generatedResult.ordinary.size() == 1);
    RS_SplineData cache;
    if (const auto* spline = std::get_if<RS_SplineData>(&generatedResult.ordinary.front())) cache = *spline;
    else {
        const auto& line = std::get<Req::Segment>(generatedResult.ordinary.front());
        cache.degree = 1; cache.controlPoints = {line.start, line.end};
        cache.knotslist = {0, 0, 1, 1}; cache.weights = {1, 1};
    }

    Receipts validatedReceipts;
    const Req::ValidateSourceCache validation{cache, definition, {}};
    REQUIRE(owned.get().submit({token(2), validation}, Client::Mode::Commit, validatedReceipts.into(0)));
    rt.until([&] { return validatedReceipts.calls[0] != 0; });
    const auto& validated = completed(validatedReceipts.at(0), 2, 8);
    auto native = validated.nativeValidatedSource(attributes);
    REQUIRE(native);
    CHECK(native->hasGeneralizedSourceDefinition());
    REQUIRE(native->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
        Req::Values::encodeSourceDefinition(definition));

    auto altered = validation;
    altered.cache.controlPoints.back().y += 1;
    Receipts rejectedReceipts;
    REQUIRE(owned.get().submit({token(3), altered}, Client::Mode::Commit, rejectedReceipts.into(0)));
    rt.until([&] { return rejectedReceipts.calls[0] != 0; });
    const auto& rejected = completed(rejectedReceipts.at(0), 3, 8);
    CHECK_FALSE(rejected.nativeValidatedSource(attributes));
    CHECK(std::get<Reply::Native>(rejected.reply().result).refusal ==
        LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Repeated fit-point sources generate and admit typed worker caches",
          "[lc-offsetcurve][worker-client][fit-points][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    std::array<LC_SplinePointsData, 8> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}};
    for (std::size_t i = 0; i < 2; ++i) {
        profiles[i + 2] = profiles[i];
        const double angle = 37.0 * std::acos(-1.0) / 180.0;
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        for (RS_Vector& point : profiles[i + 2].splinePoints) {
            point = {1e6 + point.x * cosine - point.y * sine,
                     -2e6 + point.x * sine + point.y * cosine};
        }
    }
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, 0}};
    profiles[5] = LC_SplinePointsData{false, false};
    profiles[5].splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].splinePoints = {{0, 0}, {10, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].splinePoints = {{0, 0}, {10, 0}, {10.001, 0}, {13, 8}, {4, 13}, {-3, 8}};
    for (auto& profile : profiles) profile.fitTolerance = 1e-8;
    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_OffsetSourceGeometry source{profiles[profileIndex]};
        const std::array<double, 4> signedDistances = profileIndex == 5
            ? std::array<double, 4>{0.02, -0.02, 0.05, -0.05}
            : std::array<double, 4>{0.2, -0.2, 0.5, -0.5};
        for (const double signedDistance : signedDistances) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());

            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
            auto native = generated.nativeSource(attributes);
            REQUIRE(native);
            REQUIRE(native->hasGeneralizedSourceDefinition());
            REQUIRE_FALSE(native->hasEditableDefinition());
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(native->getData(), cache);

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->hasGeneralizedSourceDefinition());
            REQUIRE(admitted->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(admitted->getData(), cache);

            auto altered = validation;
            altered.cache.controlPoints.back().y += 1.0;
            Receipts rejectedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 2), altered}, Client::Mode::Commit,
                rejectedReceipts.into(0)));
            rt.until([&] { return rejectedReceipts.calls[0] != 0; });
            const auto& rejected = completed(rejectedReceipts.at(0), requestId + 2, 8);
            CHECK_FALSE(rejected.nativeValidatedSource(attributes));
            CHECK(std::get<Reply::Native>(rejected.reply().result).refusal ==
                  LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK(owned.get().healthyAndIdle());
            requestId += 3;
        }
    }
}

TEST_CASE("Fit-point conditioning survives worker generation and cache admission under similarities",
          "[lc-offsetcurve][worker-client][fit-points][conditioning][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const std::array<double, 3> scales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> origins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    qint64 requestId = 1;

    for (const bool closed : {false, true}) {
        for (std::size_t transformIndex = 0; transformIndex < scales.size(); ++transformIndex) {
            const double scale = scales[transformIndex];
            const double gap = closed ? 5.1e-4 : 5.1e-5;
            const bool reflected = transformIndex == 2;
            LC_SplinePointsData data{closed, false};
            data.fitTolerance = 1e-8 * scale;
            if (closed)
                data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
            else
                data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
            const RS_Vector origin = origins[transformIndex] * scale;
            for (RS_Vector& point : data.splinePoints) {
                point.x = origin.x + scale * point.x;
                point.y = origin.y + scale * (reflected ? -point.y : point.y);
            }

            CAPTURE(closed, scale, origin.x, origin.y, reflected);
            const LC_OffsetSourceGeometry source{data};
            REQUIRE(source.isWellFormed());
            const double distance = (closed ? 0.2 : 0.02) * scale;
            for (const double signedDistance : {distance, -distance}) {
                CAPTURE(signedDistance);
                const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4 * scale, false};
                Receipts generatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
                    generatedReceipts.into(0)));
                rt.until([&] { return generatedReceipts.calls[0] != 0; });
                const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
                const auto& result = std::get<Reply::Native>(generated.reply().result);
                REQUIRE(result.engineStatus);
                CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                REQUIRE_FALSE(result.ordinary.empty());

                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
                const Req::ValidateSourceCache validation{cache, definition, {}};
                Receipts validatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId + 1), validation}, Client::Mode::Commit,
                    validatedReceipts.into(0)));
                rt.until([&] { return validatedReceipts.calls[0] != 0; });
                const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
                auto admitted = validated.nativeValidatedSource(attributes);
                REQUIRE(admitted);
                REQUIRE(admitted->sourceDefinition());
                CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                      Req::Values::encodeSourceDefinition(definition));
                exactCache(admitted->getData(), cache);
                CHECK(owned.get().healthyAndIdle());
                requestId += 2;
            }
        }
    }
}

TEST_CASE("Worker cache admission preserves near-coincident chord placement variants",
          "[lc-offsetcurve][worker-client][fit-points][conditioning][placement][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const double openGap = 2e-4;
    const double closedGap = 2e-3;
    std::array<LC_SplinePointsData, 8> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {openGap, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1 + openGap, 1 + openGap}, {2, 0}, {3, 1}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + openGap, 1}};
    profiles[3] = profiles[1];
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].splinePoints = {{0, 0}, {closedGap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[5] = LC_SplinePointsData{true, false};
    profiles[5].splinePoints = {{0, 0}, {10, 0}, {10 + closedGap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + closedGap, 8}, {4, 13}, {-3, 8}};
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, closedGap}};
    for (auto& profile : profiles) profile.fitTolerance = 1e-8;
    std::reverse(profiles[3].splinePoints.begin(), profiles[3].splinePoints.end());

    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_OffsetSourceGeometry source{profiles[profileIndex]};
        REQUIRE(source.isWellFormed());
        const double distance = 10.0 * (profileIndex < 4 ? openGap : closedGap);
        for (const double signedDistance : {distance, -distance}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
                generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            const auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(admitted->getData(), cache);
            requestId += 2;
        }
    }
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Endpoint repeated fit-point sources normalize and admit worker caches",
          "[lc-offsetcurve][worker-client][fit-points][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    std::array<LC_SplinePointsData, 3> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        for (const double signedDistance : {-.5, -.2, .2, .5}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{profiles[profileIndex]}, signedDistance, 1e-4, false};
            Receipts receipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& completion = completed(receipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(result.changed);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto native = validated.nativeValidatedSource(attributes);
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(native->getData(), cache);
            requestId += 2;
        }
    }
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Worker-generated repeated fit-point caches round-trip through DXF and DWG",
          "[lc-offsetcurve][worker-client][fit-points][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-repeated-fit-points");
    auto& rt = runtime();
    OwnedClient owned{rt};
    std::vector<LC_SplinePointsData> profiles(13);
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {2, 0}, {3, 1}};
    profiles[3] = LC_SplinePointsData{false, false};
    profiles[3].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 2}, {4, 0}, {4, 0}, {5, 1}};
    profiles[4] = profiles[3];
    std::reverse(profiles[4].splinePoints.begin(), profiles[4].splinePoints.end());
    profiles[5] = profiles[0];
    profiles[6] = profiles[3];
    profiles[7] = profiles[4];
    profiles[8] = LC_SplinePointsData{false, false};
    profiles[8].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {1, 1}, {3, 2}, {4, 0}};
    profiles[9] = profiles[8];
    std::reverse(profiles[9].splinePoints.begin(), profiles[9].splinePoints.end());
    profiles[10] = profiles[8];
    profiles[11] = profiles[9];
    profiles[12] = LC_SplinePointsData{false, false};
    profiles[12].splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    const double angle = 37.0 * std::acos(-1.0) / 180.0;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    for (RS_Vector& point : profiles[5].splinePoints) {
        point = {1e6 + point.x * cosine - point.y * sine, -2e6 + point.x * sine + point.y * cosine};
    }
    for (RS_Vector& point : profiles[6].splinePoints) {
        point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                 -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
    }
    for (RS_Vector& point : profiles[7].splinePoints) {
        point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                 -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
    }
    for (std::size_t profileIndex : {10U, 11U}) {
        for (RS_Vector& point : profiles[profileIndex].splinePoints) {
            point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                     -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
        }
    }

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDWG2007, "r2007.dwg"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_SplinePointsData& sourceData = profiles[profileIndex];
        const std::array<double, 4> distances{-.5, -.2, .2, .5};
        const double distanceScale = profileIndex == 6 || profileIndex == 7 ||
                                     profileIndex == 10 || profileIndex == 11
                                         ? 1e-3 : profileIndex == 12 ? 0.1 : 1.0;
        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            const double signedDistance = distances[distanceIndex] * distanceScale;
            CAPTURE(distanceIndex, signedDistance);
            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4, false};
            const qint64 requestId = static_cast<qint64>(profileIndex * distances.size() + distanceIndex + 1);
            Receipts receipts;
            REQUIRE(owned.get().submit({token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& generated = completed(receipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            RS_SplineData expected;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, expected));

            RS_Graphic graphic;
            graphic.initForNewDocument();
            auto* sourceLayer = new RS_Layer("Fit source");
            auto* offsetLayer = new RS_Layer("Offset");
            graphic.addLayer(sourceLayer);
            graphic.addLayer(offsetLayer);
            auto* sourceEntity = new LC_SplinePoints(&graphic, sourceData);
            graphic.addEntity(sourceEntity);
            sourceEntity->setLayer(sourceLayer);
            auto* offsetEntity = new RS_Spline(&graphic, expected);
            graphic.addEntity(offsetEntity);
            offsetEntity->setLayer(offsetLayer);

            for (const Lane& lane : lanes) {
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2007 || lane.format == RS2::FormatDWG2018)
                    continue;
#endif
                CAPTURE(lane.extension);
                const auto path = directory.file(std::to_string(profileIndex) + "-" + std::to_string(distanceIndex) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() &&
                    (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2007 || lane.format == RS2::FormatDWG2018)) {
                    QProcess reader;
                    reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                    REQUIRE(reader.waitForStarted());
                    REQUIRE(reader.waitForFinished(30000));
                    INFO(reader.readAllStandardError().toStdString());
                    REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                    REQUIRE(reader.exitCode() == 0);
                    const QByteArray output = reader.readAllStandardOutput();
                    REQUIRE_FALSE(output.isEmpty());
                    QJsonParseError parseError;
                    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
                    REQUIRE(parseError.error == QJsonParseError::NoError);
                    REQUIRE(document.isObject());
                    bool foundExpectedSpline = false;
                    for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() != "SPLINE" || object.value("degree").toInt() != expected.degree)
                            continue;
                        const QJsonArray knots = object.value("knots").toArray();
                        const QJsonArray controls = object.value("ctrl_pts").toArray();
                        if (knots.size() != static_cast<qsizetype>(expected.knotslist.size()) ||
                            controls.size() != static_cast<qsizetype>(expected.controlPoints.size()))
                            continue;
                        bool sameGeometry = true;
                        for (qsizetype i = 0; i < knots.size() && sameGeometry; ++i) {
                            sameGeometry = std::abs(knots[i].toDouble() - expected.knotslist[static_cast<std::size_t>(i)]) <= 1e-11;
                        }
                        for (qsizetype i = 0; i < controls.size() && sameGeometry; ++i) {
                            const auto index = static_cast<std::size_t>(i);
                            const QJsonObject point = controls[i].toObject();
                            const RS_Vector& wanted = expected.controlPoints[index];
                            const double weight = expected.weights.empty() ? 1.0 : expected.weights[index];
                            sameGeometry = std::abs(point.value("x").toDouble() - wanted.x) <= 1e-10 &&
                                std::abs(point.value("y").toDouble() - wanted.y) <= 1e-10 &&
                                std::abs(point.value("z").toDouble() - wanted.z) <= 1e-10 &&
                                std::abs(point.value("w").toDouble(1.0) - weight) <= 1e-10;
                        }
                        foundExpectedSpline = foundExpectedSpline || sameGeometry;
                    }
                    CHECK(foundExpectedSpline);
                }
#endif
                RS_Graphic reloaded;
                REQUIRE(lc::test::importDrawing(reloaded, path, lane.format));
                std::vector<RS_Spline*> offsets;
                for (RS_Entity* entity : reloaded) {
                    if (!entity->getLayer() || entity->getLayer()->getName() != "Offset")
                        continue;
                    auto* spline = dynamic_cast<RS_Spline*>(entity);
                    REQUIRE(spline);
                    offsets.push_back(spline);
                }
                REQUIRE(offsets.size() == 1);
                const RS_SplineData& actual = offsets.front()->getData();
                CHECK(actual.degree == expected.degree);
                CHECK(actual.knotslist == expected.knotslist);
                CHECK(actual.weights == expected.weights);
                REQUIRE(actual.controlPoints.size() == expected.controlPoints.size());
                for (std::size_t i = 0; i < expected.controlPoints.size(); ++i)
                    CHECK(actual.controlPoints[i].distanceTo(expected.controlPoints[i]) < 1e-10);
                CHECK(actual.fitPoints.empty());
            }
        }
    }
}

TEST_CASE("Worker typed-source edit replaces cache and definition atomically", "[lc-offsetcurve][worker-client][typed-source-edit]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const LC_OffsetSourceDefinition originalDefinition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    Receipts initialReceipts;
    REQUIRE(owned.get().submit({token(1), Req::GenerateSource{originalDefinition, {}}},
        Client::Mode::Commit, initialReceipts.into(0)));
    rt.until([&] { return initialReceipts.calls[0] != 0; });
    const auto& initialCompletion = completed(initialReceipts.at(0), 1, 7);
    auto editable = initialCompletion.nativeSource(attributes);
    REQUIRE(editable);

    auto replacementDefinition = originalDefinition;
    replacementDefinition.signedDistance = .75;
    auto preparation = LC_OffsetWorkerEdit::prepareSourceDefinition(*editable, replacementDefinition, {});
    REQUIRE(preparation.generateSource());
    CHECK_FALSE(preparation.result());
    Receipts editReceipts;
    REQUIRE(owned.get().submit({token(2), *preparation.generateSource()}, Client::Mode::Commit,
        editReceipts.into(0)));
    rt.until([&] { return editReceipts.calls[0] != 0; });
    const auto& editCompletion = completed(editReceipts.at(0), 2, 7);
    const auto oldCache = RS_Spline::geometryFingerprint(editable->getData());
    const auto outcome = editCompletion.apply(*editable);
    REQUIRE(outcome);
    CHECK(outcome.changed);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
        Req::Values::encodeSourceDefinition(replacementDefinition));
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) != oldCache);
    CHECK(editable->hasGeneralizedSourceDefinition());
    CHECK(owned.get().healthyAndIdle());
}
