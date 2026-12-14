/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Typed source caches validated by operation 8 and promoted from DXF and DWG carriers, family by family.

#include "lc_offsetcurve_hostilefile_fixture.h"

TEST_CASE("typed source DXF import materializes only an operation-8 validated cache",
          "[lc-offsetcurve][import-session][typed-source][validation]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-typed-source-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    RS_Line source{nullptr, std::get<RS_LineData>(definition.source.value)};
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        source, .5, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .5), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    LC_CurveOffsetMaterializationResult materialized = LC_CurveOffset::materializeBranches(
        source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* line = dynamic_cast<const RS_Line*>(materialized.entities.front().get());
    REQUIRE(line);

    for (const bool dwg : {false, true}) {
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        xd::Definition xdata;
        xdata.source = definition;
        xd::Options encoding;
        if (dwg) { encoding.eed = true; encoding.textEncoding = xd::TextEncoding::Utf16; }
        else encoding.asciiDxf = false;
        const auto tags = xd::forExport({std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            xdata, encoding);
        REQUIRE(tags);
        DRW_Spline cache = f::raw(1, *tags);
        cache.controllist.clear();
        cache.controllist.push_back(std::make_shared<DRW_Coord>(line->getStartpoint().x,
            line->getStartpoint().y, 0));
        cache.controllist.push_back(std::make_shared<DRW_Coord>(line->getEndpoint().x,
            line->getEndpoint().y, 0));
        cache.knotslist = {0, 0, 1, 1};
        cache.weightlist = {1, 1};
        cache.degree = 1;
        cache.flags = 8;
        cache.m_scenario = 1;
        cache.ncontrol = 2;
        cache.nknots = 4;
        cache.nfit = 0;

        const auto input = directory.file(dwg ? "validated.dwg" : "validated.dxf");
#ifdef DWGSUPPORT
        if (dwg) f::dwgFile(input, cache, DRW::AC1032);
        else f::binaryDxf(input, cache, DRW::AC1032);
#else
        f::binaryDxf(input, cache, DRW::AC1032);
#endif
        LC_OffsetImportSession session;
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        const auto format = dwg ? RS2::FormatDWG2018 : RS2::FormatDXFRW2018;
        REQUIRE(session.start(QString::fromStdString(input.string()), format,
            RS2::DxfTextEncoding::Declared, false,
            [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
        QElapsedTimer elapsed; elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < 35000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome->graphic);
        CHECK(outcome->admitted == 1);
        CHECK(outcome->downgraded == 0);
        auto* imported = dynamic_cast<LC_OffsetCurve*>(f::sole(*outcome->graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expected = values::encodeSourceDefinition(definition);
        const auto received = values::encodeSourceDefinition(*imported->sourceDefinition());
        REQUIRE(expected); REQUIRE(received);
        CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
        CHECK(imported->getData().controlPoints.size() == 2);

        cache.controllist.front()->y += .125;
        const auto refusedInput = directory.file(dwg ? "modified-cache.dwg" : "modified-cache.dxf");
#ifdef DWGSUPPORT
        if (dwg) f::dwgFile(refusedInput, cache, DRW::AC1032);
        else f::binaryDxf(refusedInput, cache, DRW::AC1032);
#else
        f::binaryDxf(refusedInput, cache, DRW::AC1032);
#endif
        LC_OffsetImportSession refusedSession;
        std::optional<LC_OffsetImportSession::Outcome> refused;
        REQUIRE(refusedSession.start(QString::fromStdString(refusedInput.string()), format,
            RS2::DxfTextEncoding::Declared, false,
            [&](LC_OffsetImportSession::Outcome result) { refused.emplace(std::move(result)); }));
        elapsed.restart();
        while (!refused) {
            REQUIRE(elapsed.elapsed() < 35000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(refused->status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(refused->graphic);
        CHECK(refused->downgraded == 1);
        auto* ordinary = f::sole(*refused->graphic);
        CHECK(dynamic_cast<LC_OffsetCurve*>(ordinary) == nullptr);
        const auto preserved = xd::parseAndStrip(ordinary->getDrwExtData(), encoding);
        CHECK(preserved.status == xd::Status::Schema2);
        REQUIRE(preserved.definition);
        REQUIRE(preserved.definition->source);
    }
}

TEST_CASE("all-family cache witness preserves every admitted or downgraded carrier",
          "[lc-offsetcurve][import-session][typed-source][cache-witness]") {
    Setup setup;
    namespace xd = LC_OffsetCurveXData;
    constexpr auto kinds = LC_OffsetSourceGeometry::SupportedKinds;
    const auto fixture = std::filesystem::path(__FILE__).parent_path() /
        "testdata" / "offsetcurve_cache_repro" /
        "offset-source-picker-all-families-r2018.dxf";

    const std::string file = lc::test::fileBytes(fixture);
    REQUIRE(file.size() == 54652);
    const QByteArray bytes = QByteArray::fromStdString(file);
    CHECK(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().toStdString() ==
          "dc8908f98abe325b415ede46efbf76989473a36623cbd7253f04e1ff8ac1c12d");

    const auto cacheSignature = [](const RS_SplineData& data) {
        std::ostringstream out;
        cacheState(out, data);
        return out.str();
    };
    std::array<std::optional<std::string>, kinds.size()> savedCaches{};
    std::array<std::optional<std::string>, kinds.size()> fallbackCaches{};
    const auto kindIndex = [&](LC_OffsetSourceGeometry::Kind kind)
        -> std::optional<std::size_t> {
        const auto it = std::find(kinds.begin(), kinds.end(), kind);
        if (it == kinds.end()) return std::nullopt;
        return static_cast<std::size_t>(std::distance(kinds.begin(), it));
    };

    bool snapshotValid = true;
    LC_OffsetImportSession session;
    LC_OffsetImportSessionTestAccess::afterSnapshotParse(session,
        [&](RS_Graphic& parsed) {
            for (const RS_Entity* entity : parsed) {
                const auto* placeholder =
                    dynamic_cast<const LC_OffsetImportPlaceholder*>(entity);
                if (!placeholder) continue;
                const auto& source = placeholder->carrier().definition.source;
                if (!source) {
                    snapshotValid = false;
                    continue;
                }
                const auto index = kindIndex(source->source.kind());
                if (!index || savedCaches[*index]) {
                    snapshotValid = false;
                    continue;
                }
                savedCaches[*index] = cacheSignature(placeholder->carrier().cache);
                fallbackCaches[*index] = cacheSignature(placeholder->getData());
            }
        });

    std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(fixture.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false,
        [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed;
    elapsed.start();
    while (!outcome) {
        REQUIRE(elapsed.elapsed() < 35000);
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(outcome->graphic);
    CHECK(snapshotValid);
    CHECK(std::all_of(savedCaches.begin(), savedCaches.end(),
        [](const auto& cache) { return cache.has_value(); }));

    std::array<bool, kinds.size()> resolved{};
    std::size_t promoted = 0;
    std::size_t downgraded = 0;
    bool placeholderRemains = false;
    xd::Options encoding;
    encoding.asciiDxf = true;
    for (const RS_Entity* entity : *outcome->graphic) {
        placeholderRemains |=
            dynamic_cast<const LC_OffsetImportPlaceholder*>(entity) != nullptr;
        if (const auto* native = dynamic_cast<const LC_OffsetCurve*>(entity)) {
            REQUIRE(native->sourceDefinition());
            const auto index = kindIndex(native->sourceDefinition()->source.kind());
            REQUIRE(index);
            REQUIRE_FALSE(resolved[*index]);
            resolved[*index] = true;
            REQUIRE(savedCaches[*index]);
            CHECK(cacheSignature(native->getData()) == *savedCaches[*index]);
            ++promoted;
            continue;
        }

        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        if (!spline || f::markerCount(entity->getDrwExtData()) == 0) continue;
        const auto parsed = xd::parseAndStrip(entity->getDrwExtData(), encoding);
        REQUIRE(parsed.status == xd::Status::Schema2);
        REQUIRE(parsed.definition);
        REQUIRE(parsed.definition->source);
        const auto index = kindIndex(parsed.definition->source->source.kind());
        REQUIRE(index);
        REQUIRE_FALSE(resolved[*index]);
        resolved[*index] = true;
        REQUIRE(fallbackCaches[*index]);
        CHECK(cacheSignature(spline->getData()) == *fallbackCaches[*index]);
        ++downgraded;
    }

    CHECK_FALSE(placeholderRemains);
    CHECK(std::all_of(resolved.begin(), resolved.end(), [](bool value) { return value; }));
    CHECK(promoted == outcome->admitted);
    CHECK(downgraded == outcome->downgraded);
    CHECK(promoted + downgraded == kinds.size());
    CHECK(promoted == kinds.size());
    CHECK(downgraded == 0);
}

TEST_CASE("typed source families promote from real DXF and DWG cache carriers",
          "[lc-offsetcurve][import-session][typed-source][cache-promotion][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-conic-source-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    const double tau = 2.0 * M_PI;
    LC_OffsetWorkerClient worker;
    qint64 nextRequestId = 1;
    const auto runWorker = [&](auto operation) {
        req::Request request;
        request.token = {nextRequestId++, 1, 1, 1};
        request.operation = std::move(operation);
        std::optional<LC_OffsetWorkerClient::Outcome> outcome;
        REQUIRE(worker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
            [&](LC_OffsetWorkerClient::Outcome completed) { outcome.emplace(std::move(completed)); }));
        QElapsedTimer elapsed;
        elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
        REQUIRE(outcome->completed);
        CHECK(outcome->completed->isJoined());
        CHECK(worker.healthyAndIdle());
        return std::move(outcome->completed);
    };
    const auto singleSpanRationalSpline = [](const std::size_t degree) {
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
        return data;
    };
    const auto twoSpanRationalSpline = [](const std::size_t degree) {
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
        return data;
    };
    const auto nonuniformRationalSpline = [](const std::size_t degree) {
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
        return data;
    };
    const auto repeatedKnotRationalSpline = [](const std::size_t degree) {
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
        return data;
    };
    const auto asymmetricRationalSpline = [](const std::size_t degree) {
        constexpr std::array<double, 8> yValues{0.0, 1.5, -.4, 2.2, .3, 1.1, -1.0, .5};
        constexpr std::array<double, 8> weights{.7, 1.5, .6, 1.8, .85, 1.3, 2.0, .9};
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 1; ++i) {
            data.controlPoints.emplace_back(.8 * static_cast<double>(i) + .04 * (i % 2),
                                            yValues[i]);
            data.weights.push_back(weights[i]);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.push_back(degree == 4 ? .3 : .62);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const std::array<LC_OffsetSourceGeometry, 30> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {4, 0}, .6, 0, tau, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{3, -2}, {3, 0}, .7, .2, 2.1, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{-3, 1}, {2, 1}, .8, 1.8, .1, true}},
        LC_OffsetSourceGeometry{RS_EllipseData{{1, -2}, {2, 0}, 1.4, .3, 2.3, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, 0, true}},
        LC_OffsetSourceGeometry{RS_ArcData{{-1, 2}, 2.5, .2, 2.4, true}},
        LC_OffsetSourceGeometry{RS_CircleData{{1, -1}, 2}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-4, 4}, RS_Vector{0, -4}, RS_Vector{4, 4}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{4, 4}, RS_Vector{0, -4}, RS_Vector{-4, 4}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{4, 4}, RS_Vector{-6, 9}, RS_Vector{4, 14}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{singleSpanRationalSpline(4)},
        LC_OffsetSourceGeometry{singleSpanRationalSpline(6)},
        LC_OffsetSourceGeometry{twoSpanRationalSpline(4)},
        LC_OffsetSourceGeometry{twoSpanRationalSpline(6)},
        LC_OffsetSourceGeometry{nonuniformRationalSpline(4)},
        LC_OffsetSourceGeometry{nonuniformRationalSpline(6)},
        LC_OffsetSourceGeometry{repeatedKnotRationalSpline(4)},
        LC_OffsetSourceGeometry{repeatedKnotRationalSpline(6)},
        LC_OffsetSourceGeometry{asymmetricRationalSpline(4)},
        LC_OffsetSourceGeometry{asymmetricRationalSpline(6)}
    };
    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    std::size_t representativeNativeWriterCases = 0;
    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        CAPTURE(sourceIndex, static_cast<int>(sources[sourceIndex].kind()));
        const auto* splineSource =
            std::get_if<RS_SplineData>(&sources[sourceIndex].value);
        const std::vector<double> signedDistances = splineSource && splineSource->degree > 3
                ? std::vector<double>{-.01, .01}
            :
            sources[sourceIndex].kind() == LC_OffsetSourceGeometry::Kind::BoundedHyperbola
                ? std::vector<double>{-.5, -.3, -.1, .1, .3, .5}
                : (std::get_if<RS_EllipseData>(&sources[sourceIndex].value) &&
                   std::get<RS_EllipseData>(sources[sourceIndex].value).ratio == .2)
                    ? std::vector<double>{-.08, -.07, -.05, .05, .07, .08}
                : std::vector<double>{-.4, -.1, .1, .4};
        for (const double signedDistance : signedDistances) {
            CAPTURE(signedDistance);
            const double relativeTolerance = splineSource && splineSource->degree > 3
                ? 2e-3 : 1e-4;
            const LC_OffsetSourceDefinition definition{
                sources[sourceIndex], signedDistance, relativeTolerance, false};
            auto source = definition.source.makeEntity();
            REQUIRE(source);
            auto generation = runWorker(req::GenerateSource{definition, {}});
            const auto& generatedReply = generation->reply();
            REQUIRE(generatedReply.operation == 7);
            REQUIRE(std::holds_alternative<LC_OffsetWorkerResult::Native>(generatedReply.result));
            const auto& generated = std::get<LC_OffsetWorkerResult::Native>(generatedReply.result);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == LC_OffsetWorkerResult::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            const auto generatedNative = generation->nativeSource(*source);
            REQUIRE(generatedNative);
            RS_SplineData expectedCache = generatedNative->getData();
            RS_Spline checkedCache{nullptr, expectedCache};
            REQUIRE(checkedCache.validate());

            for (const auto& fileFormat : formats) {
                const auto [lane, dwg, version, formatSuffix] = fileFormat;
                CAPTURE(formatSuffix);
#ifndef DWGSUPPORT
                if (dwg) continue;
#endif
                xd::Definition xdata;
                xdata.source = definition;
                xd::Options encoding;
                if (dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                } else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport(
                    {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                    xdata, encoding);
                REQUIRE(tags);
                DRW_Spline cache = f::raw(1, *tags);
                cache.controllist.clear();
                for (const auto& point : expectedCache.controlPoints)
                    cache.controllist.push_back(
                        std::make_shared<DRW_Coord>(point.x, point.y, 0));
                cache.knotslist = expectedCache.knotslist;
                cache.weightlist = expectedCache.weights;
                cache.degree = expectedCache.degree;
                cache.flags = 8;
                cache.m_scenario = 1;
                cache.ncontrol = cache.controllist.size();
                cache.nknots = cache.knotslist.size();
                cache.nfit = 0;

                const auto suffix = std::to_string(sourceIndex) +
                    (signedDistance < 0 ? "-right" : "-left") +
                    "-" + formatSuffix;
                const auto input = directory.file(suffix);
#ifdef DWGSUPPORT
                if (dwg) f::dwgFile(input, cache, version);
                else f::binaryDxf(input, cache, version);
#else
                f::binaryDxf(input, cache, version);
#endif
                const auto outcome = stagedImport(input, lane);
                REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(outcome.graphic);
                CHECK(outcome.admitted == 1);
                CHECK(outcome.downgraded == 0);
                const auto* imported = dynamic_cast<const LC_OffsetCurve*>(
                    f::sole(*outcome.graphic));
                REQUIRE(imported);
                REQUIRE(imported->sourceDefinition());
                const auto expectedSource = values::encodeSourceDefinition(definition);
                const auto importedSource = values::encodeSourceDefinition(
                    *imported->sourceDefinition());
                REQUIRE(expectedSource);
                REQUIRE(importedSource);
                CHECK(QCborValue(*expectedSource).toCbor() ==
                      QCborValue(*importedSource).toCbor());
                CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
                      RS_Spline::geometryFingerprint(expectedCache));

                const bool representativeWriterCase = signedDistance == -.1 &&
                    (sourceIndex == 0 || sourceIndex == 6 || sourceIndex == 7 ||
                     sourceIndex == 19);
                if (representativeWriterCase) {
                    const auto nativeOutput = directory.file(
                        "native-" + suffix);
                    REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                                     ::format(lane)));
                    const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
                    INFO("native typed-source writer round-trip " << suffix);
                    REQUIRE(nativeRoundTrip.status ==
                            LC_OffsetImportSession::Status::Complete);
                    REQUIRE(nativeRoundTrip.graphic);
                    CHECK(nativeRoundTrip.admitted == 1);
                    CHECK(nativeRoundTrip.downgraded == 0);
                    const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
                        f::sole(*nativeRoundTrip.graphic));
                    REQUIRE(roundTripped);
                    REQUIRE(roundTripped->sourceDefinition());
                    const auto roundTripSource = values::encodeSourceDefinition(
                        *roundTripped->sourceDefinition());
                    REQUIRE(roundTripSource);
                    CHECK(QCborValue(*expectedSource).toCbor() ==
                          QCborValue(*roundTripSource).toCbor());
                    CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
                          RS_Spline::geometryFingerprint(expectedCache));
                    ++representativeNativeWriterCases;
                }
            }
        }
    }
#ifdef DWGSUPPORT
    CHECK(representativeNativeWriterCases == 4 * formats.size());
#else
    CHECK(representativeNativeWriterCases == 4 * (formats.size() - 2));
#endif
}

TEST_CASE("high-eccentricity ellipse refuses partial cache promotion across file lanes",
          "[lc-offsetcurve][import-session][typed-source][ellipse][refusal]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-thin-ellipse-refusal");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    const double tau = 2.0 * M_PI;
    const std::array<LC_OffsetSourceGeometry, 2> sourceGeometries{
        LC_OffsetSourceGeometry{
            RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, 0, true}}};

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{
        {{Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
         {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
         {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
         {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
         {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    for (std::size_t sourceIndex = 0; sourceIndex < sourceGeometries.size();
         ++sourceIndex) {
        const auto& sourceGeometry = sourceGeometries[sourceIndex];
        const auto* ellipse = std::get_if<RS_EllipseData>(&sourceGeometry.value);
        REQUIRE(ellipse);
        const double inwardSign = ellipse->reversed ? -1.0 : 1.0;
        for (const double magnitude : {.09, .1, .4}) {
            const double signedDistance = inwardSign * magnitude;
            CAPTURE(sourceIndex, signedDistance);
            const LC_OffsetSourceDefinition definition{sourceGeometry, signedDistance,
                                                       1e-4, false};
            auto source = definition.source.makeEntity();
            REQUIRE(source);
            const auto options = LC_OffsetWorkerTolerance::directOptions(
                *source, magnitude, definition.relativeTolerance).value();
            const auto generated = LC_CurveOffset::buildDirectBranches(
                *source,
                LC_CurveOffset::makeSideRequest(signedDistance < 0
                                                    ? LC_CurveOffsetSide::Right
                                                    : LC_CurveOffsetSide::Left,
                                                magnitude),
                options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
            const auto materialized = LC_CurveOffset::materializeBranches(
                *source, generated, options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(materialized.entities.size() > 1);
            const auto* firstBranch =
                dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
            REQUIRE(firstBranch);
            const RS_SplineData firstBranchCache = firstBranch->getData();
            REQUIRE(firstBranch->validate());

            for (const auto& format : formats) {
#ifndef DWGSUPPORT
                if (format.dwg)
                    continue;
#endif
                xd::Definition metadata;
                metadata.source = definition;
                xd::Options encoding;
                if (format.dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                } else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport(
                    {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                    metadata, encoding);
                REQUIRE(tags);
                DRW_Spline cache = f::raw(1, *tags);
                cache.controllist.clear();
                for (const auto& point : firstBranchCache.controlPoints)
                    cache.controllist.push_back(
                        std::make_shared<DRW_Coord>(point.x, point.y, 0));
                cache.knotslist = firstBranchCache.knotslist;
                cache.weightlist = firstBranchCache.weights;
                cache.degree = firstBranchCache.degree;
                cache.flags = 8;
                cache.m_scenario = 1;
                cache.ncontrol = cache.controllist.size();
                cache.nknots = cache.knotslist.size();
                cache.nfit = 0;

                const auto input = directory.file(std::to_string(sourceIndex) + "-" +
                                                  std::to_string(signedDistance) + "-" +
                                                  format.suffix);
#ifdef DWGSUPPORT
                if (format.dwg)
                    f::dwgFile(input, cache, format.version);
                else
                    f::binaryDxf(input, cache, format.version);
#else
                f::binaryDxf(input, cache, format.version);
#endif
                const auto outcome = stagedImport(input, format.lane);
                REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(outcome.graphic);
                CHECK(outcome.admitted == 0);
                CHECK(outcome.downgraded == 1);
                auto* fallback = dynamic_cast<RS_Spline*>(f::sole(*outcome.graphic));
                REQUIRE(fallback);
                CHECK(dynamic_cast<const LC_OffsetCurve*>(fallback) == nullptr);
                CHECK(RS_Spline::geometryFingerprint(fallback->getData()) ==
                      RS_Spline::geometryFingerprint(firstBranchCache));
                const auto parsed =
                    xd::parseAndStrip(fallback->getDrwExtData(), encoding);
                REQUIRE(parsed.status == xd::Status::Schema2);
                REQUIRE(parsed.definition);
                REQUIRE(parsed.definition->source);
                const auto expected = values::encodeSourceDefinition(definition);
                const auto received =
                    values::encodeSourceDefinition(*parsed.definition->source);
                REQUIRE(expected);
                REQUIRE(received);
                CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
            }
        }
    }
}

TEST_CASE("parabola curvature neighborhood admits only exact single-cache imports",
          "[lc-offsetcurve][import-session][typed-source][parabola][curvature]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-parabola-curvature-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;
    const std::array<LC_OffsetSourceGeometry, 6> sources{
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{3, 4}, RS_Vector{-7, 9}, RS_Vector{3, 14}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{.005, .01}, RS_Vector{.01, 0}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5000, 10000}, RS_Vector{10000, 0}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5e12, 1e13}, RS_Vector{1e13, 0}}}}
    };
    const std::array<double, 6> sourceScales{1.0, 1.0, 1.0, 1e-3, 1e3, 1e12};

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    std::size_t promotedCases = 0;
    std::size_t downgradedCases = 0;
    std::size_t parabolaNativeWriterCases = 0;
    LC_OffsetWorkerClient worker;
    qint64 nextRequestId = 1;
    const auto runWorker = [&](req::Request request) {
        std::optional<LC_OffsetWorkerClient::Outcome> outcome;
        REQUIRE(worker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
            [&](LC_OffsetWorkerClient::Outcome completed) { outcome.emplace(std::move(completed)); }));
        QElapsedTimer elapsed;
        elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
        REQUIRE(outcome->completed);
        CHECK(outcome->completed->isJoined());
        CHECK(worker.healthyAndIdle());
        return std::move(outcome->completed);
    };

    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        bool sourcePromoted = false;
        bool sourceDowngraded = false;
        for (const double unitDistance : {-3.0, -2.5, -2.0, 2.0, 2.5, 3.0}) {
            const double signedDistance = unitDistance * sourceScales[sourceIndex];
            CAPTURE(sourceIndex, unitDistance, signedDistance);
            const LC_OffsetSourceDefinition definition{
                sources[sourceIndex], signedDistance, 1e-4, false};
            const auto completion = runWorker({
                {nextRequestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
            const auto& reply = completion->reply();
            REQUIRE(reply.failure == result::Failure::None);
            REQUIRE(reply.operation == 7);
            REQUIRE(std::holds_alternative<result::Native>(reply.result));
            const auto& generated = std::get<result::Native>(reply.result);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            const auto* expectedCache = std::get_if<RS_SplineData>(&generated.ordinary.front());
            REQUIRE(expectedCache);
            RS_Spline expectedSpline{nullptr, *expectedCache};
            REQUIRE(expectedSpline.validate());
            const bool shouldPromote = generated.ordinary.size() == 1;
            sourcePromoted |= shouldPromote;
            sourceDowngraded |= !shouldPromote;
            if (shouldPromote) ++promotedCases;
            else ++downgradedCases;

            for (const auto& format : formats) {
#ifndef DWGSUPPORT
                if (format.dwg) continue;
#endif
                xd::Definition metadata;
                metadata.source = definition;
                xd::Options encoding;
                if (format.dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                } else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport(
                    {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                    metadata, encoding);
                REQUIRE(tags);
                DRW_Spline cache = f::raw(1, *tags);
                cache.controllist.clear();
                for (const auto& point : expectedCache->controlPoints)
                    cache.controllist.push_back(
                        std::make_shared<DRW_Coord>(point.x, point.y, 0));
                cache.knotslist = expectedCache->knotslist;
                cache.weightlist = expectedCache->weights;
                cache.degree = expectedCache->degree;
                cache.flags = 8;
                cache.m_scenario = 1;
                cache.ncontrol = cache.controllist.size();
                cache.nknots = cache.knotslist.size();
                cache.nfit = 0;

                const auto input = directory.file(
                    std::to_string(sourceIndex) + "-" + std::to_string(signedDistance) +
                    "-" + format.suffix);
#ifdef DWGSUPPORT
                if (format.dwg) f::dwgFile(input, cache, format.version);
                else f::binaryDxf(input, cache, format.version);
#else
                f::binaryDxf(input, cache, format.version);
#endif
                const auto outcome = stagedImport(input, format.lane);
                REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(outcome.graphic);
                CHECK(outcome.admitted == (shouldPromote ? 1u : 0u));
                CHECK(outcome.downgraded == (shouldPromote ? 0u : 1u));
                const auto* imported = f::sole(*outcome.graphic);
                REQUIRE(imported);
                const auto* nativeOffset = dynamic_cast<const LC_OffsetCurve*>(imported);
                CHECK((nativeOffset != nullptr) == shouldPromote);
                const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                REQUIRE(importedSpline);
                CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) ==
                      RS_Spline::geometryFingerprint(*expectedCache));
                const auto expectedSource = values::encodeSourceDefinition(definition);
                REQUIRE(expectedSource);
                if (shouldPromote) {
                    REQUIRE(nativeOffset);
                    REQUIRE(nativeOffset->sourceDefinition());
                    const auto importedSource = values::encodeSourceDefinition(
                        *nativeOffset->sourceDefinition());
                    REQUIRE(importedSource);
                    CHECK(QCborValue(*expectedSource).toCbor() ==
                          QCborValue(*importedSource).toCbor());
                } else {
                    const auto parsed = xd::parseAndStrip(
                        imported->getDrwExtData(), encoding);
                    REQUIRE(parsed.status == xd::Status::Schema2);
                    REQUIRE(parsed.definition);
                    REQUIRE(parsed.definition->source);
                    const auto importedSource = values::encodeSourceDefinition(
                        *parsed.definition->source);
                    REQUIRE(importedSource);
                    CHECK(QCborValue(*expectedSource).toCbor() ==
                          QCborValue(*importedSource).toCbor());
                }

                if (shouldPromote) {
                    const auto nativeOutput = directory.file(
                        std::to_string(sourceIndex) + "-" +
                        std::to_string(signedDistance) + "-native-parabola-" +
                        format.suffix);
                    REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                                     ::format(format.lane)));
                    const auto nativeRoundTrip = stagedImport(nativeOutput, format.lane);
                    INFO("native parabola writer round-trip " << format.suffix);
                    REQUIRE(nativeRoundTrip.status ==
                            LC_OffsetImportSession::Status::Complete);
                    REQUIRE(nativeRoundTrip.graphic);
                    CHECK(nativeRoundTrip.admitted == 1);
                    CHECK(nativeRoundTrip.downgraded == 0);
                    const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
                        f::sole(*nativeRoundTrip.graphic));
                    REQUIRE(roundTripped);
                    REQUIRE(roundTripped->sourceDefinition());
                    const auto roundTripSource = values::encodeSourceDefinition(
                        *roundTripped->sourceDefinition());
                    REQUIRE(roundTripSource);
                    CHECK(QCborValue(*expectedSource).toCbor() ==
                          QCborValue(*roundTripSource).toCbor());
                    CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
                          RS_Spline::geometryFingerprint(*expectedCache));
                    ++parabolaNativeWriterCases;
                }
            }
        }
        CHECK(sourcePromoted);
        CHECK(sourceDowngraded);
    }
    CHECK(promotedCases > 0);
    CHECK(downgradedCases > 0);
#ifdef DWGSUPPORT
    CHECK(parabolaNativeWriterCases > formats.size());
#else
    CHECK(parabolaNativeWriterCases > formats.size() - 2);
#endif
}

TEST_CASE("closed mixed-bulge polyline promotes only its representable side across file lanes",
          "[lc-offsetcurve][import-session][typed-source][polyline][cache-promotion][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-mixed-bulge-polyline-promotion");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_Polyline sourcePolyline;
    sourcePolyline.addVertex({0, 0}, 0.2);
    sourcePolyline.addVertex({8, 0}, -0.2);
    sourcePolyline.addVertex({8, 6});
    sourcePolyline.addVertex({0, 6});
    sourcePolyline.setClosed(true);
    sourcePolyline.endPolyline();
    const auto source = LC_OffsetSourceGeometry::capture(sourcePolyline);
    REQUIRE(source);

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{
        {{Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
         {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
         {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
         {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
         {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    for (const double signedDistance : {-.25, .25}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4,
                                                   false};
        auto sourceEntity = definition.source.makeEntity();
        REQUIRE(sourceEntity);
        const double magnitude = std::abs(signedDistance);
        const auto options = LC_OffsetWorkerTolerance::directOptions(
            *sourceEntity, magnitude, definition.relativeTolerance).value();
        const auto generated = LC_CurveOffset::buildDirectBranches(
            *sourceEntity,
            LC_CurveOffset::makeSideRequest(signedDistance < 0
                                                ? LC_CurveOffsetSide::Right
                                                : LC_CurveOffsetSide::Left,
                                            magnitude),
            options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *sourceEntity, generated, options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        if (signedDistance < 0)
            REQUIRE(materialized.entities.size() == 1);
        else
            REQUIRE(materialized.entities.size() > 1);

        const auto* cacheEntity =
            dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
        REQUIRE(cacheEntity);
        REQUIRE(cacheEntity->validate());
        const RS_SplineData expectedCache = cacheEntity->getData();

        for (const auto& format : formats) {
#ifndef DWGSUPPORT
            if (format.dwg)
                continue;
#endif
            xd::Definition metadata;
            metadata.source = definition;
            xd::Options encoding;
            if (format.dwg) {
                encoding.eed = true;
                encoding.textEncoding = xd::TextEncoding::Utf16;
            } else {
                encoding.asciiDxf = false;
            }
            const auto tags = xd::forExport(
                {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                metadata, encoding);
            REQUIRE(tags);
            DRW_Spline cache = f::raw(1, *tags);
            cache.controllist.clear();
            for (const auto& point : expectedCache.controlPoints)
                cache.controllist.push_back(
                    std::make_shared<DRW_Coord>(point.x, point.y, 0));
            cache.knotslist = expectedCache.knotslist;
            cache.weightlist = expectedCache.weights;
            cache.degree = expectedCache.degree;
            cache.flags = 8;
            cache.m_scenario = 1;
            cache.ncontrol = cache.controllist.size();
            cache.nknots = cache.knotslist.size();
            cache.nfit = 0;

            const auto input = directory.file(
                std::string(signedDistance < 0 ? "right-" : "left-") + format.suffix);
#ifdef DWGSUPPORT
            if (format.dwg)
                f::dwgFile(input, cache, format.version);
            else
                f::binaryDxf(input, cache, format.version);
#else
            f::binaryDxf(input, cache, format.version);
#endif
            const auto outcome = stagedImport(input, format.lane);
            INFO(format.suffix << " " << signedDistance);
            REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(outcome.graphic);
            if (signedDistance < 0) {
                CHECK(outcome.admitted == 1);
                CHECK(outcome.downgraded == 0);
                const auto* imported = dynamic_cast<const LC_OffsetCurve*>(
                    f::sole(*outcome.graphic));
                REQUIRE(imported);
                REQUIRE(imported->sourceDefinition());
                const auto expectedSource = values::encodeSourceDefinition(definition);
                const auto actualSource = values::encodeSourceDefinition(
                    *imported->sourceDefinition());
                REQUIRE(expectedSource);
                REQUIRE(actualSource);
                CHECK(QCborValue(*expectedSource).toCbor() ==
                      QCborValue(*actualSource).toCbor());
                CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
                      RS_Spline::geometryFingerprint(expectedCache));
            } else {
                CHECK(outcome.admitted == 0);
                CHECK(outcome.downgraded == 1);
                const auto* fallback = f::sole(*outcome.graphic);
                REQUIRE(fallback);
                CHECK(dynamic_cast<const LC_OffsetCurve*>(fallback) == nullptr);
                const auto preserved = xd::parseAndStrip(
                    fallback->getDrwExtData(), encoding);
                CHECK(preserved.status == xd::Status::Schema2);
                REQUIRE(preserved.definition);
                REQUIRE(preserved.definition->source);
                const auto expectedSource = values::encodeSourceDefinition(definition);
                const auto preservedSource = values::encodeSourceDefinition(
                    *preserved.definition->source);
                REQUIRE(expectedSource);
                REQUIRE(preservedSource);
                CHECK(QCborValue(*expectedSource).toCbor() ==
                      QCborValue(*preservedSource).toCbor());
            }
        }
    }
}

TEST_CASE("closed rounded-polyline erosion cache survives DXF and DWG promotion lanes",
          "[lc-offsetcurve][import-session][typed-source][polyline][rounded][cache-promotion][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-rounded-polyline-erosion-promotion");
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_Polyline sourcePolyline;
    const double quarterArcBulge = std::tan(std::acos(-1.0) / 8.0);
    sourcePolyline.addVertex({1, 0});
    sourcePolyline.addVertex({9, 0}, quarterArcBulge);
    sourcePolyline.addVertex({10, 1});
    sourcePolyline.addVertex({10, 9}, quarterArcBulge);
    sourcePolyline.addVertex({9, 10});
    sourcePolyline.addVertex({1, 10}, quarterArcBulge);
    sourcePolyline.addVertex({0, 9});
    sourcePolyline.addVertex({0, 1}, quarterArcBulge);
    sourcePolyline.setClosed(true);
    sourcePolyline.endPolyline();
    const auto source = LC_OffsetSourceGeometry::capture(sourcePolyline);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());
    const LC_OffsetSourceDefinition definition{*source, 0.25, 1e-4, false};

    LC_OffsetWorkerClient worker;
    req::Request generationRequest;
    generationRequest.token = {1, 1, 1, 1};
    generationRequest.operation = req::GenerateSource{definition, {}};
    std::optional<LC_OffsetWorkerClient::Outcome> generationOutcome;
    REQUIRE(worker.submit(generationRequest, LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetWorkerClient::Outcome completed) {
            generationOutcome.emplace(std::move(completed));
        }));
    QElapsedTimer generationTimer;
    generationTimer.start();
    while (!generationOutcome) {
        REQUIRE(generationTimer.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE(generationOutcome->status == LC_OffsetWorkerClient::Status::Completed);
    REQUIRE(generationOutcome->completed);
    REQUIRE(generationOutcome->completed->isJoined());
    const auto generation = std::move(generationOutcome->completed);
    REQUIRE(generation);
    const auto& generatedReply = generation->reply();
    REQUIRE(generatedReply.operation == 7);
    REQUIRE(std::holds_alternative<result::Native>(generatedReply.result));
    const auto& generated = std::get<result::Native>(generatedReply.result);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
    auto sourceEntity = source->makeEntity();
    REQUIRE(sourceEntity);
    const auto nativeCache = generation->nativeSource(*sourceEntity);
    REQUIRE(nativeCache);
    const RS_SplineData expectedCache = nativeCache->getData();
    RS_Spline checked{nullptr, expectedCache};
    REQUIRE(checked.validate());

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        xd::Definition metadata;
        metadata.source = definition;
        xd::Options encoding;
        if (format.dwg) {
            encoding.eed = true;
            encoding.textEncoding = xd::TextEncoding::Utf16;
        } else {
            encoding.asciiDxf = false;
        }
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            metadata, encoding);
        REQUIRE(tags);
        DRW_Spline cache = f::raw(1, *tags);
        cache.controllist.clear();
        for (const auto& point : expectedCache.controlPoints)
            cache.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
        cache.knotslist = expectedCache.knotslist;
        cache.weightlist = expectedCache.weights;
        cache.degree = expectedCache.degree;
        cache.flags = 8;
        cache.m_scenario = 1;
        cache.ncontrol = cache.controllist.size();
        cache.nknots = cache.knotslist.size();
        cache.nfit = 0;

        const auto input = directory.file(format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg)
            f::dwgFile(input, cache, format.version);
        else
            f::binaryDxf(input, cache, format.version);
#else
        f::binaryDxf(input, cache, format.version);
#endif
        const auto outcome = stagedImport(input, format.lane);
        INFO(format.suffix);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        const auto* imported = dynamic_cast<const LC_OffsetCurve*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expectedSource = values::encodeSourceDefinition(definition);
        const auto actualSource = values::encodeSourceDefinition(*imported->sourceDefinition());
        REQUIRE(expectedSource);
        REQUIRE(actualSource);
        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*actualSource).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
    }
}

TEST_CASE("open mixed-bulge polyline promotes complete worker caches across file lanes",
          "[lc-offsetcurve][import-session][typed-source][polyline][cache-promotion][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-open-mixed-bulge-polyline-promotion");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_Polyline sourcePolyline;
    sourcePolyline.addVertex({0, 0}, .2);
    sourcePolyline.addVertex({8, 0});
    sourcePolyline.addVertex({8, 6});
    sourcePolyline.endPolyline();
    const auto source = LC_OffsetSourceGeometry::capture(sourcePolyline);
    REQUIRE(source);
    REQUIRE(source->kind() == LC_OffsetSourceGeometry::Kind::Polyline);

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    LC_OffsetWorkerClient generationWorker;
    qint64 nextRequestId = 1;
    std::size_t multiBranchPromotions = 0;
    for (const double signedDistance : {-.25, .25}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        auto sourceEntity = definition.source.makeEntity();
        REQUIRE(sourceEntity);
        const double magnitude = std::abs(signedDistance);
        const auto options = LC_OffsetWorkerTolerance::directOptions(
            *sourceEntity, magnitude, definition.relativeTolerance).value();
        const auto side = signedDistance < 0 ? LC_CurveOffsetSide::Right
                                             : LC_CurveOffsetSide::Left;
        const auto generated = LC_CurveOffset::buildDirectBranches(
            *sourceEntity, LC_CurveOffset::makeSideRequest(side, magnitude), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *sourceEntity, generated, options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(materialized.entities.empty());

        std::vector<LC_OffsetWorkerRequest::Cutter> branches;
        for (const auto& entity : materialized.entities) {
            if (const auto* spline = dynamic_cast<const RS_Spline*>(entity.get())) {
                branches.emplace_back(spline->getData());
            } else if (const auto* segment = dynamic_cast<const RS_Line*>(entity.get())) {
                branches.emplace_back(LC_OffsetWorkerRequest::Segment{
                    segment->getStartpoint(), segment->getEndpoint()});
            } else {
                FAIL("unexpected materialized offset branch type " << entity->rtti());
            }
        }
        REQUIRE_FALSE(branches.empty());

        LC_OffsetWorkerRequest::Request request;
        request.token = {nextRequestId++, 1, 1, 1};
        request.operation = LC_OffsetWorkerRequest::GenerateSource{definition, {}};
        std::optional<LC_OffsetWorkerClient::Outcome> generatedOutcome;
        REQUIRE(generationWorker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
            [&](LC_OffsetWorkerClient::Outcome outcome) {
                generatedOutcome.emplace(std::move(outcome));
            }));
        QElapsedTimer elapsed;
        elapsed.start();
        while (!generatedOutcome) {
            REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(generatedOutcome->status == LC_OffsetWorkerClient::Status::Completed);
        REQUIRE(generatedOutcome->completed);
        REQUIRE(generatedOutcome->completed->isJoined());
        const auto& workerReply = generatedOutcome->completed->reply();
        REQUIRE(workerReply.operation == 7);
        REQUIRE(std::holds_alternative<LC_OffsetWorkerResult::Native>(workerReply.result));
        const auto& workerGenerated = std::get<LC_OffsetWorkerResult::Native>(workerReply.result);
        REQUIRE(workerGenerated.ordinaryStatus ==
                LC_OffsetWorkerResult::OrdinaryStatus::Complete);
        auto workerNative = generatedOutcome->completed->nativeSource(*sourceEntity);

        RS_SplineData expectedCache;
        const bool cacheRepresentable = static_cast<bool>(workerNative);
        if (workerNative) {
            expectedCache = workerNative->getData();
            if (workerGenerated.ordinary.size() > 1) ++multiBranchPromotions;
        } else {
            REQUIRE(LC_OffsetWorkerSourceCache::combine({branches.front()}, expectedCache));
        }
        RS_Spline cacheCheck{nullptr, expectedCache};
        REQUIRE(cacheCheck.validate());

        for (const auto& format : formats) {
#ifndef DWGSUPPORT
            if (format.dwg) continue;
#endif
            CAPTURE(format.suffix);
            xd::Definition metadata;
            metadata.source = definition;
            xd::Options encoding;
            if (format.dwg) {
                encoding.eed = true;
                encoding.textEncoding = xd::TextEncoding::Utf16;
            } else {
                encoding.asciiDxf = false;
            }
            const auto tags = xd::forExport(
                {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, metadata,
                encoding);
            REQUIRE(tags);
            DRW_Spline carrier = f::raw(1, *tags);
            carrier.controllist.clear();
            for (const auto& point : expectedCache.controlPoints)
                carrier.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
            carrier.knotslist = expectedCache.knotslist;
            carrier.weightlist = expectedCache.weights;
            carrier.degree = expectedCache.degree;
            carrier.flags = 8;
            carrier.m_scenario = 1;
            carrier.ncontrol = carrier.controllist.size();
            carrier.nknots = carrier.knotslist.size();
            carrier.nfit = 0;

            const auto path = directory.file(
                std::string(signedDistance < 0 ? "right-" : "left-") + format.suffix);
#ifdef DWGSUPPORT
            if (format.dwg) f::dwgFile(path, carrier, format.version);
            else f::binaryDxf(path, carrier, format.version);
#else
            f::binaryDxf(path, carrier, format.version);
#endif
            const auto outcome = stagedImport(path, format.lane);
            INFO(format.suffix << " " << signedDistance);
            REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(outcome.graphic);
            CAPTURE(branches.size(), workerGenerated.ordinary.size(), cacheRepresentable);
            for (const auto& diagnostic : outcome.diagnostics)
                INFO("import diagnostic kind=" << static_cast<int>(diagnostic.kind)
                     << " reason=" << diagnostic.reason << " detail=" << diagnostic.detail);
            if (cacheRepresentable) {
                CHECK(outcome.admitted == 1);
                CHECK(outcome.downgraded == 0);
                const auto* imported = dynamic_cast<const LC_OffsetCurve*>(
                    f::sole(*outcome.graphic));
                REQUIRE(imported);
                REQUIRE(imported->sourceDefinition());
                const auto expectedSource = values::encodeSourceDefinition(definition);
                const auto actualSource = values::encodeSourceDefinition(
                    *imported->sourceDefinition());
                REQUIRE(expectedSource);
                REQUIRE(actualSource);
                CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*actualSource).toCbor());

                const std::string roundTripName = std::string("native-") +
                    (signedDistance < 0 ? "right-" : "left-") + format.suffix;
                const auto nativeExport = directory.file(roundTripName);
                REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeExport,
                                                 ::format(format.lane)));
                const auto nativeRoundTrip = stagedImport(nativeExport, format.lane);
                INFO("native export round-trip " << roundTripName);
                CAPTURE(nativeRoundTrip.diagnostics.size(),
                        nativeRoundTrip.suppressedDiagnostics);
                const int diagnosticKind = nativeRoundTrip.diagnostics.empty()
                    ? -1 : static_cast<int>(nativeRoundTrip.diagnostics.front().kind);
                const int diagnosticReason = nativeRoundTrip.diagnostics.empty()
                    ? -1 : nativeRoundTrip.diagnostics.front().reason;
                const int diagnosticDetail = nativeRoundTrip.diagnostics.empty()
                    ? -1 : nativeRoundTrip.diagnostics.front().detail;
                CAPTURE(diagnosticKind, diagnosticReason, diagnosticDetail);
                REQUIRE(nativeRoundTrip.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(nativeRoundTrip.graphic);
                CHECK(nativeRoundTrip.admitted == 1);
                CHECK(nativeRoundTrip.downgraded == 0);
                const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
                    f::sole(*nativeRoundTrip.graphic));
                REQUIRE(roundTripped);
                REQUIRE(roundTripped->sourceDefinition());
                const auto roundTripSource = values::encodeSourceDefinition(
                    *roundTripped->sourceDefinition());
                REQUIRE(roundTripSource);
                CHECK(QCborValue(*expectedSource).toCbor() ==
                      QCborValue(*roundTripSource).toCbor());
                CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
                      RS_Spline::geometryFingerprint(expectedCache));
            } else {
                CHECK(outcome.admitted == 0);
                CHECK(outcome.downgraded == 1);
                const auto* fallback = f::sole(*outcome.graphic);
                REQUIRE(fallback);
                CHECK(dynamic_cast<const LC_OffsetCurve*>(fallback) == nullptr);
                const auto preserved = xd::parseAndStrip(fallback->getDrwExtData(), encoding);
                CHECK(preserved.status == xd::Status::Schema2);
                REQUIRE(preserved.definition);
                REQUIRE(preserved.definition->source);
                const auto expectedSource = values::encodeSourceDefinition(definition);
                const auto preservedSource = values::encodeSourceDefinition(
                    *preserved.definition->source);
                REQUIRE(expectedSource);
                REQUIRE(preservedSource);
                CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*preservedSource).toCbor());
            }
        }
    }
    CHECK(multiBranchPromotions > 0);
}

