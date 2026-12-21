/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Reversed ellipse precision and tangent scaling under similarity transforms.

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
