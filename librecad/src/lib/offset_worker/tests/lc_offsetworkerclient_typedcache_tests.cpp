/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Typed worker caches: signed line similarities, operation-8 admission, repeated fit-point caches through files, and atomic source edits.

#include "lc_offsetworkerclient_fixture.h"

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