TEST_CASE("mixed-bulge RegionBoundary worker branches round-trip as ordinary splines",
          "[lc-offsetcurve][worker-client][polyline][mixed-bulge][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-mixed-bulge-region-ordinary-roundtrip");
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    struct Case {
        double bulge;
        bool translated;
        double signedDistance;
        std::size_t branchCount;
        bool highOrigin;
    };
    const std::array<Case, 6> cases{{
        {0.5, false, -0.5, 1, false},
        {0.5, true, 0.5, 2, false},
        {-0.5, false, 0.5, 2, false},
        {-0.5, false, -0.5, 1, false},
        {0.0, false, 1000.0, 2, true},
        {0.0, false, -1000.0, 1, true}}};

    LC_OffsetWorkerClient worker;
    qint64 requestId = 1;
    for (const Case& test : cases) {
        CAPTURE(test.bulge, test.translated, test.signedDistance, test.highOrigin);
        RS_Polyline polyline;
        if (test.highOrigin) {
            const double cosine = std::cos(0.63);
            const double sine = std::sin(0.63);
            const std::array<RS_Vector, 4> vertices{{
                {-20, -10}, {-20, 10}, {20, -10}, {20, 10}}};
            for (const auto& point : vertices) {
                const double x = point.x * 1000.0;
                const double y = point.y * 1000.0;
                polyline.addVertex({1e9 + cosine * x - sine * y,
                                    -2e9 + sine * x + cosine * y});
            }
        } else {
            polyline.addVertex({20, 10});
            polyline.addVertex({20, -10}, test.bulge);
            polyline.addVertex({-20, 10});
            polyline.addVertex({-20, -10});
        }
        polyline.setClosed(true);
        polyline.endPolyline();
        if (test.translated) {
            polyline.rotate({0, 0}, M_PI / 7.0);
            polyline.move({123.25, -2000000.5});
        }
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(polyline);
        REQUIRE(source);
        const LC_OffsetSourceDefinition definition{
            *source, test.signedDistance, 1e-4, false};
        const auto entity = definition.source.makeGenerationEntity();
        REQUIRE(entity);

        std::optional<LC_OffsetWorkerClient::Outcome> completion;
        REQUIRE(worker.submit({{requestId++, 1, 1, 1},
                               req::GenerateSource{definition, {}}},
                              LC_OffsetWorkerClient::Mode::Commit,
                              [&](LC_OffsetWorkerClient::Outcome outcome) {
                                  completion.emplace(std::move(outcome));
                              }));
        QElapsedTimer elapsed;
        elapsed.start();
        while (!completion &&
               elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(completion);
        REQUIRE(completion->status == LC_OffsetWorkerClient::Status::Completed);
        REQUIRE(completion->completed);
        REQUIRE(completion->completed->isJoined());
        const auto& reply = completion->completed->reply();
        REQUIRE(reply.failure == result::Failure::None);
        REQUIRE(reply.operation == 7);
        REQUIRE(std::holds_alternative<result::Native>(reply.result));
        const auto& generated = std::get<result::Native>(reply.result);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == test.branchCount);
        CHECK_FALSE(generated.curve);
        CHECK_FALSE(completion->completed->nativeSource(*entity));

        RS_Graphic drawing;
        drawing.initForNewDocument();
        drawing.onLoadingCompleted();
        std::vector<std::uint64_t> expectedGeometry;
        for (const auto& branch : generated.ordinary) {
            const auto* splineData = std::get_if<RS_SplineData>(&branch);
            REQUIRE(splineData);
            auto* spline = new RS_Spline(nullptr, *splineData);
            REQUIRE(spline->validate());
            expectedGeometry.push_back(RS_Spline::geometryFingerprint(*splineData));
            spline->setLayer(drawing.getActiveLayer());
            drawing.addEntity(spline);
        }

        for (const Format& fileFormat : formats) {
#ifndef DWGSUPPORT
            if (fileFormat.dwg) continue;
#endif
            CAPTURE(fileFormat.suffix);
            const auto firstSave = directory.file(
                std::string(test.highOrigin ? "high-origin-" :
                            test.translated ? "translated-" : "identity-") +
                (test.highOrigin ? (test.signedDistance > 0 ? "grow-" : "shrink-") :
                 test.bulge > 0.0 ? "positive-" : "negative-") +
                fileFormat.suffix);
            REQUIRE(lc::test::exportDrawing(drawing, firstSave, format(fileFormat.lane)));

            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, firstSave, format(fileFormat.lane)));
            std::vector<std::uint64_t> reopenedGeometry;
            for (const RS_Entity* imported : reopened) {
                CHECK(imported->rtti() == RS2::EntitySpline);
                CHECK(dynamic_cast<const LC_OffsetCurve*>(imported) == nullptr);
                const auto* spline = dynamic_cast<const RS_Spline*>(imported);
                REQUIRE(spline);
                REQUIRE(spline->validate());
                reopenedGeometry.push_back(
                    RS_Spline::geometryFingerprint(spline->getData()));
            }
            CHECK(reopenedGeometry == expectedGeometry);

            const auto secondSave = directory.file(
                std::string(test.highOrigin ? "high-origin-second-" :
                            test.translated ? "translated-second-" : "identity-second-") +
                (test.highOrigin ? (test.signedDistance > 0 ? "grow-" : "shrink-") :
                 test.bulge > 0.0 ? "positive-" : "negative-") +
                fileFormat.suffix);
            REQUIRE(lc::test::exportDrawing(reopened, secondSave,
                                             format(fileFormat.lane)));
            RS_Graphic secondReopen;
            REQUIRE(lc::test::importDrawing(secondReopen, secondSave,
                                             format(fileFormat.lane)));
            std::vector<std::uint64_t> secondGeometry;
            for (const RS_Entity* imported : secondReopen) {
                CHECK(imported->rtti() == RS2::EntitySpline);
                CHECK(dynamic_cast<const LC_OffsetCurve*>(imported) == nullptr);
                const auto* spline = dynamic_cast<const RS_Spline*>(imported);
                REQUIRE(spline);
                REQUIRE(spline->validate());
                secondGeometry.push_back(
                    RS_Spline::geometryFingerprint(spline->getData()));
            }
            CHECK(secondGeometry == expectedGeometry);
        }
    }
}

TEST_CASE("control-point spline-points source promotes through DXF and DWG import",
          "[lc-offsetcurve][import-session][typed-source][control-points][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-control-points-source-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    LC_SplinePointsData controlPoints{false, false};
    controlPoints.useControlPoints = true;
    controlPoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const double signedDistance : {-.4, -.1, .1, .4}) {
      CAPTURE(signedDistance);
      const LC_OffsetSourceDefinition definition{
          LC_OffsetSourceGeometry{controlPoints}, signedDistance, 1e-4, false};
      auto source = definition.source.makeEntity();
      REQUIRE(source);
      const double magnitude = std::abs(signedDistance);
      const auto options = LC_OffsetWorkerTolerance::directOptions(
          *source, magnitude, definition.relativeTolerance).value();
      const auto side = signedDistance < 0 ? LC_CurveOffsetSide::Right
                                           : LC_CurveOffsetSide::Left;
      const auto generated = LC_CurveOffset::buildDirectBranches(*source,
          LC_CurveOffset::makeSideRequest(side, magnitude), options,
          LC_CurveOffset::makeDirectSourceBudget());
      REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
      auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options,
          LC_CurveOffset::makeDirectSourceBudget());
      REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
      REQUIRE(materialized.entities.size() == 1);
      const auto* expectedSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
      REQUIRE(expectedSpline);
      const RS_SplineData expectedCache = expectedSpline->getData();
      REQUIRE(expectedSpline->validate());

      for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, formatSuffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (dwg) { encoding.eed = true; encoding.textEncoding = xd::TextEncoding::Utf16; }
        else encoding.asciiDxf = false;
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, carrier, encoding);
        REQUIRE(tags);
        DRW_Spline cache = f::raw(1, *tags);
        cache.controllist.clear();
        for (const auto& point : expectedCache.controlPoints)
            cache.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
        cache.knotslist = expectedCache.knotslist;
        cache.weightlist = expectedCache.weights;
        cache.degree = expectedCache.degree;
        cache.flags = 8;
        cache.m_scenario = 1;
        cache.ncontrol = cache.controllist.size();
        cache.nknots = cache.knotslist.size();
        cache.nfit = 0;

        const auto input = directory.file(std::string("control-points-") +
            (signedDistance < 0 ? "right-" : "left-") +
            std::to_string(magnitude) + "-" + formatSuffix);
#ifdef DWGSUPPORT
        if (dwg) f::dwgFile(input, cache, version);
        else f::binaryDxf(input, cache, version);
#else
        f::binaryDxf(input, cache, version);
#endif
        const auto outcome = stagedImport(input, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        const auto* imported = dynamic_cast<const LC_OffsetCurve*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expectedSource = values::encodeSourceDefinition(definition);
        const auto actualSource = values::encodeSourceDefinition(*imported->sourceDefinition());
        REQUIRE(expectedSource);
        REQUIRE(actualSource);
        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*actualSource).toCbor());
        const auto* received = std::get_if<LC_SplinePointsData>(
            &imported->sourceDefinition()->source.value);
        REQUIRE(received);
        CHECK(received->useControlPoints);
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));

        const auto nativeOutput = directory.file(std::string("native-control-points-") +
            (signedDistance < 0 ? "right-" : "left-") +
            std::to_string(magnitude) + "-" + formatSuffix);
        REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput, ::format(lane)));
        const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
        INFO("native writer round-trip " << formatSuffix << " " << signedDistance);
        REQUIRE(nativeRoundTrip.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(nativeRoundTrip.graphic);
        CHECK(nativeRoundTrip.admitted == 1);
        CHECK(nativeRoundTrip.downgraded == 0);
        const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
            f::sole(*nativeRoundTrip.graphic));
        REQUIRE(roundTripped);
        REQUIRE(roundTripped->sourceDefinition());
        const auto roundTripSource = values::encodeSourceDefinition(
            *roundTripped->sourceDefinition());
        REQUIRE(roundTripSource);
        CHECK(QCborValue(*expectedSource).toCbor() ==
              QCborValue(*roundTripSource).toCbor());
        CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
      }
    }
}

TEST_CASE("hyperbola curvature-neighborhood imports follow topology across scales",
          "[lc-offsetcurve][import-session][typed-source][hyperbola][curvature]["
          "scale]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-hyperbola-curvature-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    const std::array<LC_HyperbolaData, 12> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .05, -.4, .4, false},  LC_HyperbolaData{{0, 0}, {3, 0}, .05, .4, -.4, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .05, -.4, .4, true},   LC_HyperbolaData{{0, 0}, {3, 0}, .05, .4, -.4, true}};
    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{{Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
                                         {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
                                         {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
                                         {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
                                         {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    constexpr std::array<double, 4> scales{1e-3, 1.0, 1e3, 1e12};
    std::size_t promotedSettings = 0;
    std::size_t downgradedSettings = 0;
    std::array<std::size_t, scales.size()> promotedByScale{};
    std::array<std::size_t, scales.size()> downgradedByScale{};

    for (std::size_t scaleIndex = 0; scaleIndex < scales.size(); ++scaleIndex) {
        const double scale = scales[scaleIndex];
        CAPTURE(scale);
        for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
            const auto& base = variants[variantIndex];
            const LC_HyperbolaData data{{base.center.x * scale, base.center.y * scale, base.center.z},
                                        {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                        base.ratio,
                                        base.angle1,
                                        base.angle2,
                                        base.reversed};
            constexpr std::array<double, 6> normalizedDistances{-1.05, 1.05, -1.08, 1.08, -1.09, 1.09};
            constexpr std::array<double, 6> cuspBoundaryFractions{-0.5, 0.5, -1.0, 1.0, -1.5, 1.5};
            for (std::size_t distanceIndex = 0; distanceIndex < normalizedDistances.size(); ++distanceIndex) {
                const double normalizedDistance = normalizedDistances[distanceIndex];
                const double distanceFactor = base.ratio < 0.1
                    ? cuspBoundaryFractions[distanceIndex] * base.majorP.magnitude() * base.ratio * base.ratio
                    : normalizedDistance;
                const double signedDistance = distanceFactor * scale;
                CAPTURE(variantIndex, normalizedDistance, signedDistance);
                const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
                auto source = definition.source.makeEntity();
                REQUIRE(source);
                const double magnitude = std::abs(signedDistance);
                const auto options = LC_OffsetWorkerTolerance::directOptions(*source, magnitude, definition.relativeTolerance).value();
                const auto generated = LC_CurveOffset::buildDirectBranches(
                    *source,
                    LC_CurveOffset::makeSideRequest(signedDistance < 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, magnitude),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
                const auto materialized =
                    LC_CurveOffset::materializeBranches(*source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(materialized.entities.empty());
                const auto* firstBranch = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
                REQUIRE(firstBranch);
                REQUIRE(firstBranch->validate());
                const RS_SplineData firstBranchCache = firstBranch->getData();
                const bool shouldPromote = materialized.entities.size() == 1;
                if (shouldPromote) {
                    ++promotedSettings;
                    ++promotedByScale[scaleIndex];
                }
                else {
                    ++downgradedSettings;
                    ++downgradedByScale[scaleIndex];
                }

                for (const auto& format : formats) {
#ifndef DWGSUPPORT
                    if (format.dwg)
                        continue;
#endif
                    xd::Definition metadata;
                    metadata.source = definition;
                    xd::Options encoding;
                    if (format.dwg) {
                        encoding.eed = true;
                        encoding.textEncoding = xd::TextEncoding::Utf16;
                    }
                    else {
                        encoding.asciiDxf = false;
                    }
                    const auto tags = xd::forExport({std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, metadata, encoding);
                    REQUIRE(tags);
                    DRW_Spline cache = f::raw(1, *tags);
                    cache.controllist.clear();
                    for (const auto& point : firstBranchCache.controlPoints)
                        cache.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
                    cache.knotslist = firstBranchCache.knotslist;
                    cache.weightlist = firstBranchCache.weights;
                    cache.degree = firstBranchCache.degree;
                    cache.flags = 8;
                    cache.m_scenario = 1;
                    cache.ncontrol = cache.controllist.size();
                    cache.nknots = cache.knotslist.size();
                    cache.nfit = 0;

                    const auto input = directory.file(std::to_string(scaleIndex) + "-" + std::to_string(variantIndex) + "-" +
                                                      std::to_string(normalizedDistance) + "-" + format.suffix);
#ifdef DWGSUPPORT
                    if (format.dwg)
                        f::dwgFile(input, cache, format.version);
                    else
                        f::binaryDxf(input, cache, format.version);
#else
                    f::binaryDxf(input, cache, format.version);
#endif
                    const auto outcome = stagedImport(input, format.lane);
                    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                    REQUIRE(outcome.graphic);
                    CHECK(outcome.admitted == (shouldPromote ? 1u : 0u));
                    CHECK(outcome.downgraded == (shouldPromote ? 0u : 1u));
                    const auto* imported = f::sole(*outcome.graphic);
                    REQUIRE(imported);
                    const auto* nativeOffset = dynamic_cast<const LC_OffsetCurve*>(imported);
                    CHECK((nativeOffset != nullptr) == shouldPromote);
                    const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                    REQUIRE(importedSpline);
                    CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) == RS_Spline::geometryFingerprint(firstBranchCache));
                    const auto expectedSource = values::encodeSourceDefinition(definition);
                    REQUIRE(expectedSource);
                    if (shouldPromote) {
                        REQUIRE(nativeOffset);
                        REQUIRE(nativeOffset->sourceDefinition());
                        const auto receivedSource = values::encodeSourceDefinition(*nativeOffset->sourceDefinition());
                        REQUIRE(receivedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());

                        if (scaleIndex == 1 &&
                            (base.ratio < 0.1 || std::abs(normalizedDistance) == 1.05)) {
                            const auto nativeOutput = directory.file(
                                "native-" + std::to_string(scaleIndex) + "-" +
                                std::to_string(variantIndex) + "-" +
                                std::to_string(normalizedDistance) + "-" +
                                format.suffix);
                            REQUIRE(lc::test::exportDrawing(
                                *outcome.graphic, nativeOutput,
                                ::format(format.lane)));
                            const auto nativeRoundTrip = stagedImport(
                                nativeOutput, format.lane);
                            INFO("native hyperbola matrix writer round-trip "
                                 << variantIndex << " " << normalizedDistance
                                 << " " << format.suffix);
                            REQUIRE(nativeRoundTrip.status ==
                                    LC_OffsetImportSession::Status::Complete);
                            REQUIRE(nativeRoundTrip.graphic);
                            CHECK(nativeRoundTrip.admitted == 1);
                            CHECK(nativeRoundTrip.downgraded == 0);
                            const auto* roundTripped =
                                dynamic_cast<const LC_OffsetCurve*>(
                                    f::sole(*nativeRoundTrip.graphic));
                            REQUIRE(roundTripped);
                            REQUIRE(roundTripped->sourceDefinition());
                            const auto roundTripSource =
                                values::encodeSourceDefinition(
                                    *roundTripped->sourceDefinition());
                            REQUIRE(roundTripSource);
                            CHECK(QCborValue(*expectedSource).toCbor() ==
                                  QCborValue(*roundTripSource).toCbor());
                            CHECK(RS_Spline::geometryFingerprint(
                                      roundTripped->getData()) ==
                                  RS_Spline::geometryFingerprint(
                                      firstBranchCache));
                        }
                    }
                    else {
                        const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                        REQUIRE(parsed.status == xd::Status::Schema2);
                        REQUIRE(parsed.definition);
                        REQUIRE(parsed.definition->source);
                        const auto receivedSource = values::encodeSourceDefinition(*parsed.definition->source);
                        REQUIRE(receivedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
                    }
                }
            }
        }
    }
    CHECK(promotedSettings > 0);
    CHECK(downgradedSettings > 0);
    for (std::size_t scaleIndex = 0; scaleIndex < scales.size(); ++scaleIndex) {
        CAPTURE(scales[scaleIndex]);
        CHECK(promotedByScale[scaleIndex] > 0);
        CHECK(downgradedByScale[scaleIndex] > 0);
    }
}
