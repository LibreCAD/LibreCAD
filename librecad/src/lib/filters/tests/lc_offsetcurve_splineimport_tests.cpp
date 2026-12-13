/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Spline offset sources and translated caches through DXF and DWG import and operation-8 validation.

#include "lc_offsetcurve_hostilefile_fixture.h"

TEST_CASE("unweighted spline source imports through operation-8 validation in DXF and DWG",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-unweighted-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_SplineData unweighted{1, false};
    unweighted.controlPoints = {{0, 0}, {1, 0}, {2, 0}};
    unweighted.knotslist = {0, 0, .5, 1, 1};
    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    const double signedDistance = side == LC_CurveOffsetSide::Left ? .5 : -.5;
    CAPTURE(static_cast<int>(side), signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{unweighted}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, std::abs(signedDistance), definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(*source,
        LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* line = dynamic_cast<const RS_Line*>(materialized.entities.front().get());
    const auto* spline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE((line || spline));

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
    for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (dwg) { encoding.eed = true; encoding.textEncoding = xd::TextEncoding::Utf16; }
        else encoding.asciiDxf = false;
        const auto tags = xd::forExport({std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            carrier, encoding);
        REQUIRE(tags);
        DRW_Spline cache = f::raw(1, *tags);
        cache.controllist.clear();
        RS_SplineData expectedCache;
        if (line) {
            expectedCache.degree = 1;
            expectedCache.controlPoints = {line->getStartpoint(), line->getEndpoint()};
            expectedCache.knotslist = {0, 0, 1, 1};
            expectedCache.weights = {1, 1};
            cache.controllist.push_back(std::make_shared<DRW_Coord>(line->getStartpoint().x,
                line->getStartpoint().y, 0));
            cache.controllist.push_back(std::make_shared<DRW_Coord>(line->getEndpoint().x,
                line->getEndpoint().y, 0));
            cache.knotslist = {0, 0, 1, 1};
            cache.weightlist = {1, 1};
            cache.degree = 1;
        } else {
            const auto& data = spline->getData();
            REQUIRE((data.degree == 1 || data.degree == 3));
            expectedCache = data;
            for (const auto& point : data.controlPoints)
                cache.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
            cache.knotslist = data.knotslist;
            cache.weightlist = data.weights;
            cache.degree = data.degree;
        }
        cache.flags = 8;
        cache.m_scenario = 1;
        cache.ncontrol = cache.controllist.size();
        cache.nknots = cache.knotslist.size();
        cache.nfit = 0;

        const auto input = directory.file(std::string(side == LC_CurveOffsetSide::Left
            ? "unweighted-left-" : "unweighted-right-") + suffix);
#ifdef DWGSUPPORT
        if (dwg) f::dwgFile(input, cache, version);
        else f::binaryDxf(input, cache, version);
#else
        f::binaryDxf(input, cache, version);
#endif
        LC_OffsetImportSession session;
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        REQUIRE(session.start(QString::fromStdString(input.string()), format(lane),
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
        const auto expectedDefinition = values::encodeSourceDefinition(definition);
        const auto importedDefinition = values::encodeSourceDefinition(
            *imported->sourceDefinition());
        REQUIRE(expectedDefinition);
        REQUIRE(importedDefinition);
        CHECK(QCborValue(*expectedDefinition).toCbor() ==
              QCborValue(*importedDefinition).toCbor());
        REQUIRE(std::holds_alternative<RS_SplineData>(imported->sourceDefinition()->source.value));
        CHECK(std::get<RS_SplineData>(imported->sourceDefinition()->source.value).weights.empty());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));

        const auto nativeOutput = directory.file(std::string("native-unweighted-") +
            (side == LC_CurveOffsetSide::Left ? "left-" : "right-") + suffix);
        REQUIRE(lc::test::exportDrawing(*outcome->graphic, nativeOutput, format(lane)));
        const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
        INFO("native unweighted-spline writer round-trip " << suffix);
        REQUIRE(nativeRoundTrip.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(nativeRoundTrip.graphic);
        CHECK(nativeRoundTrip.admitted == 1);
        CHECK(nativeRoundTrip.downgraded == 0);
        const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
            f::sole(*nativeRoundTrip.graphic));
        REQUIRE(roundTripped);
        REQUIRE(roundTripped->sourceDefinition());
        const auto roundTripDefinition = values::encodeSourceDefinition(
            *roundTripped->sourceDefinition());
        REQUIRE(roundTripDefinition);
        CHECK(QCborValue(*expectedDefinition).toCbor() ==
              QCborValue(*roundTripDefinition).toCbor());
        CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
    }
}

TEST_CASE("tangent-constrained spline sources promote through operation-8 validation across file lanes",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][tangents][rational][spline-points]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-rational-tangent-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14-dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000-dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000-dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018-dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018-dwg"}
    }};

    RS_SplineData splineData{3, false};
    splineData.controlPoints = {{0, 0}, {2, 3}, {6, 4}, {9, 0}};
    splineData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    splineData.weights = {1.0, 0.75, 0.8, 1.0};
    splineData.fitTangentsConstrained = true;
    splineData.fitTolerance = 1e-2;
    splineData.fitStartTangent = {2, 3};
    splineData.fitEndTangent = {3, -4};
    RS_Spline evaluator{nullptr, splineData};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(evaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        splineData.fitPoints.push_back(jet.point);
    }
    RS_Spline sourceSpline{nullptr, splineData};
    REQUIRE(sourceSpline.fitTangentsMatchCurve());

    const auto importVariant = [&](const LC_OffsetSourceGeometry& sourceGeometry,
                                   const std::string& variantName,
                                   const LC_CurveOffsetSide side) {
    const double signedDistance = side == LC_CurveOffsetSide::Left ? .05 : -.05;
    const LC_OffsetSourceDefinition definition{
        sourceGeometry, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, std::abs(signedDistance), definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(*source,
        LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* cacheSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    RS_SplineData cacheData;
    if (cacheSpline) {
        cacheData = cacheSpline->getData();
    } else if (const auto* cacheLine =
                   dynamic_cast<const RS_Line*>(materialized.entities.front().get())) {
        cacheData.degree = 1;
        cacheData.controlPoints = {cacheLine->getStartpoint(), cacheLine->getEndpoint()};
        cacheData.knotslist = {0.0, 0.0, 1.0, 1.0};
        cacheData.weights = {1.0, 1.0};
    } else {
        FAIL("offset cache entity must be a spline or an exact line");
    }

    for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (dwg) {
            encoding.eed = true;
            if (version == DRW::AC1015) {
                encoding.textEncoding = xd::TextEncoding::Legacy;
                encoding.legacyEncodedBytes = [](std::string_view text)
                    -> std::optional<std::size_t> { return text.size(); };
            } else {
                encoding.textEncoding = xd::TextEncoding::Utf16;
            }
        } else {
            encoding.asciiDxf = false;
        }
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            carrier, encoding);
        REQUIRE(tags);

        DRW_Spline cache = f::raw(1, *tags);
        cache.controllist.clear();
        for (const auto& point : cacheData.controlPoints)
            cache.controllist.push_back(
                std::make_shared<DRW_Coord>(point.x, point.y, 0));
        cache.knotslist = cacheData.knotslist;
        cache.weightlist = cacheData.weights;
        cache.degree = cacheData.degree;
        cache.flags = 8;
        cache.m_scenario = 1;
        cache.ncontrol = cache.controllist.size();
        cache.nknots = cache.knotslist.size();
        cache.nfit = 0;

        const auto input = directory.file(variantName +
            (side == LC_CurveOffsetSide::Left ? "-left-" : "-right-") + suffix +
            (dwg ? ".dwg" : ".dxf"));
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
        const auto expectedDefinition = values::encodeSourceDefinition(definition);
        const auto importedDefinition = values::encodeSourceDefinition(
            *imported->sourceDefinition());
        REQUIRE(expectedDefinition);
        REQUIRE(importedDefinition);
        CHECK(QCborValue(*expectedDefinition).toCbor() ==
              QCborValue(*importedDefinition).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(cacheData));
        const auto& importedGeometry = imported->sourceDefinition()->source;
        REQUIRE(importedGeometry.kind() == sourceGeometry.kind());
        if (const auto* expected = std::get_if<RS_SplineData>(&sourceGeometry.value)) {
            const auto* actual = std::get_if<RS_SplineData>(&importedGeometry.value);
            REQUIRE(actual);
            CHECK(actual->weights == expected->weights);
            CHECK(actual->fitTangentsConstrained);
            CHECK(actual->fitStartTangent == expected->fitStartTangent);
            CHECK(actual->fitEndTangent == expected->fitEndTangent);
        } else if (const auto* expected =
                       std::get_if<LC_SplinePointsData>(&sourceGeometry.value)) {
            const auto* actual =
                std::get_if<LC_SplinePointsData>(&importedGeometry.value);
            REQUIRE(actual);
            CHECK(actual->fitTangentsConstrained);
            CHECK(actual->fitStartTangent == expected->fitStartTangent);
            CHECK(actual->fitEndTangent == expected->fitEndTangent);
        } else {
            FAIL("test source must be a spline or spline-points variant");
        }

        if ((variantName == "cubic" || variantName == "quadratic" ||
             variantName == "linear" || variantName == "linear-one-ended" ||
             variantName == "spline-points") && side == LC_CurveOffsetSide::Left) {
            const auto nativeOutput = directory.file(variantName + "-native-" + suffix +
                (dwg ? ".dwg" : ".dxf"));
            REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                             ::format(lane)));
            const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
            INFO("native tangent-spline writer round-trip " << suffix);
            REQUIRE(nativeRoundTrip.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(nativeRoundTrip.graphic);
            CHECK(nativeRoundTrip.admitted == 1);
            CHECK(nativeRoundTrip.downgraded == 0);
            const auto* roundTripped = dynamic_cast<const LC_OffsetCurve*>(
                f::sole(*nativeRoundTrip.graphic));
            REQUIRE(roundTripped);
            REQUIRE(roundTripped->sourceDefinition());
            const auto roundTripDefinition = values::encodeSourceDefinition(
                *roundTripped->sourceDefinition());
            REQUIRE(roundTripDefinition);
            CHECK(QCborValue(*expectedDefinition).toCbor() ==
                  QCborValue(*roundTripDefinition).toCbor());
            CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
                  RS_Spline::geometryFingerprint(cacheData));
        }
    }
    };
    const auto forBothSides = [&](const LC_OffsetSourceGeometry& geometry,
                                  const std::string& name) {
        for (const auto side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right})
            importVariant(geometry, name, side);
    };
    forBothSides(LC_OffsetSourceGeometry{splineData}, "cubic");

    RS_SplineData quadraticData{2, false};
    quadraticData.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
    quadraticData.knotslist = {0, 0, 0, 1, 1, 1};
    quadraticData.weights = {1.0, 0.7, 1.0};
    quadraticData.fitTangentsConstrained = true;
    quadraticData.fitTolerance = 1e-2;
    quadraticData.fitStartTangent = {2, 3};
    quadraticData.fitEndTangent = {3, -3};
    RS_Spline quadraticEvaluator{nullptr, quadraticData};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(quadraticEvaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        quadraticData.fitPoints.push_back(jet.point);
    }
    RS_Spline quadraticSpline{nullptr, quadraticData};
    REQUIRE(quadraticSpline.fitTangentsMatchCurve());
    forBothSides(LC_OffsetSourceGeometry{quadraticData}, "quadratic");

    RS_SplineData linearData{1, false};
    linearData.controlPoints = {{0, 0}, {4, 0}};
    linearData.knotslist = {0, 0, 1, 1};
    linearData.weights = {1.0, 1.0};
    linearData.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
    linearData.fitTangentsConstrained = true;
    linearData.fitTolerance = 1e-8;
    linearData.fitStartTangent = {1, 0};
    linearData.fitEndTangent = {2, 0};
    RS_Spline linearSpline{nullptr, linearData};
    REQUIRE(linearSpline.fitTangentsMatchCurve());
    forBothSides(LC_OffsetSourceGeometry{linearData}, "linear");

    RS_SplineData oneEndedLinearData = linearData;
    oneEndedLinearData.fitEndTangent = {0, 0};
    RS_Spline oneEndedLinearSpline{nullptr, oneEndedLinearData};
    REQUIRE(oneEndedLinearSpline.fitTangentsMatchCurve());
    forBothSides(LC_OffsetSourceGeometry{oneEndedLinearData},
                 "linear-one-ended");

    LC_SplinePointsData tangentPointsData{false, false};
    tangentPointsData.splinePoints = {
        {0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    LC_SplinePoints tangentPoints{nullptr, tangentPointsData};
    LC_CurveJet pointsStart;
    LC_CurveJet pointsEnd;
    REQUIRE(tangentPoints.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, pointsStart));
    REQUIRE(tangentPoints.tryEvaluateJet(
        static_cast<double>(tangentPoints.getSegmentCount()),
        LC_CurveEvaluationSide::Left, pointsEnd));
    tangentPoints.getData().fitTangentsConstrained = true;
    tangentPoints.getData().fitTolerance = 1e-7;
    tangentPoints.getData().fitStartTangent = pointsStart.first;
    tangentPoints.getData().fitEndTangent = pointsEnd.first;
    tangentPointsData = tangentPoints.getData();
    REQUIRE(tangentPoints.fitTangentsMatchCurve());
    forBothSides(LC_OffsetSourceGeometry{tangentPointsData}, "spline-points");
}

TEST_CASE("wrapped periodic spline source promotes on both sides across file lanes",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-wrapped-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    const int degree = GENERATE(2, 3, 4, 5, 6);
    const bool sixControlLayout = GENERATE(false, true);
    RS_Spline periodic{nullptr, RS_SplineData{degree, false}};
    if (degree <= 3 && sixControlLayout) {
        for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{30, -15},
                                       RS_Vector{60, 0}, RS_Vector{55, 35},
                                       RS_Vector{20, 50}, RS_Vector{-15, 25}})
            periodic.addControlPoint(point);
    } else if (degree <= 3) {
        for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10},
                                       RS_Vector{60, 30}, RS_Vector{20, 50},
                                       RS_Vector{-15, 25}})
            periodic.addControlPoint(point);
    } else {
        const std::size_t count = static_cast<std::size_t>(degree) +
                                  (sixControlLayout ? 3 : 2);
        for (std::size_t i = 0; i < count; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) /
                                 static_cast<double>(count);
            periodic.addControlPoint({50.0 * std::cos(angle),
                                      35.0 * std::sin(angle)});
        }
    }
    periodic.setClosed(true);
    auto wrapped = periodic.getData();
    const bool rational = GENERATE(false, true);
    if (rational) {
        std::vector<double> baseWeights;
        if (degree <= 3) {
            baseWeights = sixControlLayout
                ? std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85}
                : std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05};
        } else {
            const std::size_t count = static_cast<std::size_t>(degree) +
                                      (sixControlLayout ? 3 : 2);
            for (std::size_t i = 0; i < count; ++i)
                baseWeights.push_back(.85 + .05 * static_cast<double>(i));
        }
        REQUIRE(wrapped.controlPoints.size() == baseWeights.size() + degree);
        wrapped.weights = baseWeights;
        wrapped.weights.insert(wrapped.weights.end(), baseWeights.begin(),
                               baseWeights.begin() + degree);
    } else {
        wrapped.weights.clear();
    }
    const double scale = GENERATE(1e-3, 1.0, 1e3);
    const RS_Vector translation{1e6 * scale, -2e6 * scale};
    CAPTURE(scale, translation.x, translation.y);
    for (auto& point : wrapped.controlPoints) {
        point.x = point.x * scale + translation.x;
        point.y = point.y * scale + translation.y;
        point.z *= scale;
    }
    for (auto& point : wrapped.fitPoints) {
        point.x = point.x * scale + translation.x;
        point.y = point.y * scale + translation.y;
        point.z *= scale;
    }
    const double distanceFactor = GENERATE(0.125, 0.25);
    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    const double magnitude = distanceFactor * scale;
    const double signedDistance = side == LC_CurveOffsetSide::Left ? magnitude : -magnitude;
    CAPTURE(degree, sixControlLayout, rational, distanceFactor,
            static_cast<int>(side), signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{wrapped}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, magnitude, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(*source,
        LC_CurveOffset::makeSideRequest(side, magnitude), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* spline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(spline);
    REQUIRE(spline->validate());
    const RS_SplineData expectedCache = spline->getData();
    REQUIRE(expectedCache.knotslist.size() == expectedCache.controlPoints.size() +
            static_cast<std::size_t>(expectedCache.degree) + 1);
    REQUIRE(expectedCache.weights.size() == expectedCache.controlPoints.size());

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
    for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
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

        const auto input = directory.file(std::string("scale-") +
            std::to_string(scale) + "-distance-" + std::to_string(distanceFactor) +
            "-degree-" + std::to_string(degree) +
            (degree <= 3 ? (sixControlLayout ? "-six-control" : "-five-control")
                         : (sixControlLayout ? "-plus-three-control" : "-plus-two-control")) +
            (rational ? "-rational" : "-unit") +
            (side == LC_CurveOffsetSide::Left
                ? "-wrapped-left-" : "-wrapped-right-") + suffix);
#ifdef DWGSUPPORT
        if (dwg) {
            f::dwgFile(input, cache, version);
            preserveTypedSourceDwg(input,
                "wrapped-periodic-" + input.filename().string());
        }
        else f::binaryDxf(input, cache, version);
#else
        f::binaryDxf(input, cache, version);
#endif
        LC_OffsetImportSession session;
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        REQUIRE(session.start(QString::fromStdString(input.string()), format(lane),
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
        const auto expectedSource = values::encodeSourceDefinition(definition);
        const auto receivedSource = values::encodeSourceDefinition(*imported->sourceDefinition());
        REQUIRE(expectedSource); REQUIRE(receivedSource);
        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));

        const auto nativeOutput = directory.file("native-" + input.filename().string());
        REQUIRE(lc::test::exportDrawing(*outcome->graphic, nativeOutput, format(lane)));
        const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
        INFO("native wrapped-periodic writer round-trip " << suffix);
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

        if (dwg) {
            const char* odaDirectory =
                std::getenv("LIBRECAD_WRAPPED_PERIODIC_ODA_DXF_DIR");
            if (odaDirectory != nullptr && *odaDirectory != '\0') {
                auto odaPath = std::filesystem::path(odaDirectory) /
                    ("wrapped-periodic-" + input.filename().string());
                odaPath.replace_extension(".dxf");
                INFO(odaPath.string());
                REQUIRE(std::filesystem::is_regular_file(odaPath));
                const auto converted = f::readCodec(odaPath);
                REQUIRE(converted.splines.size() == 1);
                const auto& convertedSpline = converted.splines.front();
                REQUIRE(convertedSpline.controllist.size() ==
                        expectedCache.controlPoints.size());
                REQUIRE(convertedSpline.knotslist.size() ==
                        expectedCache.knotslist.size());
                if (convertedSpline.weightlist.empty()) {
                    CHECK(std::all_of(expectedCache.weights.begin(),
                                      expectedCache.weights.end(),
                                      [](double weight) { return weight == 1.0; }));
                } else {
                    REQUIRE(convertedSpline.weightlist.size() ==
                            expectedCache.weights.size());
                    for (std::size_t i = 0; i < expectedCache.weights.size(); ++i)
                        CHECK(convertedSpline.weightlist[i] == expectedCache.weights[i]);
                }
                for (std::size_t i = 0; i < expectedCache.controlPoints.size(); ++i) {
                    REQUIRE(convertedSpline.controllist[i]);
                    const double tolerance = 1e-9 * std::max(1.0, scale);
                    CHECK(std::hypot(
                              convertedSpline.controllist[i]->x -
                                  expectedCache.controlPoints[i].x,
                              convertedSpline.controllist[i]->y -
                                  expectedCache.controlPoints[i].y) <= tolerance);
                }
                for (std::size_t i = 0; i < expectedCache.knotslist.size(); ++i)
                    CHECK(convertedSpline.knotslist[i] == expectedCache.knotslist[i]);

                const auto deviation =
                    sampledSplineDeviation(expectedCache, convertedSpline, 128);
                REQUIRE(deviation);
                CHECK(*deviation <=
                      periodicSplineGeometryTolerance(expectedCache, scale));

                xd::Options dxfEncoding;
                dxfEncoding.asciiDxf = true;
                const auto convertedMetadata = xd::parseAndStrip(
                    convertedSpline.extData, dxfEncoding);
                REQUIRE(convertedMetadata.status == xd::Status::Schema2);
                REQUIRE(convertedMetadata.definition);
                REQUIRE(convertedMetadata.definition->source);
                const auto convertedSource = values::encodeSourceDefinition(
                    *convertedMetadata.definition->source);
                REQUIRE(convertedSource);
                CHECK(QCborValue(*expectedSource).toCbor() ==
                      QCborValue(*convertedSource).toCbor());
            }
        }
    }
}

TEST_CASE("nonuniform rational periodic spline import follows output topology",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][refusal]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-periodic-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    const int layout = GENERATE(0, 1, 2, 3, 4);
    const double scale = GENERATE(1e-3, 1.0, 1e3);
    const double distanceFactor = layout >= 3 ? 0.005 : GENERATE(0.0625, 0.125, 0.25);
    const int degree = layout >= 2 ? 2 : 1;
    const int controlCount = layout == 0 ? 6 : layout == 1 ? 8 : 7;
    const std::string degreeName = "degree-" + std::to_string(degree);
    const std::string profileName = layout == 3 ? "gradual" :
                                    layout == 4 ? "reversed-gradual" : "mild";
    CAPTURE(scale, distanceFactor, degree, controlCount);
    RS_Spline periodic{nullptr, RS_SplineData{degree, false}};
    const std::vector<RS_Vector> controlPoints = layout == 0
        ? std::vector<RS_Vector>{{0, 0}, {40, -10}, {60, 30}, {55, 45},
                                 {20, 50}, {-15, 25}}
        : layout == 1
            ? std::vector<RS_Vector>{{0, 0}, {30, -15}, {60, 0}, {70, 20},
                                     {55, 35}, {20, 50}, {-15, 25}, {-10, 10}}
            : std::vector<RS_Vector>{{0, 0}, {25, -15}, {55, -5}, {70, 20},
                                     {50, 45}, {15, 50}, {-15, 25}};
    REQUIRE(controlPoints.size() == static_cast<std::size_t>(controlCount));
    for (const RS_Vector& point : controlPoints)
        periodic.addControlPoint({point.x * scale + 1000.0 * scale,
                                  point.y * scale - 2000.0 * scale});
    if (layout == 0)
        periodic.setKnotVector({0, 0, .5, 1.5, 2.5, 4, 5, 5});
    else if (layout == 1)
        periodic.setKnotVector({0, 0, .4, 1.1, 1.8, 2.6, 3.4, 4.3, 5.5, 5.5});
    else
        periodic.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    REQUIRE(periodic.validate());
    periodic.setClosed(true);
    auto periodicData = periodic.getData();
    const std::vector<double> independentWeights = layout == 3
        ? std::vector<double>{1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6}
        : layout == 4
        ? std::vector<double>{1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6}
        : layout == 0
        ? std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85}
        : layout == 1
            ? std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85, 1.15, 0.8}
            : std::vector<double>{1.0, 0.9, 1.1, 0.95, 1.05, 0.85, 1.15};
    periodicData.weights = independentWeights;
    periodicData.weights.insert(periodicData.weights.end(), independentWeights.begin(),
                                independentWeights.begin() + periodicData.degree);
    RS_Spline sourceCheck{nullptr, periodicData};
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
    const auto side = layout >= 3
        ? LC_CurveOffsetSide::Right
        : GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    const double magnitude = distanceFactor * scale;
    const double signedDistance = side == LC_CurveOffsetSide::Left
        ? magnitude : -magnitude;
    CAPTURE(static_cast<int>(side), signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{periodicData}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, magnitude, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(side, magnitude), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    const auto materialized = LC_CurveOffset::materializeBranches(
        *source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(materialized.entities.empty());
    const auto* firstSpline = materialized.entities.size() == 1
        ? dynamic_cast<const RS_Spline*>(materialized.entities.front().get())
        : nullptr;
    const bool singleSplineCache = firstSpline && firstSpline->validate();
    RS_SplineData carrierCache;
    if (singleSplineCache) {
        carrierCache = firstSpline->getData();
    } else {
        for (const auto& entity : materialized.entities)
            CHECK((dynamic_cast<const RS_Line*>(entity.get()) ||
                   dynamic_cast<const RS_Spline*>(entity.get())));
        if (const auto* firstLine =
                dynamic_cast<const RS_Line*>(materialized.entities.front().get())) {
            carrierCache = RS_SplineData{1, false};
            carrierCache.controlPoints = {
                firstLine->getStartpoint(), firstLine->getEndpoint()};
            carrierCache.knotslist = {0, 0, 1, 1};
            carrierCache.weights = {1, 1};
        } else {
            const auto* firstPiece =
                dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
            REQUIRE(firstPiece);
            carrierCache = firstPiece->getData();
        }
        RS_Spline cacheCheck{nullptr, carrierCache};
        REQUIRE(cacheCheck.validate());
    }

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
    for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (fileFormat.dwg) {
            encoding.eed = true;
            encoding.textEncoding = xd::TextEncoding::Utf16;
        } else {
            encoding.asciiDxf = false;
        }
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            carrier, encoding);
        REQUIRE(tags);
        DRW_Spline raw = f::raw(1, *tags);
        raw.controllist.clear();
        for (const auto& point : carrierCache.controlPoints)
            raw.controllist.push_back(
                std::make_shared<DRW_Coord>(point.x, point.y, 0));
        raw.knotslist = carrierCache.knotslist;
        raw.weightlist = carrierCache.weights;
        raw.degree = carrierCache.degree;
        raw.flags = 8;
        raw.m_scenario = 1;
        raw.ncontrol = raw.controllist.size();
        raw.nknots = raw.knotslist.size();
        raw.nfit = 0;

        const auto input = directory.file(
            profileName + "-controls-" + std::to_string(controlCount) + "-scale-" +
            std::to_string(scale) + "-distance-" +
            std::to_string(distanceFactor) +
            (side == LC_CurveOffsetSide::Left ? "-left-" : "-right-") +
            fileFormat.suffix);
#ifdef DWGSUPPORT
        if (fileFormat.dwg) {
            f::dwgFile(input, raw, fileFormat.version);
            preserveTypedSourceDwg(input, degreeName + "-periodic-" + input.filename().string());
        } else f::binaryDxf(input, raw, fileFormat.version);
#else
        f::binaryDxf(input, raw, fileFormat.version);
#endif
        const auto outcome = stagedImport(input, fileFormat.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const auto expected = values::encodeSourceDefinition(definition);
        REQUIRE(expected);
        const auto* imported = f::sole(*outcome.graphic);
        REQUIRE(imported);
        if (singleSplineCache) {
            CHECK(outcome.admitted == 1);
            CHECK(outcome.downgraded == 0);
            const auto* native = dynamic_cast<const LC_OffsetCurve*>(imported);
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            const auto received = values::encodeSourceDefinition(
                *native->sourceDefinition());
            REQUIRE(received);
            CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
            CHECK(RS_Spline::geometryFingerprint(native->getData()) ==
                  RS_Spline::geometryFingerprint(carrierCache));
        } else {
            CHECK(outcome.admitted == 0);
            CHECK(outcome.downgraded == 1);
            const auto* fallback = dynamic_cast<const RS_Spline*>(imported);
            REQUIRE(fallback);
            CHECK(dynamic_cast<const LC_OffsetCurve*>(fallback) == nullptr);
            CHECK(RS_Spline::geometryFingerprint(fallback->getData()) ==
                  RS_Spline::geometryFingerprint(carrierCache));
            const auto parsed = xd::parseAndStrip(fallback->getDrwExtData(), encoding);
            REQUIRE(parsed.status == xd::Status::Schema2);
            REQUIRE(parsed.definition);
            REQUIRE(parsed.definition->source);
            const auto received = values::encodeSourceDefinition(
                *parsed.definition->source);
            REQUIRE(received);
            CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
        }

        if (fileFormat.dwg) {
            const char* odaDirectory =
                std::getenv("LIBRECAD_NONUNIFORM_PERIODIC_ODA_DXF_DIR");
            if (odaDirectory != nullptr && *odaDirectory != '\0') {
                auto odaPath = std::filesystem::path(odaDirectory) /
                    (degreeName + "-periodic-" + input.filename().string());
                odaPath.replace_extension(".dxf");
                INFO(odaPath.string());
                REQUIRE(std::filesystem::is_regular_file(odaPath));
                const auto converted = f::readCodec(odaPath);
                REQUIRE(converted.splines.size() == 1);
                const auto& convertedSpline = converted.splines.front();
                REQUIRE(convertedSpline.controllist.size() ==
                        carrierCache.controlPoints.size());
                REQUIRE(convertedSpline.knotslist.size() == carrierCache.knotslist.size());
                if (convertedSpline.weightlist.empty()) {
                    CHECK(std::all_of(carrierCache.weights.begin(),
                                      carrierCache.weights.end(),
                                      [](double weight) { return weight == 1.0; }));
                } else {
                    REQUIRE(convertedSpline.weightlist.size() ==
                            carrierCache.weights.size());
                    for (std::size_t i = 0; i < carrierCache.weights.size(); ++i)
                        CHECK(convertedSpline.weightlist[i] == carrierCache.weights[i]);
                }
                for (std::size_t i = 0; i < carrierCache.controlPoints.size(); ++i) {
                    REQUIRE(convertedSpline.controllist[i]);
                    const double tolerance = 1e-9 * std::max(1.0, scale);
                    CHECK(std::hypot(
                              convertedSpline.controllist[i]->x -
                                  carrierCache.controlPoints[i].x,
                              convertedSpline.controllist[i]->y -
                                  carrierCache.controlPoints[i].y) <= tolerance);
                }
                for (std::size_t i = 0; i < carrierCache.knotslist.size(); ++i)
                    CHECK(convertedSpline.knotslist[i] == carrierCache.knotslist[i]);

                const auto deviation =
                    sampledSplineDeviation(carrierCache, convertedSpline, 128);
                REQUIRE(deviation);
                CHECK(*deviation <=
                      periodicSplineGeometryTolerance(carrierCache, scale));

                xd::Options dxfEncoding;
                dxfEncoding.asciiDxf = true;
                const auto convertedMetadata = xd::parseAndStrip(
                    convertedSpline.extData, dxfEncoding);
                REQUIRE(convertedMetadata.status == xd::Status::Schema2);
                REQUIRE(convertedMetadata.definition);
                REQUIRE(convertedMetadata.definition->source);
                const auto convertedSource = values::encodeSourceDefinition(
                    *convertedMetadata.definition->source);
                REQUIRE(convertedSource);
                CHECK(QCborValue(*expected).toCbor() ==
                      QCborValue(*convertedSource).toCbor());
            }
        }
    }
}

TEST_CASE("high-ratio open rational spline offsets round trip through DXF and DWG",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][rational][conditioned]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-conditioned-open-rational-spline");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    const std::array<std::vector<double>, 2> weightProfiles{{
        {1e-6, 3.162277660168379e-5, 1e-3, 0.03162277660168379, 1.0,
         31.622776601683793, 1e3, 31622.776601683792, 1e6},
        {1e6, 31622.776601683792, 1e3, 31.622776601683793, 1.0,
         0.03162277660168379, 1e-3, 3.162277660168379e-5, 1e-6}
    }};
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

    for (std::size_t profileIndex = 0; profileIndex < weightProfiles.size();
         ++profileIndex) {
        CAPTURE(profileIndex);
        RS_SplineData source{2, false};
        source.controlPoints = {{0, 0}, {10, 5}, {20, 12}, {30, 20},
                                {40, 28}, {50, 35}, {60, 40}, {70, 42},
                                {80, 40}};
        source.knotslist = {0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 7, 7};
        source.weights = weightProfiles[profileIndex];
        RS_Spline sourceCheck{nullptr, source};
        REQUIRE(sourceCheck.validate());

        for (const double signedDistance : {-.005, .005}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{source}, signedDistance, 1e-4, false};
            auto sourceEntity = definition.source.makeEntity();
            REQUIRE(sourceEntity);
            const auto options = LC_OffsetWorkerTolerance::directOptions(
                *sourceEntity, std::abs(signedDistance), definition.relativeTolerance);
            REQUIRE(options);
            const auto generated = LC_CurveOffset::buildDirectBranches(
                *sourceEntity,
                LC_CurveOffset::makeSideRequest(
                    signedDistance > 0 ? LC_CurveOffsetSide::Left
                                       : LC_CurveOffsetSide::Right,
                    std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
            const auto materialized = LC_CurveOffset::materializeBranches(
                *sourceEntity, generated, *options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(materialized.entities.size() == 1);
            const auto* cacheEntity = dynamic_cast<const RS_Spline*>(
                materialized.entities.front().get());
            REQUIRE(cacheEntity);
            REQUIRE(cacheEntity->validate());
            const RS_SplineData cache = cacheEntity->getData();

            for (const auto& format : formats) {
#ifndef DWGSUPPORT
                if (format.dwg) continue;
#endif
                xd::Definition carrier;
                carrier.source = definition;
                xd::Options encoding;
                if (format.dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                } else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport(
                    {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                    carrier, encoding);
                REQUIRE(tags);
                DRW_Spline raw = f::raw(1, *tags);
                raw.controllist.clear();
                for (const auto& point : cache.controlPoints)
                    raw.controllist.push_back(
                        std::make_shared<DRW_Coord>(point.x, point.y, 0));
                raw.knotslist = cache.knotslist;
                raw.weightlist = cache.weights;
                raw.degree = cache.degree;
                raw.flags = 8;
                raw.m_scenario = 1;
                raw.ncontrol = raw.controllist.size();
                raw.nknots = raw.knotslist.size();
                raw.nfit = 0;

                const std::string basename = "profile-" +
                    std::to_string(profileIndex) +
                    (signedDistance > 0 ? "-left-" : "-right-");
                const auto input = directory.file(basename + format.suffix);
#ifdef DWGSUPPORT
                if (format.dwg) {
                    f::dwgFile(input, raw, format.version);
                    preserveTypedSourceDwg(input, "conditioned-open-" +
                        basename + format.suffix);
                } else {
                    f::binaryDxf(input, raw, format.version);
                }
#else
                f::binaryDxf(input, raw, format.version);
#endif
                const auto outcome = stagedImport(input, format.lane);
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
                      RS_Spline::geometryFingerprint(cache));

                const auto nativeOutput = directory.file(
                    "native-" + basename + format.suffix);
                REQUIRE(lc::test::exportDrawing(
                    *outcome.graphic, nativeOutput, ::format(format.lane)));
                const auto nativeRoundTrip = stagedImport(
                    nativeOutput, format.lane);
                INFO("conditioned open-rational native writer round-trip "
                     << basename << format.suffix);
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
                      RS_Spline::geometryFingerprint(cache));

                if (format.dwg) {
                    const char* odaDirectory = std::getenv(
                        "LIBRECAD_CONDITIONED_RATIONAL_ODA_DXF_DIR");
                    if (odaDirectory != nullptr && *odaDirectory != '\0') {
                        auto odaPath = std::filesystem::path(odaDirectory) /
                            ("conditioned-open-" + basename + format.suffix);
                        odaPath.replace_extension(".dxf");
                        INFO(odaPath.string());
                        REQUIRE(std::filesystem::is_regular_file(odaPath));
                        const auto converted = f::readCodec(odaPath);
                        REQUIRE(converted.splines.size() == 1);
                        const auto& convertedSpline = converted.splines.front();
                        const auto deviation = sampledSplineDeviation(
                            cache, convertedSpline, 256);
                        REQUIRE(deviation);
                        CHECK(*deviation <= 1e-5);

                        xd::Options dxfEncoding;
                        dxfEncoding.asciiDxf = true;
                        const auto convertedMetadata = xd::parseAndStrip(
                            convertedSpline.extData, dxfEncoding);
                        REQUIRE(convertedMetadata.status == xd::Status::Schema2);
                        REQUIRE(convertedMetadata.definition);
                        REQUIRE(convertedMetadata.definition->source);
                        const auto convertedSource = values::encodeSourceDefinition(
                            *convertedMetadata.definition->source);
                        REQUIRE(convertedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() ==
                              QCborValue(*convertedSource).toCbor());
                    }
                }
            }
        }
    }
}

TEST_CASE("nonuniform periodic spline knots preserve seam through staged import",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-nonuniform-periodic-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{30, -15},
                                   RS_Vector{60, 0}, RS_Vector{55, 35},
                                   RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setKnotVector({0, 0, 0, 0, 0.5, 2, 3, 3, 3, 3});
    REQUIRE(periodic.validate());
    periodic.setClosed(true);
    auto periodicData = periodic.getData();
    const std::vector<double> baseWeights{1.0, 0.9, 1.1, 0.95, 1.05, 0.85};
    periodicData.weights = baseWeights;
    periodicData.weights.insert(periodicData.weights.end(), baseWeights.begin(),
                                baseWeights.begin() + periodicData.degree);
    RS_Spline sourceCheck{nullptr, periodicData};
    REQUIRE(sourceCheck.validate());
    REQUIRE(sourceCheck.hasWrappedControlPoints());
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(sourceCheck.getParameterDomain(t0, t1));
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(sourceCheck.tryEvaluateJet(t0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(sourceCheck.tryEvaluateJet(t1, LC_CurveEvaluationSide::Left, endJet));
    CHECK(startJet.point.distanceTo(endJet.point) < 1e-8);
    CHECK(startJet.first.distanceTo(endJet.first) < 1e-7);
    CHECK(periodicData.knotslist != std::vector<double>{0, 1, 2, 3, 4, 5, 6,
                                                        7, 8, 9, 10, 11, 12});

    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    constexpr double magnitude = 0.125;
    const double signedDistance = side == LC_CurveOffsetSide::Left
        ? magnitude : -magnitude;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{periodicData}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, magnitude, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(side, magnitude), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    const auto materialized = LC_CurveOffset::materializeBranches(
        *source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* expectedCacheEntity =
        dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(expectedCacheEntity);
    REQUIRE(expectedCacheEntity->validate());
    const RS_SplineData expectedCache = expectedCacheEntity->getData();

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
    for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (fileFormat.dwg) {
            encoding.eed = true;
            encoding.textEncoding = xd::TextEncoding::Utf16;
        } else {
            encoding.asciiDxf = false;
        }
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            carrier, encoding);
        REQUIRE(tags);
        DRW_Spline raw = f::raw(1, *tags);
        raw.controllist.clear();
        for (const auto& point : expectedCache.controlPoints)
            raw.controllist.push_back(
                std::make_shared<DRW_Coord>(point.x, point.y, 0));
        raw.knotslist = expectedCache.knotslist;
        raw.weightlist = expectedCache.weights;
        raw.degree = expectedCache.degree;
        raw.flags = 8;
        raw.m_scenario = 1;
        raw.ncontrol = raw.controllist.size();
        raw.nknots = raw.knotslist.size();
        raw.nfit = 0;

        const auto input = directory.file(
            std::string(side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
            fileFormat.suffix);
#ifdef DWGSUPPORT
        if (fileFormat.dwg) {
            f::dwgFile(input, raw, fileFormat.version);
            preserveTypedSourceDwg(input, "nonuniform-periodic-" + input.filename().string());
        } else f::binaryDxf(input, raw, fileFormat.version);
#else
        f::binaryDxf(input, raw, fileFormat.version);
#endif
        const auto outcome = stagedImport(input, fileFormat.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        const auto* imported = dynamic_cast<const LC_OffsetCurve*>(
            f::sole(*outcome.graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expected = values::encodeSourceDefinition(definition);
        const auto received = values::encodeSourceDefinition(
            *imported->sourceDefinition());
        REQUIRE(expected);
        REQUIRE(received);
        CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
    }
}

TEST_CASE("repeated-knot rational spline imports preserve exact cache eligibility",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][repeated-knot]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-repeated-knot-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_SplineData splineData{3, false};
    splineData.controlPoints = {
        {0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    splineData.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    splineData.weights = {1, .7, 1.4, .9, 1.6, 1};
    RS_Spline sourceCheck{nullptr, splineData};
    REQUIRE(sourceCheck.validate());

    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    constexpr double magnitude = 0.05;
    const double signedDistance = side == LC_CurveOffsetSide::Left
        ? magnitude : -magnitude;
    CAPTURE(static_cast<int>(side), signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{splineData}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, magnitude, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(side, magnitude), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    const auto materialized = LC_CurveOffset::materializeBranches(
        *source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* cacheEntity =
        dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(cacheEntity);
    REQUIRE(cacheEntity->validate());
    const RS_SplineData cacheData = cacheEntity->getData();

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
    for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        xd::Definition carrier;
        carrier.source = definition;
        xd::Options encoding;
        if (fileFormat.dwg) {
            encoding.eed = true;
            encoding.textEncoding = xd::TextEncoding::Utf16;
        } else {
            encoding.asciiDxf = false;
        }
        const auto tags = xd::forExport(
            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
            carrier, encoding);
        REQUIRE(tags);
        DRW_Spline raw = f::raw(1, *tags);
        raw.controllist.clear();
        for (const auto& point : cacheData.controlPoints)
            raw.controllist.push_back(
                std::make_shared<DRW_Coord>(point.x, point.y, 0));
        raw.knotslist = cacheData.knotslist;
        raw.weightlist = cacheData.weights;
        raw.degree = cacheData.degree;
        raw.flags = 8;
        raw.m_scenario = 1;
        raw.ncontrol = raw.controllist.size();
        raw.nknots = raw.knotslist.size();
        raw.nfit = 0;

        const auto input = directory.file(
            std::string(side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
            fileFormat.suffix);
#ifdef DWGSUPPORT
        if (fileFormat.dwg) {
            f::dwgFile(input, raw, fileFormat.version);
            preserveTypedSourceDwg(input, "repeated-knot-" + input.filename().string());
        } else f::binaryDxf(input, raw, fileFormat.version);
#else
        f::binaryDxf(input, raw, fileFormat.version);
#endif
        const auto outcome = stagedImport(input, fileFormat.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        const auto* imported = dynamic_cast<const LC_OffsetCurve*>(
            f::sole(*outcome.graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expected = values::encodeSourceDefinition(definition);
        const auto received = values::encodeSourceDefinition(
            *imported->sourceDefinition());
        REQUIRE(expected);
        REQUIRE(received);
        CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(cacheData));

        const auto nativeOutput = directory.file(
            std::string(side == LC_CurveOffsetSide::Left ? "native-left-" : "native-right-") +
            fileFormat.suffix);
        REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                        ::format(fileFormat.lane)));
        const auto roundTrip = stagedImport(nativeOutput, fileFormat.lane);
        INFO("repeated-knot native writer round-trip " << nativeOutput.filename().string());
        REQUIRE(roundTrip.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(roundTrip.graphic);
        CHECK(roundTrip.admitted == 1);
        CHECK(roundTrip.downgraded == 0);
        const auto* copy = dynamic_cast<const LC_OffsetCurve*>(
            f::sole(*roundTrip.graphic));
        REQUIRE(copy);
        REQUIRE(copy->sourceDefinition());
        const auto roundTrippedSource = values::encodeSourceDefinition(
            *copy->sourceDefinition());
        REQUIRE(roundTrippedSource);
        CHECK(QCborValue(*expected).toCbor() ==
              QCborValue(*roundTrippedSource).toCbor());
        CHECK(RS_Spline::geometryFingerprint(copy->getData()) ==
              RS_Spline::geometryFingerprint(cacheData));
    }
}

TEST_CASE("C2 rational knot cusps through degree six round-trip through native file writers",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][c2-knot][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-c2-knot-native-roundtrip");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    struct Format {
        Lane lane;
        DRW::Version version;
        const char* suffix;
        bool dwg;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, DRW::AC1014, "r14.dxf", false},
        {Lane::Binary2000, DRW::AC1015, "r2000.dxf", false},
        {Lane::Eed2000, DRW::AC1015, "r2000.dwg", true},
        {Lane::Binary18, DRW::AC1032, "r2018.dxf", false},
        {Lane::Eed18, DRW::AC1032, "r2018.dwg", true}
    }};

    LC_OffsetWorkerClient generationWorker;
    qint64 nextRequestId = 1;
    const std::array<double, 7> weightPattern{1.0, 1.02, .98, 1.03,
                                              .97, 1.01, .99};
    const std::array<std::pair<double, double>, 14> knotAndCurvatureCases{
        {{.125, -1.0},
         {.23, -1.0},
         {.25, -1.0},
         {.37, -1.0},
         {.5, -1.0},
         {.625, -1.0},
         {.75, -1.0},
         {.125, 1.0},
         {.23, 1.0},
         {.25, 1.0},
         {.37, 1.0},
         {.5, 1.0},
         {.625, 1.0},
         {.75, 1.0}}};
    for (const int degree : {3, 4, 5, 6}) {
      for (const auto &[knot, curvatureSign] : knotAndCurvatureCases) {
        const int firstMultiplicity = knot == .5 ? 1 : degree - 2;
        for (int multiplicity = firstMultiplicity; multiplicity <= degree - 2;
             ++multiplicity) {
          CAPTURE(degree, knot, curvatureSign, multiplicity);
          RS_SplineData sourceData{degree, false};
          const int controlCount = degree + 1 + multiplicity;
          for (int i = 0; i < controlCount; ++i) {
            const double x = static_cast<double>(i);
            const double y =
                curvatureSign * (i == degree - 3 ? -5.0 : .001 * x * x * x);
            sourceData.controlPoints.emplace_back(x, y);
            sourceData.weights.push_back(
                weightPattern[static_cast<std::size_t>(i) %
                              weightPattern.size()]);
          }
          sourceData.knotslist.assign(static_cast<std::size_t>(degree + 1),
                                      0.0);
          sourceData.knotslist.insert(sourceData.knotslist.end(),
                                      static_cast<std::size_t>(multiplicity),
                                      knot);
          sourceData.knotslist.insert(sourceData.knotslist.end(),
                                      static_cast<std::size_t>(degree + 1),
                                      1.0);
          RS_Spline sourceCheck{nullptr, sourceData};
          REQUIRE(sourceCheck.validate());
          LC_CurveJet leftJet;
          LC_CurveJet rightJet;
          REQUIRE(sourceCheck.tryEvaluateJet(knot, LC_CurveEvaluationSide::Left,
                                             leftJet));
          REQUIRE(sourceCheck.tryEvaluateJet(
              knot, LC_CurveEvaluationSide::Right, rightJet));
          const auto curvature = [](const LC_CurveJet &jet) {
            const double speedSquared =
                jet.first.x * jet.first.x + jet.first.y * jet.first.y;
            return (jet.first.x * jet.second.y - jet.first.y * jet.second.x) /
                   (speedSquared * std::sqrt(speedSquared));
          };
          const double signedDistance =
              2.0 / (curvature(leftJet) + curvature(rightJet));
          REQUIRE(std::isfinite(signedDistance));
          REQUIRE(std::abs(signedDistance) > 1e-8);

          const LC_OffsetSourceDefinition definition{
              LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4, false};
          const auto directOptions =
              LC_OffsetWorkerTolerance::directOptions(definition, sourceCheck);
          REQUIRE(directOptions);
          LC_CurveOffsetCuspIsolationDiagnostics cuspDiagnostics;
          const auto direct = LC_CurveOffset::buildDirectBranches(
              sourceCheck,
              LC_CurveOffset::makeSideRequest(signedDistance > 0
                                                  ? LC_CurveOffsetSide::Left
                                                  : LC_CurveOffsetSide::Right,
                                              std::abs(signedDistance)),
              *directOptions, LC_CurveOffset::makeDirectSourceBudget(),
              &cuspDiagnostics);
          REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
          const double knotPosition = knot;
          const auto knotCandidate = std::find_if(
              cuspDiagnostics.candidateBoxes.begin(),
              cuspDiagnostics.candidateBoxes.end(),
              [knotPosition](const LC_CurveOffsetCuspCandidateBox &candidate) {
                return std::abs(candidate.parameter - knotPosition) < 1e-8;
              });
          REQUIRE(knotCandidate != cuspDiagnostics.candidateBoxes.end());
          CHECK(knotCandidate->kind ==
                LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);

          LC_OffsetWorkerRequest::Request request;
          request.token = {nextRequestId++, 1, 1, 1};
          request.operation =
              LC_OffsetWorkerRequest::GenerateSource{definition, {}};
          std::optional<LC_OffsetWorkerClient::Outcome> generatedOutcome;
          REQUIRE(generationWorker.submit(
              request, LC_OffsetWorkerClient::Mode::Commit,
              [&](LC_OffsetWorkerClient::Outcome outcome) {
                generatedOutcome.emplace(std::move(outcome));
              }));
          QElapsedTimer elapsed;
          elapsed.start();
          while (!generatedOutcome) {
            REQUIRE(elapsed.elapsed() <
                    LC_OffsetWorkerClient::Deadlines::commit + 5000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
          }
          REQUIRE(generatedOutcome->status ==
                  LC_OffsetWorkerClient::Status::Completed);
          REQUIRE(generatedOutcome->completed);
          REQUIRE(generatedOutcome->completed->isJoined());
          const auto &workerReply = generatedOutcome->completed->reply();
          REQUIRE(workerReply.operation == 7);
          REQUIRE(std::holds_alternative<LC_OffsetWorkerResult::Native>(
              workerReply.result));
          const auto &generated =
              std::get<LC_OffsetWorkerResult::Native>(workerReply.result);
          CAPTURE(degree, knot, curvatureSign, signedDistance,
                  generated.engineStatus, generated.ordinaryStatus,
                  generated.refusal);
          REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
          REQUIRE(generated.ordinaryStatus ==
                  LC_OffsetWorkerResult::OrdinaryStatus::Complete);
          RS_SplineData cacheData;
          REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                      cacheData));
          RS_Spline cacheCheck{nullptr, cacheData};
          REQUIRE(cacheCheck.validate());

          for (const auto &fileFormat : formats) {
#ifndef DWGSUPPORT
            if (fileFormat.dwg)
              continue;
#endif
            CAPTURE(degree, knot, curvatureSign, signedDistance,
                    fileFormat.suffix);
            xd::Definition carrier;
            carrier.source = definition;
            xd::Options encoding;
            if (fileFormat.dwg) {
              encoding.eed = true;
              encoding.textEncoding = xd::TextEncoding::Utf16;
            } else {
              encoding.asciiDxf = false;
            }
            const auto tags = xd::forExport(
                {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                carrier, encoding);
            REQUIRE(tags);
            DRW_Spline raw = f::raw(1, *tags);
            raw.controllist.clear();
            for (const auto &point : cacheData.controlPoints)
              raw.controllist.push_back(
                  std::make_shared<DRW_Coord>(point.x, point.y, 0));
            raw.knotslist = cacheData.knotslist;
            raw.weightlist = cacheData.weights;
            raw.degree = cacheData.degree;
            raw.flags = 8;
            raw.m_scenario = 1;
            raw.ncontrol = static_cast<std::int32_t>(raw.controllist.size());
            raw.nknots = static_cast<std::int32_t>(raw.knotslist.size());
            raw.nfit = 0;

            const std::string side =
                std::to_string(degree) + "-mult-" +
                std::to_string(multiplicity) + "-knot-" + std::to_string(knot) +
                (curvatureSign < 0 ? "-negative-" : "-positive-");
            const auto input = directory.file(side + fileFormat.suffix);
            writeInput(input, fileFormat.lane, raw);
            const auto imported = stagedImport(input, fileFormat.lane);
            REQUIRE(imported.status ==
                    LC_OffsetImportSession::Status::Complete);
            REQUIRE(imported.graphic);
            CHECK(imported.admitted == 1);
            CHECK(imported.downgraded == 0);
            const auto *native = dynamic_cast<const LC_OffsetCurve *>(
                f::sole(*imported.graphic));
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            const auto expectedSource =
                values::encodeSourceDefinition(definition);
            const auto importedSource =
                values::encodeSourceDefinition(*native->sourceDefinition());
            REQUIRE(expectedSource);
            REQUIRE(importedSource);
            CHECK(QCborValue(*expectedSource).toCbor() ==
                  QCborValue(*importedSource).toCbor());
            CHECK(RS_Spline::geometryFingerprint(native->getData()) ==
                  RS_Spline::geometryFingerprint(cacheData));

            const auto output =
                directory.file("native-" + side + fileFormat.suffix);
            REQUIRE(lc::test::exportDrawing(*imported.graphic, output,
                                            ::format(fileFormat.lane)));
            if (fileFormat.dwg)
              preserveTypedSourceDwg(output,
                                     "c2-native-" + side + fileFormat.suffix);
            const auto roundTrip = stagedImport(output, fileFormat.lane);
            REQUIRE(roundTrip.status ==
                    LC_OffsetImportSession::Status::Complete);
            REQUIRE(roundTrip.graphic);
            CHECK(roundTrip.admitted == 1);
            CHECK(roundTrip.downgraded == 0);
            const auto *copy = dynamic_cast<const LC_OffsetCurve *>(
                f::sole(*roundTrip.graphic));
            REQUIRE(copy);
            REQUIRE(copy->sourceDefinition());
            const auto roundTrippedSource =
                values::encodeSourceDefinition(*copy->sourceDefinition());
            REQUIRE(roundTrippedSource);
            CHECK(QCborValue(*expectedSource).toCbor() ==
                  QCborValue(*roundTrippedSource).toCbor());
            CHECK(RS_Spline::geometryFingerprint(copy->getData()) ==
                  RS_Spline::geometryFingerprint(cacheData));
          }
        }
      }
    }
}

TEST_CASE("Multi-knot C2 rational splines preserve typed source through native file lanes",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][multi-knot][persistence]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-multi-knot-native-roundtrip");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    struct Format {
        Lane lane;
        DRW::Version version;
        const char* suffix;
        bool dwg;
    };
    const std::array<Format, 5> formats{{{Lane::Binary14, DRW::AC1014, "r14.dxf", false},
                                         {Lane::Binary2000, DRW::AC1015, "r2000.dxf", false},
                                         {Lane::Eed2000, DRW::AC1015, "r2000.dwg", true},
                                         {Lane::Binary18, DRW::AC1032, "r2018.dxf", false},
                                         {Lane::Eed18, DRW::AC1032, "r2018.dwg", true}}};
    const std::array<double, 11> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const std::array<double, 11> alternateWeightPattern{.72, 1.38, .81, 1.27, .93, 1.46, .76, 1.19, 1.08, .84, 1.31};
    const std::array<double, 11> highContrastWeightPattern{.25, 2.0, .4, 2.5, .35, 2.2, .3, 2.8, 1.7, .45, 2.4};
    const std::array<double, 11> wideRatioWeightPattern{.05, 20.0, .1, 10.0, .2, 15.0, .08, 18.0, 5.0, .12, 12.0};
    const std::array<double, 11> ratioMillionWeightPattern{1e-3, 1e3, 1e-2, 1e2, 1e-1, 10.0, 1.0, 500.0, 2e-3, 200.0, 2.0};
    LC_OffsetWorkerClient worker;
    qint64 requestId = 1;
    const int layoutProfile = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22);
    const std::array<std::vector<double>, 4> knotLayouts{{{.25, .5}, {.25, .65}, {.2, .45, .7}, {.12, .31, .58, .82}}};
    const bool fourKnotWeightProfile = layoutProfile >= 3;
    const auto& interiorKnots = knotLayouts[static_cast<std::size_t>(fourKnotWeightProfile ? 3 : layoutProfile)];
    const std::size_t targetKnotIndex =
        layoutProfile == 8 || layoutProfile == 11 || layoutProfile == 12 || layoutProfile == 16 || layoutProfile == 20  ? 0
        : layoutProfile == 6 || layoutProfile == 9 || layoutProfile == 13 || layoutProfile == 17 || layoutProfile == 21 ? 1
        : layoutProfile == 7 || layoutProfile == 10 || layoutProfile == 14 || layoutProfile == 18 || layoutProfile == 22
        ? 2
        : interiorKnots.size() - 1;
    const double targetKnot = interiorKnots[targetKnotIndex];
    const bool alternateWeights = layoutProfile == 4 || layoutProfile == 6 || layoutProfile == 7 || layoutProfile == 11;
    const bool highContrastWeights = layoutProfile == 5 || (layoutProfile >= 12 && layoutProfile <= 14);
    const bool ratioMillionWeights = layoutProfile >= 19 && layoutProfile <= 22;
    const bool wideRatioWeights = layoutProfile >= 15 && !ratioMillionWeights;
    const auto& selectedWeightPattern = alternateWeights ? alternateWeightPattern
        : highContrastWeights                            ? highContrastWeightPattern
        : ratioMillionWeights                            ? ratioMillionWeightPattern
        : wideRatioWeights                               ? wideRatioWeightPattern
                                                         : weightPattern;
    const char* weightProfileName = alternateWeights ? "alternate-weights-"
        : highContrastWeights                        ? "high-contrast-weights-"
        : ratioMillionWeights                        ? "ratio-million-weights-"
        : wideRatioWeights                           ? "wide-ratio-weights-"
                                                     : "default-weights-";

    for (const int degree : {3, 4, 5, 6}) {
        const int multiplicity = degree - 2;
        const int controlCount = degree + 1 + static_cast<int>(interiorKnots.size()) * multiplicity;
        for (const double curvatureSign : {-1.0, 1.0}) {
            CAPTURE(degree, multiplicity, curvatureSign, interiorKnots, targetKnot, weightProfileName);
            RS_SplineData sourceData{degree, false};
            const int curvatureControl = static_cast<int>(targetKnotIndex) * multiplicity + degree - 3;
            for (int i = 0; i < controlCount; ++i) {
                const double x = static_cast<double>(i);
                const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                sourceData.controlPoints.emplace_back(x, y);
                sourceData.weights.push_back(selectedWeightPattern[static_cast<std::size_t>(i) % selectedWeightPattern.size()]);
            }
            sourceData.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
            for (const double knot : interiorKnots)
                sourceData.knotslist.insert(sourceData.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
            sourceData.knotslist.insert(sourceData.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
            RS_Spline sourceCheck{nullptr, sourceData};
            REQUIRE(sourceCheck.validate());
            LC_CurveJet leftJet;
            LC_CurveJet rightJet;
            REQUIRE(sourceCheck.tryEvaluateJet(targetKnot, LC_CurveEvaluationSide::Left, leftJet));
            REQUIRE(sourceCheck.tryEvaluateJet(targetKnot, LC_CurveEvaluationSide::Right, rightJet));
            const auto curvature = [](const LC_CurveJet& jet) {
                const double speedSquared = jet.first.x * jet.first.x + jet.first.y * jet.first.y;
                return (jet.first.x * jet.second.y - jet.first.y * jet.second.x) / (speedSquared * std::sqrt(speedSquared));
            };
            const double signedDistance = 2.0 / (curvature(leftJet) + curvature(rightJet));
            REQUIRE(std::isfinite(signedDistance));
            REQUIRE(std::abs(signedDistance) > 1e-8);

            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4, false};
            if (ratioMillionWeights && targetKnotIndex < 3) {
                auto directSource = definition.source.makeEntity();
                REQUIRE(directSource);
                const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
                REQUIRE(directOptions);
                LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
                const auto direct = LC_CurveOffset::buildDirectBranches(
                    *directSource,
                    LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                    std::abs(signedDistance)),
                    *directOptions, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
                if (direct.status != LC_CurveOffsetStatus::Ok) {
                    CHECK(direct.status == LC_CurveOffsetStatus::ToleranceNotMet);
                    CHECK(direct.branches.empty());
                    return;
                }
                const auto candidate = std::find_if(
                    diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                    [targetKnot](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
                if (candidate == diagnostics.candidateBoxes.end()) {
                    SUCCEED("no cusp candidate at this target knot");
                    return;
                }
                if (candidate->kind != LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket) {
                    CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::SampledSignChange);
                    return;
                }
            }
            LC_OffsetWorkerRequest::Request request;
            request.token = {requestId++, 1, 1, 1};
            request.operation = LC_OffsetWorkerRequest::GenerateSource{definition, {}};
            std::optional<LC_OffsetWorkerClient::Outcome> outcome;
            REQUIRE(worker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
                                  [&](LC_OffsetWorkerClient::Outcome value) { outcome.emplace(std::move(value)); }));
            QElapsedTimer elapsed;
            elapsed.start();
            while (!outcome) {
                REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
                QCoreApplication::processEvents(QEventLoop::AllEvents);
                QThread::msleep(1);
            }
            REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
            REQUIRE(outcome->completed);
            REQUIRE(outcome->completed->isJoined());
            const auto& reply = outcome->completed->reply();
            REQUIRE(reply.operation == 7);
            REQUIRE(std::holds_alternative<LC_OffsetWorkerResult::Native>(reply.result));
            const auto& generated = std::get<LC_OffsetWorkerResult::Native>(reply.result);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == LC_OffsetWorkerResult::OrdinaryStatus::Complete);
            RS_SplineData cacheData;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cacheData));
            RS_Spline cacheCheck{nullptr, cacheData};
            REQUIRE(cacheCheck.validate());

            for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
                if (fileFormat.dwg)
                    continue;
#endif
                CAPTURE(fileFormat.suffix);
                xd::Definition carrier;
                carrier.source = definition;
                xd::Options encoding;
                if (fileFormat.dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                }
                else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport({std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, carrier, encoding);
                REQUIRE(tags);
                DRW_Spline raw = f::raw(1, *tags);
                raw.controllist.clear();
                for (const auto& point : cacheData.controlPoints)
                    raw.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
                raw.knotslist = cacheData.knotslist;
                raw.weightlist = cacheData.weights;
                raw.degree = cacheData.degree;
                raw.flags = 8;
                raw.m_scenario = 1;
                raw.ncontrol = static_cast<std::int32_t>(raw.controllist.size());
                raw.nknots = static_cast<std::int32_t>(raw.knotslist.size());
                raw.nfit = 0;

                std::string knotLabel;
                for (const double knot : interiorKnots)
                    knotLabel += std::to_string(static_cast<int>(std::lround(knot * 100.0))) + "-";
                const std::string fixtureName = "degree-" + std::to_string(degree) + "-knots-" + knotLabel + "target-" +
                    std::to_string(static_cast<int>(std::lround(targetKnot * 100.0))) + "-" + weightProfileName +
                    (curvatureSign < 0 ? "negative-" : "positive-");
                const auto input = directory.file(fixtureName + fileFormat.suffix);
#ifdef DWGSUPPORT
                if (fileFormat.dwg)
                    f::dwgFile(input, raw, fileFormat.version);
                else
                    f::binaryDxf(input, raw, fileFormat.version);
#else
                f::binaryDxf(input, raw, fileFormat.version);
#endif
                const auto imported = stagedImport(input, fileFormat.lane);
                REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(imported.graphic);
                CHECK(imported.admitted == 1);
                CHECK(imported.downgraded == 0);
                const auto* native = dynamic_cast<const LC_OffsetCurve*>(f::sole(*imported.graphic));
                REQUIRE(native);
                REQUIRE(native->sourceDefinition());
                const auto expected = values::encodeSourceDefinition(definition);
                const auto received = values::encodeSourceDefinition(*native->sourceDefinition());
                REQUIRE(expected);
                REQUIRE(received);
                CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
                CHECK(RS_Spline::geometryFingerprint(native->getData()) == RS_Spline::geometryFingerprint(cacheData));

                const auto output = directory.file("native-" + fixtureName + fileFormat.suffix);
                REQUIRE(lc::test::exportDrawing(*imported.graphic, output, ::format(fileFormat.lane)));
                if (fileFormat.dwg)
                    preserveTypedSourceDwg(output, "multi-knot-" + fixtureName + fileFormat.suffix);
                const auto reopened = stagedImport(output, fileFormat.lane);
                REQUIRE(reopened.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(reopened.graphic);
                CHECK(reopened.admitted == 1);
                CHECK(reopened.downgraded == 0);
                const auto* copy = dynamic_cast<const LC_OffsetCurve*>(f::sole(*reopened.graphic));
                REQUIRE(copy);
                REQUIRE(copy->sourceDefinition());
                const auto roundTripped = values::encodeSourceDefinition(*copy->sourceDefinition());
                REQUIRE(roundTripped);
                CHECK(QCborValue(*expected).toCbor() == QCborValue(*roundTripped).toCbor());
                CHECK(RS_Spline::geometryFingerprint(copy->getData()) == RS_Spline::geometryFingerprint(cacheData));
            }
        }
    }
}

TEST_CASE(
    "hyperbola import follows output topology on both sides across file lanes",
    "[lc-offsetcurve][import-session][typed-source][hyperbola][refusal]") {
  Setup setup;
  lc::test::OutputDirectory directory("offset-hyperbola-multibranch-import");
  namespace xd = LC_OffsetCurveXData;
  namespace values = LC_OffsetWorkerRequest::Values;

  const LC_OffsetSourceGeometry sourceGeometry{
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}};
  const auto side =
      GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
  const double signedDistance = side == LC_CurveOffsetSide::Left ? 1.1 : -1.1;
  CAPTURE(static_cast<int>(side), signedDistance);
  const LC_OffsetSourceDefinition definition{sourceGeometry, signedDistance,
                                             1e-4, false};
  auto source = definition.source.makeEntity();
  REQUIRE(source);
  const double magnitude = std::abs(definition.signedDistance);
  const auto options = LC_OffsetWorkerTolerance::directOptions(
                           *source, magnitude, definition.relativeTolerance)
                           .value();
  const auto generated = LC_CurveOffset::buildDirectBranches(
      *source, LC_CurveOffset::makeSideRequest(side, magnitude), options,
      LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
  const auto materialized = LC_CurveOffset::materializeBranches(
      *source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
  REQUIRE_FALSE(materialized.entities.empty());
  const bool singleCache = materialized.entities.size() == 1;
  CHECK(materialized.entities.size() ==
        (side == LC_CurveOffsetSide::Left ? std::size_t{1} : std::size_t{3}));
  const auto *firstBranch =
      dynamic_cast<const RS_Spline *>(materialized.entities.front().get());
  REQUIRE(firstBranch);
  const RS_SplineData firstBranchCache = firstBranch->getData();
  REQUIRE(firstBranch->validate());

  struct Format {
    Lane lane;
    bool dwg;
    DRW::Version version;
    const char *suffix;
  };
  const std::array<Format, 5> formats{
      {{Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
       {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
       {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
       {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
       {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
  for (const auto &format : formats) {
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

        const auto input = directory.file(std::string(side == LC_CurveOffsetSide::Left
            ? "left-" : "right-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) {
            f::dwgFile(input, cache, format.version);
            preserveTypedSourceDwg(input, std::string("hyperbola-") +
                (side == LC_CurveOffsetSide::Left ? "left-" : "right-") + format.suffix);
        }
        else f::binaryDxf(input, cache, format.version);
#else
        f::binaryDxf(input, cache, format.version);
#endif
        const auto outcome = stagedImport(input, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const auto expected = values::encodeSourceDefinition(definition);
        REQUIRE(expected);
        CHECK(outcome.admitted == (singleCache ? 1 : 0));
        CHECK(outcome.downgraded == (singleCache ? 0 : 1));
        const auto* importedEntity = f::sole(*outcome.graphic);
        REQUIRE(importedEntity);
        if (singleCache) {
            const auto* imported = dynamic_cast<const LC_OffsetCurve*>(importedEntity);
            REQUIRE(imported);
            REQUIRE(imported->sourceDefinition());
            const auto received = values::encodeSourceDefinition(*imported->sourceDefinition());
            REQUIRE(received);
            CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
            CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
                  RS_Spline::geometryFingerprint(firstBranchCache));

            const auto nativeOutput = directory.file(std::string("native-left-") +
                                                       format.suffix);
            REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                             ::format(format.lane)));
            const auto nativeRoundTrip = stagedImport(nativeOutput, format.lane);
            INFO("native hyperbola writer round-trip " << format.suffix);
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
            CHECK(QCborValue(*expected).toCbor() ==
                  QCborValue(*roundTripSource).toCbor());
            CHECK(RS_Spline::geometryFingerprint(roundTripped->getData()) ==
                  RS_Spline::geometryFingerprint(firstBranchCache));
        } else {
            const auto* fallback = dynamic_cast<const RS_Spline*>(importedEntity);
            REQUIRE(fallback);
            CHECK(dynamic_cast<const LC_OffsetCurve*>(importedEntity) == nullptr);
            CHECK(RS_Spline::geometryFingerprint(fallback->getData()) ==
                  RS_Spline::geometryFingerprint(firstBranchCache));
            const auto parsed = xd::parseAndStrip(fallback->getDrwExtData(), encoding);
            REQUIRE(parsed.status == xd::Status::Schema2);
            REQUIRE(parsed.definition);
            REQUIRE(parsed.definition->source);
            const auto received = values::encodeSourceDefinition(*parsed.definition->source);
            REQUIRE(received);
            CHECK(QCborValue(*expected).toCbor() == QCborValue(*received).toCbor());
        }
    }
}

TEST_CASE("multi-branch rational spline import refuses partial promotion on both sides",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-rational-knot-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    rational.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    rational.weights = {1, .6, 1.8, .8, 1};
    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    const double signedDistance = side == LC_CurveOffsetSide::Left ? .2 : -.2;
    CAPTURE(side, signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{rational}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const double magnitude = std::abs(signedDistance);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, magnitude, definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(side, magnitude),
                                                               options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
    auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(materialized.entities.empty());
    const bool singleCache = materialized.entities.size() == 1;
    CHECK(singleCache == (side == LC_CurveOffsetSide::Right));
    const auto* expectedSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(expectedSpline);
    const RS_SplineData expectedCache = expectedSpline->getData();
    REQUIRE(expectedSpline->validate());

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
    for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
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

        const auto input = directory.file(std::string(
            side == LC_CurveOffsetSide::Left ? "left-rational-" : "right-rational-") + suffix);
#ifdef DWGSUPPORT
        if (dwg) {
            f::dwgFile(input, cache, version);
            preserveTypedSourceDwg(input, std::string("rational-") +
                (side == LC_CurveOffsetSide::Left ? "left-" : "right-") + suffix);
        }
        else f::binaryDxf(input, cache, version);
#else
        f::binaryDxf(input, cache, version);
#endif
        const auto outcome = stagedImport(input, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == (singleCache ? 1 : 0));
        CHECK(outcome.downgraded == (singleCache ? 0 : 1));
        const auto* imported = f::sole(*outcome.graphic);
        REQUIRE(imported);
        const auto* importedOffset = dynamic_cast<const LC_OffsetCurve*>(imported);
        CHECK((importedOffset != nullptr) == singleCache);
        const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
        REQUIRE(importedSpline);
        CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
        const auto expectedSource = values::encodeSourceDefinition(definition);
        REQUIRE(expectedSource);
        std::optional<LC_OffsetSourceDefinition> actualDefinition;
        if (singleCache) {
            REQUIRE(importedOffset);
            REQUIRE(importedOffset->sourceDefinition());
            actualDefinition = *importedOffset->sourceDefinition();
        } else {
            const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
            REQUIRE(parsed.status == xd::Status::Schema2);
            REQUIRE(parsed.definition);
            REQUIRE(parsed.definition->source);
            actualDefinition = *parsed.definition->source;
        }
        const auto actualSource = values::encodeSourceDefinition(*actualDefinition);
        REQUIRE(actualSource);
        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*actualSource).toCbor());
    }
}

TEST_CASE("single-cache internal-knot rational spline imports as native offset curve",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-single-cache-rational-spline-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, .25}, {3, .25}, {4, 0}};
    rational.knotslist = {0, 0, 0, .5, 1, 1, 1};
    rational.weights = {1, .9, 1.1, 1};
    const auto side = GENERATE(LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right);
    const double signedDistance = side == LC_CurveOffsetSide::Left ? .05 : -.05;
    CAPTURE(static_cast<int>(side), signedDistance);
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{rational}, signedDistance, 1e-4, false};
    auto source = definition.source.makeEntity();
    REQUIRE(source);
    const auto options = LC_OffsetWorkerTolerance::directOptions(
        *source, std::abs(signedDistance), definition.relativeTolerance).value();
    const auto generated = LC_CurveOffset::buildDirectBranches(*source,
        LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), options,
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
    for (const auto& fileFormat : formats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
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

        const auto input = directory.file(std::string(side == LC_CurveOffsetSide::Left
            ? "single-cache-left-" : "single-cache-right-") + suffix);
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
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));
    }
}

TEST_CASE("knot-inserted rational tangent splines promote from DXF and DWG",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][rational][tangent-root][knot]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-knot-inserted-rational-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    struct Fixture {
        double insertion;
        double middleWeight;
        std::size_t multiplicity;
        double secondInsertion{};
        bool asymmetric{};
        int degree{2};
        double thirdInsertion{};
        double fourthInsertion{};
    };
    const std::array<Fixture, 37> fixtures{{
        {0.25, 0.25, 1}, {0.25, 0.5, 1}, {0.25, 2.0, 1}, {0.25, 4.0, 1},
        {0.5, 0.25, 1}, {0.5, 0.5, 1}, {0.5, 2.0, 1}, {0.5, 4.0, 1},
        {0.25, 0.25, 2}, {0.25, 0.5, 2}, {0.25, 2.0, 2}, {0.25, 4.0, 2},
        {0.5, 0.25, 2}, {0.5, 0.5, 2}, {0.5, 2.0, 2}, {0.5, 4.0, 2},
        {0.25, 0.5, 1, 0.75}, {0.25, 2.0, 1, 0.75},
        {0.75, 0.5, 1, 0.25}, {0.75, 2.0, 1, 0.25},
        {0.125, 0.25, 1, 0.625}, {0.125, 4.0, 1, 0.625},
        {0.2, 0.25, 1, 0.8}, {0.2, 4.0, 1, 0.8},
        {0.15, 0.5, 1, 0.7, true}, {0.15, 2.0, 1, 0.7, true},
        {0.3, 0.5, 1, 0.85, true}, {0.3, 2.0, 1, 0.85, true},
        {0.2, 0.75, 1, 0.7, true, 3},
        {0.2, 1.5, 1, 0.7, true, 3},
        {0.4, 0.75, 2, 0.0, true, 3},
        {0.4, 1.5, 2, 0.0, true, 3},
        {0.4, 0.75, 3, 0.0, true, 3},
        {0.4, 1.5, 3, 0.0, true, 3},
        {0.91, 0.4, 1, 0.07, true, 3, 0.37},
        {0.62, 2.5, 1, 0.16, true, 3, 0.84},
        {0.93, 0.85, 1, 0.08, true, 3, 0.72, 0.31}}};
    const auto insertKnot = [](RS_SplineData& data, double knot) {
        struct HomogeneousPoint {
            double x;
            double y;
            double weight;
        };
        const int degree = data.degree;
        const int n = static_cast<int>(data.controlPoints.size()) - 1;
        if (degree < 1 || n < degree ||
            data.weights.size() != data.controlPoints.size() ||
            data.knotslist.size() != data.controlPoints.size() + degree + 1 ||
            !std::isfinite(knot) || knot <= data.knotslist[degree] ||
            knot >= data.knotslist[n + 1]) {
            return false;
        }
        int span = degree;
        while (span < n && data.knotslist[span + 1] <= knot) ++span;
        const int multiplicity = static_cast<int>(std::count(
            data.knotslist.begin(), data.knotslist.end(), knot));
        if (multiplicity >= degree) return false;

        std::vector<HomogeneousPoint> oldPoints;
        oldPoints.reserve(data.controlPoints.size());
        for (std::size_t i = 0; i < data.controlPoints.size(); ++i) {
            const auto& point = data.controlPoints[i];
            const double weight = data.weights[i];
            if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
                !std::isfinite(weight) || weight <= 0.0) {
                return false;
            }
            oldPoints.push_back({point.x * weight, point.y * weight, weight});
        }
        std::vector<HomogeneousPoint> newPoints(data.controlPoints.size() + 1);
        for (int i = 0; i <= span - degree; ++i)
            newPoints[i] = oldPoints[i];
        for (int i = span - multiplicity; i <= n; ++i)
            newPoints[i + 1] = oldPoints[i];
        for (int i = span - degree + 1; i <= span - multiplicity; ++i) {
            const double denominator = data.knotslist[i + degree] - data.knotslist[i];
            if (denominator <= 0.0) return false;
            const double alpha = (knot - data.knotslist[i]) / denominator;
            const auto& previous = oldPoints[i - 1];
            const auto& current = oldPoints[i];
            newPoints[i] = {
                alpha * current.x + (1.0 - alpha) * previous.x,
                alpha * current.y + (1.0 - alpha) * previous.y,
                alpha * current.weight + (1.0 - alpha) * previous.weight};
        }

        data.controlPoints.clear();
        data.weights.clear();
        data.controlPoints.reserve(newPoints.size());
        data.weights.reserve(newPoints.size());
        for (const auto& point : newPoints) {
            if (!std::isfinite(point.weight) || point.weight <= 0.0) return false;
            data.controlPoints.emplace_back(point.x / point.weight,
                                            point.y / point.weight);
            data.weights.push_back(point.weight);
        }
        data.knotslist.insert(data.knotslist.begin() + span + 1, knot);
        return true;
    };
    constexpr std::array<double, 3> scales{0.5, 1.0, 2.0};
    constexpr std::array<std::pair<LC_CurveOffsetSide, double>, 6> offsets{{
        {LC_CurveOffsetSide::Left, 0.5},
        {LC_CurveOffsetSide::Left, 1.0},
        {LC_CurveOffsetSide::Left, 2.0},
        {LC_CurveOffsetSide::Right, 0.5},
        {LC_CurveOffsetSide::Right, 1.0},
        {LC_CurveOffsetSide::Right, 2.0}}};
    const std::array<std::pair<Lane, bool>, 5> lanes{{
        {Lane::Binary14, false}, {Lane::Binary2000, false}, {Lane::Eed2000, true},
        {Lane::Binary18, false}, {Lane::Eed18, true}}};
    LC_OffsetWorkerClient worker;
    qint64 requestId = 1;
    const auto runWorker = [&](req::Request request) {
        std::optional<LC_OffsetWorkerClient::Outcome> outcome;
        REQUIRE(worker.submit(request, LC_OffsetWorkerClient::Mode::Commit,
            [&](LC_OffsetWorkerClient::Outcome completed) {
                outcome.emplace(std::move(completed));
            }));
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

    for (std::size_t fixtureIndex = 0; fixtureIndex < fixtures.size(); ++fixtureIndex) {
        const auto [insertion, middleWeight, multiplicity, secondInsertion,
                    asymmetric, degree, thirdInsertion, fourthInsertion] =
            fixtures[fixtureIndex];
        for (const double scale : scales) {
        CAPTURE(fixtureIndex, insertion, middleWeight, multiplicity,
                secondInsertion, asymmetric, degree, thirdInsertion,
                fourthInsertion, scale);
        RS_SplineData sourceData{degree, false};
        RS_SplineData originalData{degree, false};
        if (degree == 3) {
            originalData.controlPoints = {{-2 * scale, 0},
                                          {-1.5 * scale, 2.25 * scale},
                                          {1.25 * scale, 2.5 * scale},
                                          {2.5 * scale, 0.75 * scale}};
            originalData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
            originalData.weights = {0.8, middleWeight, 1.35, 0.9};
        } else {
            originalData.controlPoints = asymmetric
                ? std::vector<RS_Vector>{{-2 * scale, 0},
                                        {-0.25 * scale, 2.25 * scale},
                                        {2.5 * scale, 0.75 * scale}}
                : std::vector<RS_Vector>{{-2 * scale, 0}, {0, 2 * scale},
                                         {2 * scale, 0}};
            originalData.knotslist = {0, 0, 0, 1, 1, 1};
            originalData.weights = asymmetric
                ? std::vector<double>{0.75, middleWeight, 1.25}
                : std::vector<double>{1, middleWeight, 1};
        }
        RS_Spline originalSource{nullptr, originalData};
        REQUIRE(originalSource.validate());
        sourceData = originalData;
        REQUIRE(insertKnot(sourceData, insertion));
        for (std::size_t i = 1; i < multiplicity; ++i)
            REQUIRE(insertKnot(sourceData, insertion));
        if (secondInsertion > 0.0) REQUIRE(insertKnot(sourceData, secondInsertion));
        if (thirdInsertion > 0.0) REQUIRE(insertKnot(sourceData, thirdInsertion));
        if (fourthInsertion > 0.0) REQUIRE(insertKnot(sourceData, fourthInsertion));
        RS_Spline insertedSource{nullptr, sourceData};
        REQUIRE(insertedSource.validate());
        for (const double parameter : {0.125, 0.25, 0.375, 0.4, 0.5,
                                       0.625, 0.75, 0.875, insertion,
                                       secondInsertion, thirdInsertion,
                                       fourthInsertion}) {
            LC_CurveJet insertedJet;
            LC_CurveJet originalJet;
            REQUIRE(insertedSource.tryEvaluateJet(
                parameter, LC_CurveEvaluationSide::Interior, insertedJet));
            REQUIRE(originalSource.tryEvaluateJet(
                parameter, LC_CurveEvaluationSide::Interior, originalJet));
            CHECK(insertedJet.point.distanceTo(originalJet.point) < 1e-12 * scale);
        }

        for (const auto& [side, distanceScale] : offsets) {
            CAPTURE(distanceScale);
            const double signedDistance =
                (side == LC_CurveOffsetSide::Left ? 0.05 : -0.05) *
                scale * distanceScale;
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4 * scale, false};
            auto source = definition.source.makeEntity();
            REQUIRE(source);
            const auto options = LC_OffsetWorkerTolerance::directOptions(
                *source, std::abs(signedDistance), definition.relativeTolerance);
            REQUIRE(options);
            const auto generated = LC_CurveOffset::buildDirectBranches(
                *source,
                LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
            const auto materialized = LC_CurveOffset::materializeBranches(
                *source, generated, *options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(materialized.entities.size() == 1);
            const auto* expectedSpline = dynamic_cast<const RS_Spline*>(
                materialized.entities.front().get());
            REQUIRE(expectedSpline);
            const RS_SplineData expectedCache = expectedSpline->getData();

            const auto generation = runWorker({
                {requestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
            const auto& generationReply = generation->reply();
            REQUIRE(generationReply.failure == result::Failure::None);
            REQUIRE(generationReply.operation == 7);
            REQUIRE(std::holds_alternative<result::Native>(generationReply.result));
            const auto& native = std::get<result::Native>(generationReply.result);
            REQUIRE(native.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(native.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(native.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(native.ordinary.front()));
            CHECK(RS_Spline::geometryFingerprint(
                      std::get<RS_SplineData>(native.ordinary.front())) ==
                  RS_Spline::geometryFingerprint(expectedCache));

            for (const auto& [lane, dwg] : lanes) {
#ifndef DWGSUPPORT
                if (dwg) continue;
#endif
                xd::Definition carrier;
                carrier.source = definition;
                xd::Options encoding;
                if (dwg) {
                    encoding.eed = true;
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                } else {
                    encoding.asciiDxf = false;
                }
                const auto tags = xd::forExport(
                    {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                    carrier, encoding);
                REQUIRE(tags);
                DRW_Spline cache = f::raw(1, *tags);
                cache.controllist.clear();
                cache.knotslist.clear();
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
                    std::to_string(fixtureIndex) + "-" +
                    std::to_string(scale) + "-" +
                    std::to_string(distanceScale) + "-" +
                    (side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
                    std::to_string(static_cast<int>(lane)) + (dwg ? ".dwg" : ".dxf"));
#ifdef DWGSUPPORT
                if (dwg) f::dwgFile(input, cache, lane == Lane::Eed18
                    ? DRW::AC1032 : DRW::AC1015);
                else f::binaryDxf(input, cache, lane == Lane::Binary14
                    ? DRW::AC1014 : lane == Lane::Binary2000
                    ? DRW::AC1015 : DRW::AC1032);
#else
                f::binaryDxf(input, cache, lane == Lane::Binary14
                    ? DRW::AC1014 : lane == Lane::Binary2000
                    ? DRW::AC1015 : DRW::AC1032);
#endif
                const auto outcome = stagedImport(input, lane);
                CAPTURE(fixtureIndex, insertion, middleWeight, multiplicity,
                        secondInsertion, asymmetric, degree, scale,
                        static_cast<int>(side),
                        static_cast<int>(lane));
                REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(outcome.graphic);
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
            }
        }
    }
}
}

TEST_CASE("fit-point spline-points source imports through operation-8 validation",
          "[lc-offsetcurve][import-session][typed-source][fit-points]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-fit-points-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;

    std::vector<LC_SplinePointsData> fitVariants;
    fitVariants.emplace_back(false, false);
    fitVariants.back().splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    fitVariants.emplace_back(false, false);
    fitVariants.back().splinePoints = {{0, 0}, {1, 1.5}, {2, 1.5}, {3, 0}};
    fitVariants.emplace_back(false, false);
    fitVariants.back().splinePoints = {{0, 0}, {1, 1.5}, {2, 2}, {3, 1.5}, {4, 0}};
    fitVariants.emplace_back(true, false);
    fitVariants.back().splinePoints = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    fitVariants.emplace_back(true, false);
    fitVariants.back().splinePoints = {{2, 0}, {1.4142135623730951, 1.4142135623730951},
        {0, 2}, {-1.4142135623730951, 1.4142135623730951}, {-2, 0},
        {-1.4142135623730951, -1.4142135623730951}, {0, -2},
        {1.4142135623730951, -1.4142135623730951}};
    fitVariants.emplace_back(false, false);
    fitVariants.back().splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    fitVariants.back().fitTangentsConstrained = true;
    fitVariants.back().fitTolerance = 1e-10;
    fitVariants.back().fitStartTangent = {1.0, 0.0};
    fitVariants.back().fitEndTangent = {0.0, -1.0};

    for (size_t variant = 0; variant < fitVariants.size(); ++variant) {
      std::vector<double> magnitudes{.1, .25, .4};
      if (variant == 2) magnitudes.push_back(.5);
      for (const double magnitude : magnitudes) {
      for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                            LC_CurveOffsetSide::Right}) {
        CAPTURE(variant, magnitude, side);
        const double signedDistance = side == LC_CurveOffsetSide::Left ? magnitude : -magnitude;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{fitVariants[variant]}, signedDistance, 1e-4, false};
        const bool tangentConstrained = fitVariants[variant].fitTangentsConstrained;
        LC_SplinePointsData displayedGeometry = fitVariants[variant];
        displayedGeometry.fitTangentsConstrained = false;
        auto source = LC_OffsetSourceGeometry{displayedGeometry}.makeEntity();
        REQUIRE(source);
        const auto options = LC_OffsetWorkerTolerance::directOptions(
            *source, magnitude, definition.relativeTolerance).value();
        const auto generated = LC_CurveOffset::buildDirectBranches(*source,
            LC_CurveOffset::makeSideRequest(side, magnitude), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
        auto materialized = LC_CurveOffset::materializeBranches(*source, generated, options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(materialized.entities.empty());
        const bool singleCache = !tangentConstrained && materialized.entities.size() == 1;
        const auto* expectedSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
        REQUIRE(expectedSpline);
        const RS_SplineData expectedCache = expectedSpline->getData();
        REQUIRE(expectedSpline->validate());

        for (const int format : {0, 1, 2, 3, 4}) {
            const bool dwg = format == 2 || format == 3;
            const bool r14 = format == 1;
            const bool r2000 = format == 3;
            const bool r2000Dxf = format == 4;
#ifndef DWGSUPPORT
            if (dwg) continue;
#endif
            xd::Definition carrier;
            carrier.source = definition;
            xd::Options encoding;
            if (dwg) {
                encoding.eed = true;
                if (r2000) {
                    encoding.textEncoding = xd::TextEncoding::Legacy;
                    encoding.legacyEncodedBytes = [](std::string_view text)
                        -> std::optional<std::size_t> { return text.size(); };
                } else {
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                }
            }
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

            const std::string suffix = std::to_string(variant + 3);
            const std::string extension = dwg ? ".dwg" : ".dxf";
            const std::string version = r14 ? "-r14" :
                (r2000Dxf ? "-r2000-dxf" :
                    (r2000 ? "-r2000-dwg" : (dwg ? "-dwg" : "-r2018")));
            const std::string sideName = side == LC_CurveOffsetSide::Left ? "-left" : "-right";
            const std::string distanceName = "-" +
                std::to_string(static_cast<int>(std::lround(magnitude * 100.0)));
            const auto input = directory.file("fit-points-" + suffix + sideName + distanceName + version + extension);
#ifdef DWGSUPPORT
            if (dwg) f::dwgFile(input, cache, r2000 ? DRW::AC1015 : DRW::AC1032);
            else f::binaryDxf(input, cache,
                r2000Dxf ? DRW::AC1015 : (r14 ? DRW::AC1014 : DRW::AC1032));
#else
            f::binaryDxf(input, cache,
                r2000Dxf ? DRW::AC1015 : (r14 ? DRW::AC1014 : DRW::AC1032));
#endif
            const Lane lane = dwg ? (r2000 ? Lane::Eed2000 : Lane::Eed18)
                                  : (r14 ? Lane::Binary14 :
                                      (r2000Dxf ? Lane::Binary2000 : Lane::Binary18));
            const auto outcome = stagedImport(input, lane);
            REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(outcome.graphic);
            CHECK(outcome.admitted == (singleCache ? 1 : 0));
            CHECK(outcome.downgraded == (singleCache ? 0 : 1));
            const auto* importedEntity = f::sole(*outcome.graphic);
            REQUIRE(importedEntity);
            const auto* imported = dynamic_cast<const LC_OffsetCurve*>(importedEntity);
            const RS_SplineData* importedSpline = nullptr;
            const auto checkFitMetadata = [&](const LC_OffsetSourceDefinition& received) {
                const auto* fitSource = std::get_if<LC_SplinePointsData>(
                    &received.source.value);
                REQUIRE(fitSource);
                CHECK(fitSource->fitTangentsConstrained ==
                      fitVariants[variant].fitTangentsConstrained);
                CHECK(fitSource->fitTolerance == fitVariants[variant].fitTolerance);
                CHECK(fitSource->fitStartTangent.x ==
                      fitVariants[variant].fitStartTangent.x);
                CHECK(fitSource->fitStartTangent.y ==
                      fitVariants[variant].fitStartTangent.y);
                CHECK(fitSource->fitEndTangent.x ==
                      fitVariants[variant].fitEndTangent.x);
                CHECK(fitSource->fitEndTangent.y ==
                      fitVariants[variant].fitEndTangent.y);
            };
            if (singleCache) {
                REQUIRE(imported);
                REQUIRE(imported->sourceDefinition());
                importedSpline = &imported->getData();
                checkFitMetadata(*imported->sourceDefinition());
            } else {
                CHECK_FALSE(imported);
                const auto* fallbackSpline = dynamic_cast<const RS_Spline*>(importedEntity);
                REQUIRE(fallbackSpline);
                importedSpline = &fallbackSpline->getData();
            }
            const auto expectedSource = values::encodeSourceDefinition(definition);
            auto actualSource = expectedSource;
            if (singleCache) {
                actualSource = values::encodeSourceDefinition(*imported->sourceDefinition());
            } else {
                const auto preserved = xd::parseAndStrip(importedEntity->getDrwExtData(), encoding);
                REQUIRE(preserved.status == (tangentConstrained
                    ? xd::Status::Schema3 : xd::Status::Schema2));
                REQUIRE(preserved.definition);
                REQUIRE(preserved.definition->source);
                checkFitMetadata(*preserved.definition->source);
                actualSource = values::encodeSourceDefinition(*preserved.definition->source);
            }
            REQUIRE(expectedSource);
            REQUIRE(actualSource);
            CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*actualSource).toCbor());
            CHECK(RS_Spline::geometryFingerprint(*importedSpline) ==
                  RS_Spline::geometryFingerprint(expectedCache));
            if (singleCache) {
                const auto nativeOutput = directory.file("native-fit-points-" +
                    suffix + sideName + distanceName + version + extension);
                REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput,
                                                 ::format(lane)));
                const auto nativeRoundTrip = stagedImport(nativeOutput, lane);
                INFO("native fit-point writer round-trip " << version << extension);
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
      }
    }
}

TEST_CASE("scaled translated spline caches persist through staged DXF and DWG import",
          "[lc-offsetcurve][import-session][typed-source][spline-variant][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-spline-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    rational.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    rational.weights = {1, .6, 1.8, .8, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    cubic.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    cubic.weights = {1, .7, 1.4, .9, 1.6, 1};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, 0}};
    fitPoints.fitTolerance = 1e-6;
    const std::array<LC_OffsetSourceGeometry, 3> variants{
        LC_OffsetSourceGeometry{rational}, LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{fitPoints}};
    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    constexpr std::array<double, 2> scales{1.0, 1e3};
    constexpr std::array<double, 2> translationRatios{1e6, 1e9};
    constexpr std::array<double, 4> normalizedDistances{-.4, -.1, .1, .4};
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
    const auto transform = [](LC_OffsetSourceGeometry source, const double scale,
                              const RS_Vector& translation) {
        const auto point = [&](RS_Vector& p) {
            p.x = p.x * scale + translation.x;
            p.y = p.y * scale + translation.y;
            p.z *= scale;
        };
        std::visit([&](auto& data) {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, RS_SplineData>) {
                for (auto& p : data.controlPoints) point(p);
                for (auto& p : data.fitPoints) point(p);
            } else if constexpr (std::is_same_v<T, LC_SplinePointsData>) {
                for (auto& p : data.controlPoints) point(p);
                for (auto& p : data.splinePoints) point(p);
            }
        }, source.value);
        return source;
    };
    const auto asCache = [](const req::Cutter& item) -> std::optional<RS_SplineData> {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        if (const auto* segment = std::get_if<req::Segment>(&item)) {
            RS_SplineData line{1, false};
            line.controlPoints = {segment->start, segment->end};
            line.knotslist = {0, 0, 1, 1};
            line.weights = {1, 1};
            return line;
        }
        return std::nullopt;
    };

    std::size_t generatedCells = 0;
    std::size_t admittedCells = 0;
    std::size_t refusedCells = 0;
    std::size_t importedFiles = 0;
    std::size_t promotedFiles = 0;
    std::size_t fallbackFiles = 0;
    for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
        for (const double scale : scales) {
            for (const double ratio : translationRatios) {
                const RS_Vector translation{ratio * scale, -ratio * scale};
                const auto source = transform(variants[variantIndex], scale, translation);
                REQUIRE(source.isWellFormed());
                for (const double normalizedDistance : normalizedDistances) {
                    ++generatedCells;
                    CAPTURE(variantIndex, scale, ratio, normalizedDistance);
                    const LC_OffsetSourceDefinition definition{
                        source, normalizedDistance * scale, 1e-4, false};
                    auto generatedCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
                    const auto& generatedReply = generatedCompletion->reply();
                    REQUIRE(generatedReply.failure == result::Failure::None);
                    REQUIRE(generatedReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(generatedReply.result));
                    const auto& generated = std::get<result::Native>(generatedReply.result);
                    if (generated.engineStatus != LC_CurveOffsetStatus::Ok ||
                        generated.ordinaryStatus != result::OrdinaryStatus::Complete ||
                        generated.ordinary.size() != 1) {
                        CHECK((generated.ordinary.empty() || generated.ordinary.size() > 1));
                        ++refusedCells;
                        continue;
                    }
                    auto cache = asCache(generated.ordinary.front());
                    REQUIRE(cache);
                    RS_Spline expectedSpline{nullptr, *cache};
                    REQUIRE(expectedSpline.validate());
                    const auto fingerprint = RS_Spline::geometryFingerprint(*cache);
                    auto validationCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1}, req::ValidateSourceCache{*cache, definition, {}}});
                    const auto& validationReply = validationCompletion->reply();
                    REQUIRE(validationReply.failure == result::Failure::None);
                    REQUIRE(validationReply.operation == 8);
                    REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                    const auto& validation = std::get<result::Native>(validationReply.result);
                    if (validation.refusal != LC_OffsetCurveRefusal::None || !validation.changed) {
                        CHECK_FALSE(validation.changed);
                        CHECK(RS_Spline::geometryFingerprint(*cache) == fingerprint);
                        ++refusedCells;
                        continue;
                    }
                    ++admittedCells;
                    const auto sourceEntity = source.makeEntity();
                    REQUIRE(sourceEntity);
                    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *sourceEntity);
                    REQUIRE(options);
                    const double ulp = std::max(
                        std::nextafter(std::abs(translation.x),
                                       std::numeric_limits<double>::infinity()) - std::abs(translation.x),
                        std::nextafter(std::abs(translation.y),
                                       std::numeric_limits<double>::infinity()) - std::abs(translation.y));
                    const double deviationLimit = 4.0 * options->tolerance.requestedGeometry + 64.0 * ulp;
                    const auto expectedSource = values::encodeSourceDefinition(definition);
                    REQUIRE(expectedSource);

                    for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
                        if (fileFormat.dwg) continue;
#endif
                        xd::Definition metadata;
                        metadata.source = definition;
                        xd::Options encoding;
                        if (fileFormat.dwg) {
                            encoding.eed = true;
                            if (fileFormat.version == DRW::AC1015) {
                                encoding.textEncoding = xd::TextEncoding::Legacy;
                                encoding.legacyEncodedBytes = [](std::string_view text)
                                    -> std::optional<std::size_t> { return text.size(); };
                            } else {
                                encoding.textEncoding = xd::TextEncoding::Utf16;
                            }
                        } else {
                            encoding.asciiDxf = false;
                        }
                        const auto tags = xd::forExport(
                            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                            metadata, encoding);
                        REQUIRE(tags);
                        DRW_Spline carrier = f::raw(1, *tags);
                        carrier.controllist.clear();
                        for (const auto& p : cache->controlPoints)
                            carrier.controllist.push_back(std::make_shared<DRW_Coord>(p.x, p.y, 0));
                        carrier.knotslist = cache->knotslist;
                        carrier.weightlist = cache->weights;
                        carrier.degree = cache->degree;
                        carrier.flags = 8;
                        carrier.m_scenario = 1;
                        carrier.ncontrol = carrier.controllist.size();
                        carrier.nknots = carrier.knotslist.size();
                        carrier.nfit = 0;
                        const auto input = directory.file(std::to_string(variantIndex) + "-" +
                            std::to_string(scale) + "-" + std::to_string(ratio) + "-" +
                            std::to_string(normalizedDistance) + "-" + fileFormat.suffix);
#ifdef DWGSUPPORT
                        if (fileFormat.dwg) f::dwgFile(input, carrier, fileFormat.version);
                        else f::binaryDxf(input, carrier, fileFormat.version);
#else
                        f::binaryDxf(input, carrier, fileFormat.version);
#endif
                        const auto outcome = stagedImport(input, fileFormat.lane);
                        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                        REQUIRE(outcome.graphic);
                        REQUIRE(outcome.admitted + outcome.downgraded == 1);
                        auto* imported = f::sole(*outcome.graphic);
                        REQUIRE(imported);
                        const auto* native = dynamic_cast<const LC_OffsetCurve*>(imported);
                        CHECK((native != nullptr) == (outcome.admitted == 1));
                        CHECK((native == nullptr) == (outcome.downgraded == 1));
                        std::optional<QCborArray> actualSource;
                        if (native) {
                            REQUIRE(native->sourceDefinition());
                            actualSource = values::encodeSourceDefinition(*native->sourceDefinition());
                            ++promotedFiles;
                        } else {
                            REQUIRE_FALSE(outcome.diagnostics.empty());
                            const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                            REQUIRE(parsed.status == xd::Status::Schema2);
                            REQUIRE(parsed.definition);
                            REQUIRE(parsed.definition->source);
                            actualSource = values::encodeSourceDefinition(*parsed.definition->source);
                            ++fallbackFiles;
                        }
                        REQUIRE(actualSource);
                        CHECK(QCborValue(*expectedSource).toCbor() ==
                              QCborValue(*actualSource).toCbor());
                        const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                        REQUIRE(importedSpline);
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double t = static_cast<double>(sample) / 128.0;
                            const RS_Vector expected = expectedSpline.getPointAt(t);
                            const RS_Vector actual = importedSpline->getPointAt(t);
                            REQUIRE(expected.valid);
                            REQUIRE(actual.valid);
                            CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <=
                                  deviationLimit);
                        }
                        ++importedFiles;
                    }
                }
            }
        }
    }
    CHECK(generatedCells == variants.size() * scales.size() * translationRatios.size() *
          normalizedDistances.size());
    CHECK(admittedCells + refusedCells == generatedCells);
#ifndef DWGSUPPORT
    CHECK(importedFiles == admittedCells * 3);
#else
    CHECK(importedFiles == admittedCells * formats.size());
#endif
    CHECK(promotedFiles + fallbackFiles == importedFiles);
    CHECK(promotedFiles > 0);
}

TEST_CASE("scaled translated parabola caches persist through staged DXF and DWG import",
          "[lc-offsetcurve][import-session][typed-source][parabola][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-parabola-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    // The final two fixtures use nonsingular affine maps with positive then
    // negative determinant; the last also has a tighter vertex radius.
    const std::array<LC_ParabolaData, 11> variants{
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}},
        LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}},
        LC_ParabolaData{{RS_Vector{3, -7}, RS_Vector{2.3301270189221936, 4.160254037844386},
                         RS_Vector{11.660254037844386, -2}}},
        LC_ParabolaData{{RS_Vector{4, -3}, RS_Vector{15, 3}, RS_Vector{19, -5}}},
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{7, -2}, RS_Vector{-5, 0.5}},
            {RS_Vector{-2, 9.25}, RS_Vector{-10, -6.75}}),
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{0, 0}, RS_Vector{10, 0}},
            {RS_Vector{1, 1e-6}, RS_Vector{1, -1e-6}}),
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{0, 0}, RS_Vector{10, 0}},
            {RS_Vector{1, 1e-5}, RS_Vector{1, -1e-5}}),
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{0, 0}, RS_Vector{10, 0}},
            {RS_Vector{1, 1e-4}, RS_Vector{1, -1e-4}}),
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{0, 0}, RS_Vector{10, 0}},
            {RS_Vector{1, 1e-7}, RS_Vector{1, -1e-7}}),
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 50}, RS_Vector{10, 0}}},
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 1e-14}, RS_Vector{10, 0}}}};
    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    constexpr std::array<double, 5> scales{1e-8, 1e-3, 1.0, 1e3, 1e8};
    constexpr std::array<double, 6> normalizedDistances{-3.0, -2.5, -2.0, 2.0, 2.5, 3.0};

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
    const auto transform = [](const LC_ParabolaData& source, const double scale,
                              const RS_Vector& translation) {
        auto points = source.m_controlPoints;
        for (auto& point : points) {
            point.x = point.x * scale + translation.x;
            point.y = point.y * scale + translation.y;
            point.z *= scale;
        }
        return LC_OffsetSourceGeometry{LC_ParabolaData{points}};
    };
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData line{1, false};
        line.controlPoints = {segment.start, segment.end};
        line.knotslist = {0, 0, 1, 1};
        line.weights = {1, 1};
        return line;
    };
    const auto coordinateUlp = [](const double value) {
        return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) -
               std::abs(value);
    };

    std::size_t cells = 0;
    std::size_t unrepresentableTranslatedSources = 0;
    std::size_t generatedCells = 0;
    std::size_t generationRefusedCells = 0;
    std::size_t admittedTranslatedCaches = 0;
    std::size_t refusedTranslatedCacheCells = 0;
    std::size_t validatedBranches = 0;
    std::size_t expectedValidationBranches = 0;
    std::size_t centeredCacheAdmittedCells = 0;
    std::size_t centeredCacheRefusedCells = 0;
    std::size_t importedFiles = 0;
    std::size_t promotedFiles = 0;
    std::size_t fallbackFiles = 0;
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
      libreDwgReader = QStandardPaths::findExecutable("dwgread");
    std::array<bool, 2> independentlyReadR2018Parabola{};

    for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
        const std::array<double, 2> translationRatios = variantIndex == variants.size() - 1
            ? std::array<double, 2>{0.0, 1e6}
            : std::array<double, 2>{1e6, 1e9};
        for (const double scale : scales) {
            for (const double ratio : translationRatios) {
                const RS_Vector translation{ratio * scale, -ratio * scale};
                const auto centeredSource = transform(variants[variantIndex], scale, {});
                const auto translatedSource = transform(variants[variantIndex], scale, translation);
                CAPTURE(variantIndex, scale, ratio);
                REQUIRE(centeredSource.isWellFormed());
                if (!translatedSource.isWellFormed()) {
                    CHECK(variantIndex == variants.size() - 1);
                    const LC_OffsetSourceDefinition rejected{
                        translatedSource, 0.05 * scale, 1e-4, false};
                    CHECK_FALSE(values::encodeSourceDefinition(rejected));
                    ++unrepresentableTranslatedSources;
                    continue;
                }
                for (const double normalizedDistance : normalizedDistances) {
                    ++cells;
                    CAPTURE(variantIndex, scale, ratio, normalizedDistance);
                    const double signedDistance = normalizedDistance * scale;
                    const LC_OffsetSourceDefinition centeredDefinition{
                        centeredSource, signedDistance, 1e-4, false};
                    const LC_OffsetSourceDefinition translatedDefinition{
                        translatedSource, signedDistance, 1e-4, false};

                    const auto centeredCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{centeredDefinition, {}}});
                    const auto translatedCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{translatedDefinition, {}}});
                    const auto& centeredReply = centeredCompletion->reply();
                    const auto& translatedReply = translatedCompletion->reply();
                    REQUIRE(centeredReply.failure == result::Failure::None);
                    REQUIRE(translatedReply.failure == result::Failure::None);
                    REQUIRE(centeredReply.operation == 7);
                    REQUIRE(translatedReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(centeredReply.result));
                    REQUIRE(std::holds_alternative<result::Native>(translatedReply.result));
                    const auto& centered = std::get<result::Native>(centeredReply.result);
                    const auto& translated = std::get<result::Native>(translatedReply.result);
                    const auto generated = [](const result::Native& output) {
                        return output.engineStatus == LC_CurveOffsetStatus::Ok &&
                            output.ordinaryStatus == result::OrdinaryStatus::Complete &&
                            !output.ordinary.empty();
                    };
                    const bool centeredGenerated = generated(centered);
                    const bool translatedGenerated = generated(translated);
                    CHECK(centered.engineStatus == translated.engineStatus);
                    CHECK(centered.ordinaryStatus == translated.ordinaryStatus);
                    CHECK(centered.ordinary.size() == translated.ordinary.size());
                    REQUIRE(centeredGenerated == translatedGenerated);
                    if (!centeredGenerated) {
                        CHECK(centered.ordinary.empty());
                        CHECK(translated.ordinary.empty());
                        CHECK_FALSE(centered.changed);
                        CHECK_FALSE(translated.changed);
                        ++generationRefusedCells;
                        continue;
                    }
                    ++generatedCells;
                    REQUIRE(centered.ordinary.size() == translated.ordinary.size());

                    const auto centeredEntity = centeredSource.makeEntity();
                    const auto translatedEntity = translatedSource.makeEntity();
                    REQUIRE(centeredEntity);
                    REQUIRE(translatedEntity);
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(
                        centeredDefinition, *centeredEntity);
                    const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(
                        translatedDefinition, *translatedEntity);
                    REQUIRE(centeredOptions);
                    REQUIRE(translatedOptions);
                    const double ulpAllowance = 64.0 * std::max(
                        coordinateUlp(translation.x), coordinateUlp(translation.y));
                    const double deviationLimit = 4.0 * std::max(
                        centeredOptions->tolerance.requestedGeometry,
                        translatedOptions->tolerance.requestedGeometry) + ulpAllowance;
                    std::vector<RS_Spline> centeredSplines;
                    std::vector<RS_Spline> translatedSplines;
                    for (const auto& item : centered.ordinary)
                        centeredSplines.emplace_back(nullptr, asSpline(item));
                    for (const auto& item : translated.ordinary)
                        translatedSplines.emplace_back(nullptr, asSpline(item));
                    std::vector<bool> matched(translatedSplines.size(), false);
                    const auto samples = [&](const RS_Spline& spline, const RS_Vector& offset,
                                             const int subdivisions) {
                        double first = 0.0;
                        double last = 0.0;
                        REQUIRE(spline.getParameterDomain(first, last));
                        std::vector<RS_Vector> points;
                        points.reserve(static_cast<std::size_t>(subdivisions) + 1);
                        for (int sample = 0; sample <= subdivisions; ++sample) {
                            const double fraction = static_cast<double>(sample) / subdivisions;
                            const double parameter = first + (last - first) * fraction;
                            RS_Vector point = spline.getPointAt(parameter);
                            REQUIRE(point.valid);
                            point.x -= offset.x;
                            point.y -= offset.y;
                            points.push_back(point);
                        }
                        return points;
                    };
                    const auto directedDistance = [](const std::vector<RS_Vector>& points,
                                                     const std::vector<RS_Vector>& segments) {
                        double maximum = 0.0;
                        for (const auto& point : points) {
                            double minimum = std::numeric_limits<double>::infinity();
                            for (std::size_t i = 1; i < segments.size(); ++i) {
                                const RS_Vector direction = segments[i] - segments[i - 1];
                                const RS_Vector relative = point - segments[i - 1];
                                const double lengthSquared = direction.x * direction.x +
                                                             direction.y * direction.y;
                                const double parameter = lengthSquared > 0.0
                                    ? std::clamp((relative.x * direction.x + relative.y * direction.y) /
                                                 lengthSquared, 0.0, 1.0)
                                    : 0.0;
                                const RS_Vector nearest = segments[i - 1] + direction * parameter;
                                minimum = std::min(minimum,
                                    std::hypot(point.x - nearest.x, point.y - nearest.y));
                            }
                            maximum = std::max(maximum, minimum);
                        }
                        return maximum;
                    };
                    const auto deviation = [&](const RS_Spline& local, const RS_Spline& world) {
                        const auto localChecks = samples(local, {}, 128);
                        const auto worldChecks = samples(world, translation, 128);
                        const auto localCurve = samples(local, {}, 2048);
                        const auto worldCurve = samples(world, translation, 2048);
                        return std::max(directedDistance(localChecks, worldCurve),
                                        directedDistance(worldChecks, localCurve));
                    };
                    for (const auto& local : centeredSplines) {
                        double bestDeviation = std::numeric_limits<double>::infinity();
                        std::size_t bestIndex = translatedSplines.size();
                        for (std::size_t candidate = 0; candidate < translatedSplines.size(); ++candidate) {
                            if (matched[candidate]) continue;
                            const double candidateDeviation = deviation(local, translatedSplines[candidate]);
                            if (candidateDeviation < bestDeviation) {
                                bestDeviation = candidateDeviation;
                                bestIndex = candidate;
                            }
                        }
                        REQUIRE(bestIndex < translatedSplines.size());
                        matched[bestIndex] = true;
                        CHECK(bestDeviation <= deviationLimit);
                    }

                    const auto validateEveryBranch = [&](const result::Native& generatedResult,
                                                         const LC_OffsetSourceDefinition& sourceDefinition) {
                        expectedValidationBranches += generatedResult.ordinary.size();
                        bool singleCacheAdmitted = false;
                        for (const auto& item : generatedResult.ordinary) {
                            auto cache = asSpline(item);
                            const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                            const auto validationCompletion = runWorker({
                                {nextRequestId++, 1, 1, 1},
                                req::ValidateSourceCache{cache, sourceDefinition, {}}});
                            const auto& validationReply = validationCompletion->reply();
                            REQUIRE(validationReply.failure == result::Failure::None);
                            REQUIRE(validationReply.operation == 8);
                            REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                            const auto& validation = std::get<result::Native>(validationReply.result);
                            ++validatedBranches;
                            if (validation.refusal == LC_OffsetCurveRefusal::None) {
                                CHECK(validation.changed);
                                CHECK(generatedResult.ordinary.size() == 1);
                                singleCacheAdmitted = generatedResult.ordinary.size() == 1 &&
                                    validation.changed;
                            } else {
                                CHECK_FALSE(validation.changed);
                                CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                                if (generatedResult.ordinary.size() > 1)
                                    CHECK(validation.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            }
                        }
                        return singleCacheAdmitted;
                    };
                    const bool centeredCacheAdmitted = validateEveryBranch(centered, centeredDefinition);
                    const bool translatedCacheAdmitted = validateEveryBranch(translated, translatedDefinition);
                    if (centeredCacheAdmitted) ++centeredCacheAdmittedCells;
                    else ++centeredCacheRefusedCells;
                    if (!translatedCacheAdmitted) {
                        ++refusedTranslatedCacheCells;
                        continue;
                    }
                    ++admittedTranslatedCaches;

                    const auto cache = asSpline(translated.ordinary.front());
                    RS_Spline expectedSpline{nullptr, cache};
                    REQUIRE(expectedSpline.validate());
                    const auto expectedSource = values::encodeSourceDefinition(translatedDefinition);
                    REQUIRE(expectedSource);
                    for (const auto& format : formats) {
#ifndef DWGSUPPORT
                        if (format.dwg) continue;
#endif
                        xd::Definition metadata;
                        metadata.source = translatedDefinition;
                        xd::Options encoding;
                        if (format.dwg) {
                            encoding.eed = true;
                            if (format.version == DRW::AC1015) {
                                encoding.textEncoding = xd::TextEncoding::Legacy;
                                encoding.legacyEncodedBytes = [](std::string_view text)
                                    -> std::optional<std::size_t> { return text.size(); };
                            } else {
                                encoding.textEncoding = xd::TextEncoding::Utf16;
                            }
                        } else {
                            encoding.asciiDxf = false;
                        }
                        const auto tags = xd::forExport(
                            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                            metadata, encoding);
                        REQUIRE(tags);
                        DRW_Spline carrier = f::raw(1, *tags);
                        carrier.controllist.clear();
                        for (const auto& point : cache.controlPoints)
                            carrier.controllist.push_back(
                                std::make_shared<DRW_Coord>(point.x, point.y, 0));
                        carrier.knotslist = cache.knotslist;
                        carrier.weightlist = cache.weights;
                        carrier.degree = cache.degree;
                        carrier.flags = 8;
                        carrier.m_scenario = 1;
                        carrier.ncontrol = carrier.controllist.size();
                        carrier.nknots = carrier.knotslist.size();
                        carrier.nfit = 0;
                        const auto input = directory.file(std::to_string(variantIndex) + "-" +
                            std::to_string(scale) + "-" + std::to_string(ratio) + "-" +
                            std::to_string(normalizedDistance) + "-" + format.suffix);
#ifdef DWGSUPPORT
                        if (format.dwg) f::dwgFile(input, carrier, format.version);
                        else f::binaryDxf(input, carrier, format.version);
#else
                        f::binaryDxf(input, carrier, format.version);
#endif
                        const auto outcome = stagedImport(input, format.lane);
                        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                        REQUIRE(outcome.graphic);
                        REQUIRE(outcome.admitted + outcome.downgraded == 1);
                        const auto* imported = f::sole(*outcome.graphic);
                        REQUIRE(imported);
                        const auto* native = dynamic_cast<const LC_OffsetCurve*>(imported);
                        CHECK((native != nullptr) == (outcome.admitted == 1));
                        CHECK((native == nullptr) == (outcome.downgraded == 1));
                        std::optional<QCborArray> actualSource;
                        if (native) {
                            REQUIRE(native->sourceDefinition());
                            actualSource = values::encodeSourceDefinition(*native->sourceDefinition());
                            ++promotedFiles;
                        } else {
                            REQUIRE_FALSE(outcome.diagnostics.empty());
                            const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                            REQUIRE(parsed.status == xd::Status::Schema2);
                            REQUIRE(parsed.definition);
                            REQUIRE(parsed.definition->source);
                            actualSource = values::encodeSourceDefinition(*parsed.definition->source);
                            ++fallbackFiles;
                        }
                        REQUIRE(actualSource);
                        CHECK(QCborValue(*expectedSource).toCbor() ==
                              QCborValue(*actualSource).toCbor());
                        const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                        REQUIRE(importedSpline);
#ifdef DWGSUPPORT
                        const std::size_t externalFixture = variantIndex == 0 ? 0 : 1;
                        const double externalTranslation = externalFixture == 0 ? 1e6 : 0.0;
                        if (native && externalFixture < independentlyReadR2018Parabola.size() &&
                            !independentlyReadR2018Parabola[externalFixture] &&
                            !libreDwgReader.isEmpty() && format.dwg &&
                            format.version == DRW::AC1032 && scale == 1.0 &&
                            ratio == externalTranslation &&
                            (variantIndex == 0 || variantIndex == variants.size() - 1)) {
                          const auto nativeOutput =
                              directory.file("parabola-native-r2018-" +
                                  std::to_string(externalFixture) + ".dwg");
                          REQUIRE(lc::test::exportDrawing(
                              *outcome.graphic, nativeOutput,
                              ::format(Lane::Eed18)));
                          QProcess reader;
                          reader.start(libreDwgReader,
                                       {"-O", "minJSON",
                                        lc::test::toQString(nativeOutput)});
                          REQUIRE(reader.waitForStarted());
                          REQUIRE(reader.waitForFinished(30000));
                          INFO(reader.readAllStandardError().toStdString());
                          REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                          REQUIRE(reader.exitCode() == 0);
                          const QByteArray output =
                              reader.readAllStandardOutput();
                          REQUIRE_FALSE(output.isEmpty());
                          QJsonParseError parseError;
                          const QJsonDocument document =
                              QJsonDocument::fromJson(output, &parseError);
                          REQUIRE(parseError.error == QJsonParseError::NoError);
                          REQUIRE(document.isObject());
                          const QJsonArray objects =
                              document.object().value("OBJECTS").toArray();
                          QJsonObject externalSpline;
                          for (const QJsonValue &object : objects) {
                            const QJsonObject candidate = object.toObject();
                            if (candidate.value("entity").toString() ==
                                "SPLINE") {
                              externalSpline = candidate;
                              break;
                            }
                          }
                          REQUIRE_FALSE(externalSpline.isEmpty());
                          CHECK(externalSpline.value("degree").toInt() ==
                                static_cast<int>(
                                    importedSpline->getData().degree));
                          const QJsonArray controls =
                              externalSpline.value("ctrl_pts").toArray();
                          REQUIRE(controls.size() ==
                                  static_cast<qsizetype>(
                                      importedSpline->getData()
                                          .controlPoints.size()));
                          for (qsizetype i = 0; i < controls.size(); ++i) {
                            const RS_Vector &expected =
                                importedSpline->getData()
                                    .controlPoints[static_cast<std::size_t>(i)];
                            const QJsonObject actual = controls[i].toObject();
                            CHECK(actual.value("x").toDouble() ==
                                  Catch::Approx(expected.x).margin(1e-10));
                            CHECK(actual.value("y").toDouble() ==
                                  Catch::Approx(expected.y).margin(1e-10));
                          }
                          independentlyReadR2018Parabola[externalFixture] = true;
                        }
#endif
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double parameter = static_cast<double>(sample) / 128.0;
                            const RS_Vector expected = expectedSpline.getPointAt(parameter);
                            const RS_Vector actual = importedSpline->getPointAt(parameter);
                            REQUIRE(expected.valid);
                            REQUIRE(actual.valid);
                            CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <=
                                  deviationLimit);
                        }
                        ++importedFiles;
                    }
                }
            }
        }
    }

    const std::size_t representableSources =
        variants.size() * scales.size() * 2 -
        unrepresentableTranslatedSources;
    CHECK(unrepresentableTranslatedSources > 0);
    CHECK(cells == representableSources * normalizedDistances.size());
    CHECK(generatedCells + generationRefusedCells == cells);
    CHECK(admittedTranslatedCaches + refusedTranslatedCacheCells == generatedCells);
    CHECK(centeredCacheAdmittedCells + centeredCacheRefusedCells == generatedCells);
    CHECK(validatedBranches == expectedValidationBranches);
#ifndef DWGSUPPORT
    CHECK(importedFiles == admittedTranslatedCaches * 3);
#else
    CHECK(importedFiles == admittedTranslatedCaches * formats.size());
#endif
    CHECK(promotedFiles + fallbackFiles == importedFiles);
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) {
        CHECK(independentlyReadR2018Parabola[0]);
        CHECK(independentlyReadR2018Parabola[1]);
    }
#endif
}

TEST_CASE("extreme translated parabola branches retain refusal metadata through staged import",
          "[lc-offsetcurve][import-session][typed-source][parabola][precision][focused]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-parabola-extreme-focused");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    const LC_ParabolaData base{{RS_Vector{0, 0}, RS_Vector{5, 50}, RS_Vector{10, 0}}};
    constexpr double scale = 1000.0;
    constexpr double translationRatio = 1e9;
    constexpr double normalizedDistance = -2.0;
    const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
    auto controls = base.m_controlPoints;
    for (auto& point : controls) {
        point.x = point.x * scale + translation.x;
        point.y = point.y * scale + translation.y;
    }
    const LC_OffsetSourceGeometry source{LC_ParabolaData{controls}};
    REQUIRE(source.isWellFormed());
    const LC_OffsetSourceDefinition definition{
        source, normalizedDistance * scale, 1e-4, false};
    const auto encodedDefinition = values::encodeSourceDefinition(definition);
    REQUIRE(encodedDefinition);

    LC_OffsetWorkerClient worker;
    qint64 requestId = 1;
    const auto runWorker = [&](req::Request request) {
        std::optional<LC_OffsetWorkerClient::Outcome> outcome;
        REQUIRE(worker.submit(request,
            LC_OffsetWorkerClient::Mode::Commit,
            [&](LC_OffsetWorkerClient::Outcome completed) {
                outcome.emplace(std::move(completed));
            }));
        QElapsedTimer elapsed;
        elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < LC_OffsetWorkerClient::Deadlines::commit + 5000);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
        REQUIRE(outcome->status == LC_OffsetWorkerClient::Status::Completed);
        REQUIRE(outcome->completed);
        REQUIRE(outcome->completed->isJoined());
        return std::move(outcome->completed);
    };

    auto generatedCompletion = runWorker({{requestId++, 1, 1, 1},
        req::GenerateSource{definition, {}}});
    const auto& reply = generatedCompletion->reply();
    REQUIRE(reply.failure == result::Failure::None);
    REQUIRE(reply.operation == 7);
    REQUIRE(std::holds_alternative<result::Native>(reply.result));
    const auto& generated = std::get<result::Native>(reply.result);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 3);

    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData line{1, false};
        line.controlPoints = {segment.start, segment.end};
        line.knotslist = {0, 0, 1, 1};
        line.weights = {1, 1};
        return line;
    };
    std::vector<RS_SplineData> caches;
    for (const auto& item : generated.ordinary) {
        auto cache = asSpline(item);
        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
        auto validatedCompletion = runWorker({{requestId++, 1, 1, 1},
            req::ValidateSourceCache{cache, definition, {}}});
        const auto& validatedReply = validatedCompletion->reply();
        REQUIRE(validatedReply.failure == result::Failure::None);
        REQUIRE(validatedReply.operation == 8);
        REQUIRE(std::holds_alternative<result::Native>(validatedReply.result));
        const auto& validated = std::get<result::Native>(validatedReply.result);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        CHECK_FALSE(validated.changed);
        CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
        caches.push_back(std::move(cache));
    }

    struct Format { Lane lane; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, DRW::AC1032, "r2018.dwg"}}};
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    for (std::size_t branch = 0; branch < caches.size(); ++branch) {
        RS_Spline expectedCache{nullptr, caches[branch]};
        REQUIRE(expectedCache.validate());
        for (const auto& formatLane : formats) {
            xd::Definition metadata;
            metadata.source = definition;
            xd::Options encoding;
            if (isDwg(formatLane.lane)) {
                encoding.eed = true;
                if (formatLane.version == DRW::AC1015) {
                    encoding.textEncoding = xd::TextEncoding::Legacy;
                    encoding.legacyEncodedBytes = [](std::string_view text)
                        -> std::optional<std::size_t> { return text.size(); };
                } else {
                    encoding.textEncoding = xd::TextEncoding::Utf16;
                }
            } else {
                encoding.asciiDxf = false;
            }
            const auto tags = xd::forExport(
                {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))}, metadata, encoding);
            REQUIRE(tags);
            DRW_Spline carrier = f::raw(1, *tags);
            carrier.controllist.clear();
            for (const auto& point : caches[branch].controlPoints)
                carrier.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
            carrier.knotslist = caches[branch].knotslist;
            carrier.weightlist = caches[branch].weights;
            carrier.degree = caches[branch].degree;
            carrier.flags = 8;
            carrier.m_scenario = 1;
            carrier.ncontrol = carrier.controllist.size();
            carrier.nknots = carrier.knotslist.size();
            carrier.nfit = 0;
            const auto input = directory.file(std::to_string(branch) + "-" + formatLane.suffix);
            writeInput(input, formatLane.lane, carrier);

            const auto imported = stagedImport(input, formatLane.lane);
            REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(imported.graphic);
            CHECK(imported.admitted == 0);
            REQUIRE(imported.downgraded == 1);
            const auto* entity = f::sole(*imported.graphic);
            REQUIRE(entity);
            CHECK(dynamic_cast<const LC_OffsetCurve*>(entity) == nullptr);
            const auto* importedSpline = dynamic_cast<const RS_Spline*>(entity);
            REQUIRE(importedSpline);
            for (int sample = 0; sample <= 128; ++sample) {
                const double parameter = static_cast<double>(sample) / 128.0;
                const RS_Vector expected = expectedCache.getPointAt(parameter);
                const RS_Vector actual = importedSpline->getPointAt(parameter);
                REQUIRE(expected.valid);
                REQUIRE(actual.valid);
                CHECK(expected.distanceTo(actual) <= 0.05);
            }

            CHECK_FALSE(imported.diagnostics.empty());
            const auto parsed = xd::parseAndStrip(entity->getDrwExtData(), encoding);
            REQUIRE(parsed.status == xd::Status::Schema2);
            REQUIRE(parsed.definition);
            REQUIRE(parsed.definition->source);
            const auto actualDefinition = values::encodeSourceDefinition(*parsed.definition->source);
            REQUIRE(actualDefinition);
            CHECK(QCborValue(*encodedDefinition).toCbor() ==
                  QCborValue(*actualDefinition).toCbor());

            if (!libreDwgReader.isEmpty() && isDwg(formatLane.lane)) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(input)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                const QJsonArray objects = document.object().value("OBJECTS").toArray();
                CHECK(std::any_of(objects.begin(), objects.end(), [](const QJsonValue& value) {
                    return value.toObject().value("entity").toString() == "SPLINE";
                }));
            }
        }
    }
}

TEST_CASE("scaled translated polyline caches persist through staged DXF and DWG import",
          "[lc-offsetcurve][import-session][typed-source][polyline][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-polyline-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    const double pi = std::acos(-1.0);
    RS_Polyline mixedBulgeEntity;
    mixedBulgeEntity.addVertex({0, 0}, 0.2);
    mixedBulgeEntity.addVertex({8, 0}, -0.2);
    mixedBulgeEntity.addVertex({8, 6});
    mixedBulgeEntity.addVertex({0, 6});
    mixedBulgeEntity.setClosed(true);
    mixedBulgeEntity.endPolyline();
    const auto mixedBulgeSource = LC_OffsetSourceGeometry::capture(mixedBulgeEntity);
    REQUIRE(mixedBulgeSource);
    REQUIRE(mixedBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    RS_Polyline majorMinorBulgeEntity;
    majorMinorBulgeEntity.addVertex({0, 0}, 2.0);
    majorMinorBulgeEntity.addVertex({10, 0}, -0.2);
    majorMinorBulgeEntity.addVertex({10, 10});
    majorMinorBulgeEntity.addVertex({0, 10});
    majorMinorBulgeEntity.setClosed(true);
    majorMinorBulgeEntity.endPolyline();
    const auto majorMinorBulgeSource = LC_OffsetSourceGeometry::capture(majorMinorBulgeEntity);
    REQUIRE(majorMinorBulgeSource);
    REQUIRE(majorMinorBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& majorMinorBulgeData =
        std::get<LC_OffsetPolylineData>(majorMinorBulgeSource->value);
    REQUIRE(majorMinorBulgeData.closed);
    REQUIRE(majorMinorBulgeData.segments.size() == 4);
    const auto* positiveMajorArc =
        std::get_if<RS_ArcData>(&majorMinorBulgeData.segments[0]);
    const auto* negativeMinorArc =
        std::get_if<RS_ArcData>(&majorMinorBulgeData.segments[1]);
    REQUIRE(positiveMajorArc);
    REQUIRE(negativeMinorArc);
    const auto directedSweep = [](const RS_ArcData& arc) {
        double sweep = arc.angle2 - arc.angle1;
        if (arc.reversed && sweep > 0.0) sweep -= 2.0 * std::acos(-1.0);
        if (!arc.reversed && sweep < 0.0) sweep += 2.0 * std::acos(-1.0);
        return sweep;
    };
    CHECK(directedSweep(*positiveMajorArc) > std::acos(-1.0));
    CHECK(directedSweep(*negativeMinorArc) < 0.0);
    CHECK(std::abs(directedSweep(*negativeMinorArc)) < std::acos(-1.0));
    CHECK(std::holds_alternative<RS_LineData>(majorMinorBulgeData.segments[2]));
    CHECK(std::holds_alternative<RS_LineData>(majorMinorBulgeData.segments[3]));
    RS_Polyline reversedMajorMinorBulgeEntity;
    reversedMajorMinorBulgeEntity.addVertex({0, 0});
    reversedMajorMinorBulgeEntity.addVertex({0, 10});
    reversedMajorMinorBulgeEntity.addVertex({10, 10}, 0.2);
    reversedMajorMinorBulgeEntity.addVertex({10, 0}, -2.0);
    reversedMajorMinorBulgeEntity.setClosed(true);
    reversedMajorMinorBulgeEntity.endPolyline();
    const auto reversedMajorMinorBulgeSource =
        LC_OffsetSourceGeometry::capture(reversedMajorMinorBulgeEntity);
    REQUIRE(reversedMajorMinorBulgeSource);
    REQUIRE(reversedMajorMinorBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& reversedMajorMinorBulgeData =
        std::get<LC_OffsetPolylineData>(reversedMajorMinorBulgeSource->value);
    REQUIRE(reversedMajorMinorBulgeData.closed);
    REQUIRE(reversedMajorMinorBulgeData.segments.size() == 4);
    CHECK(std::holds_alternative<RS_LineData>(reversedMajorMinorBulgeData.segments[0]));
    CHECK(std::holds_alternative<RS_LineData>(reversedMajorMinorBulgeData.segments[1]));
    const auto* reversedPositiveMinorArc =
        std::get_if<RS_ArcData>(&reversedMajorMinorBulgeData.segments[2]);
    const auto* reversedNegativeMajorArc =
        std::get_if<RS_ArcData>(&reversedMajorMinorBulgeData.segments[3]);
    REQUIRE(reversedPositiveMinorArc);
    REQUIRE(reversedNegativeMajorArc);
    CHECK(directedSweep(*reversedPositiveMinorArc) > 0.0);
    CHECK(std::abs(directedSweep(*reversedPositiveMinorArc)) < std::acos(-1.0));
    CHECK(directedSweep(*reversedNegativeMajorArc) < -std::acos(-1.0));
    RS_Polyline rejectedClosedOppositeMajorBulges;
    rejectedClosedOppositeMajorBulges.addVertex({0, 0}, 2.0);
    rejectedClosedOppositeMajorBulges.addVertex({10, 0});
    rejectedClosedOppositeMajorBulges.addVertex({10, 100}, -2.0);
    rejectedClosedOppositeMajorBulges.addVertex({0, 100});
    rejectedClosedOppositeMajorBulges.setClosed(true);
    rejectedClosedOppositeMajorBulges.endPolyline();
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(rejectedClosedOppositeMajorBulges));
    RS_Polyline oppositeMajorBulgesEntity;
    oppositeMajorBulgesEntity.addVertex({0, 0}, 2.0);
    oppositeMajorBulgesEntity.addVertex({10, 0});
    oppositeMajorBulgesEntity.addVertex({100, 100}, -2.0);
    oppositeMajorBulgesEntity.addVertex({110, 100});
    oppositeMajorBulgesEntity.addVertex({110, -100});
    oppositeMajorBulgesEntity.endPolyline();
    const auto oppositeMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(oppositeMajorBulgesEntity);
    REQUIRE(oppositeMajorBulgesSource);
    REQUIRE(oppositeMajorBulgesSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& oppositeMajorBulgesData =
        std::get<LC_OffsetPolylineData>(oppositeMajorBulgesSource->value);
    CHECK_FALSE(oppositeMajorBulgesData.closed);
    REQUIRE(oppositeMajorBulgesData.segments.size() == 4);
    const auto* firstPositiveMajor =
        std::get_if<RS_ArcData>(&oppositeMajorBulgesData.segments[0]);
    const auto* secondNegativeMajor =
        std::get_if<RS_ArcData>(&oppositeMajorBulgesData.segments[2]);
    REQUIRE(firstPositiveMajor);
    REQUIRE(secondNegativeMajor);
    CHECK(directedSweep(*firstPositiveMajor) > std::acos(-1.0));
    CHECK(directedSweep(*secondNegativeMajor) < -std::acos(-1.0));
    CHECK(firstPositiveMajor->center.distanceTo({5, -3.75}) < 1e-12);
    CHECK(secondNegativeMajor->center.distanceTo({105, 103.75}) < 1e-12);
    CHECK(firstPositiveMajor->radius == Catch::Approx(6.25));
    CHECK(secondNegativeMajor->radius == Catch::Approx(6.25));
    CHECK(std::holds_alternative<RS_LineData>(oppositeMajorBulgesData.segments[1]));
    CHECK(std::holds_alternative<RS_LineData>(oppositeMajorBulgesData.segments[3]));
    RS_Polyline unequalMajorBulgesEntity;
    unequalMajorBulgesEntity.addVertex({0, 0}, 3.0);
    unequalMajorBulgesEntity.addVertex({10, 0});
    unequalMajorBulgesEntity.addVertex({100, 100}, -2.0);
    unequalMajorBulgesEntity.addVertex({110, 100});
    unequalMajorBulgesEntity.addVertex({110, -100});
    unequalMajorBulgesEntity.endPolyline();
    const auto unequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(unequalMajorBulgesEntity);
    REQUIRE(unequalMajorBulgesSource);
    const auto& unequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(unequalMajorBulgesSource->value);
    CHECK_FALSE(unequalMajorBulgesData.closed);
    REQUIRE(unequalMajorBulgesData.segments.size() == 4);
    const auto* positiveLargerMajor =
        std::get_if<RS_ArcData>(&unequalMajorBulgesData.segments[0]);
    const auto* negativeMajor =
        std::get_if<RS_ArcData>(&unequalMajorBulgesData.segments[2]);
    REQUIRE(positiveLargerMajor);
    REQUIRE(negativeMajor);
    CHECK(directedSweep(*positiveLargerMajor) > std::acos(-1.0));
    CHECK(directedSweep(*negativeMajor) < -std::acos(-1.0));
    CHECK(positiveLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(positiveLargerMajor->center.y == Catch::Approx(-80.0 / 12.0));
    CHECK(positiveLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    RS_Polyline reversedUnequalMajorBulgesEntity;
    reversedUnequalMajorBulgesEntity.addVertex({110, -100});
    reversedUnequalMajorBulgesEntity.addVertex({110, 100}, 2.0);
    reversedUnequalMajorBulgesEntity.addVertex({100, 100});
    reversedUnequalMajorBulgesEntity.addVertex({10, 0}, -3.0);
    reversedUnequalMajorBulgesEntity.addVertex({0, 0});
    reversedUnequalMajorBulgesEntity.endPolyline();
    const auto reversedUnequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(reversedUnequalMajorBulgesEntity);
    REQUIRE(reversedUnequalMajorBulgesSource);
    const auto& reversedUnequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(reversedUnequalMajorBulgesSource->value);
    CHECK_FALSE(reversedUnequalMajorBulgesData.closed);
    REQUIRE(reversedUnequalMajorBulgesData.segments.size() == 4);
    CHECK(std::holds_alternative<RS_LineData>(reversedUnequalMajorBulgesData.segments[0]));
    const auto* reversedPositiveMajor =
        std::get_if<RS_ArcData>(&reversedUnequalMajorBulgesData.segments[1]);
    CHECK(std::holds_alternative<RS_LineData>(reversedUnequalMajorBulgesData.segments[2]));
    const auto* reversedNegativeLargerMajor =
        std::get_if<RS_ArcData>(&reversedUnequalMajorBulgesData.segments[3]);
    REQUIRE(reversedPositiveMajor);
    REQUIRE(reversedNegativeLargerMajor);
    CHECK(directedSweep(*reversedPositiveMajor) > std::acos(-1.0));
    CHECK(directedSweep(*reversedNegativeLargerMajor) < -std::acos(-1.0));
    CHECK(reversedPositiveMajor->center.x == Catch::Approx(105.0));
    CHECK(reversedPositiveMajor->center.y == Catch::Approx(103.75));
    CHECK(reversedPositiveMajor->radius == Catch::Approx(6.25));
    CHECK(reversedNegativeLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(reversedNegativeLargerMajor->center.y == Catch::Approx(-80.0 / 12.0));
    CHECK(reversedNegativeLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    RS_Polyline reflectedUnequalMajorBulgesEntity;
    reflectedUnequalMajorBulgesEntity.addVertex({0, 0}, -3.0);
    reflectedUnequalMajorBulgesEntity.addVertex({10, 0});
    reflectedUnequalMajorBulgesEntity.addVertex({100, -100}, 2.0);
    reflectedUnequalMajorBulgesEntity.addVertex({110, -100});
    reflectedUnequalMajorBulgesEntity.addVertex({110, 100});
    reflectedUnequalMajorBulgesEntity.endPolyline();
    const auto reflectedUnequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(reflectedUnequalMajorBulgesEntity);
    REQUIRE(reflectedUnequalMajorBulgesSource);
    const auto& reflectedUnequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(reflectedUnequalMajorBulgesSource->value);
    CHECK_FALSE(reflectedUnequalMajorBulgesData.closed);
    REQUIRE(reflectedUnequalMajorBulgesData.segments.size() == 4);
    const auto* negativeLargerMajor =
        std::get_if<RS_ArcData>(&reflectedUnequalMajorBulgesData.segments[0]);
    const auto* reflectedPositiveMajor =
        std::get_if<RS_ArcData>(&reflectedUnequalMajorBulgesData.segments[2]);
    REQUIRE(negativeLargerMajor);
    REQUIRE(reflectedPositiveMajor);
    CHECK(directedSweep(*negativeLargerMajor) < -std::acos(-1.0));
    CHECK(directedSweep(*reflectedPositiveMajor) > std::acos(-1.0));
    CHECK(negativeLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(negativeLargerMajor->center.y == Catch::Approx(80.0 / 12.0));
    CHECK(negativeLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    CHECK(reflectedPositiveMajor->center.x == Catch::Approx(105.0));
    CHECK(reflectedPositiveMajor->center.y == Catch::Approx(-103.75));
    CHECK(reflectedPositiveMajor->radius == Catch::Approx(6.25));
    const std::array<LC_OffsetPolylineData, 12> variants{{
        {{0, 0}, {2, 2}, false,
         {RS_ArcData{{1, 0}, 1, pi, 0, false}, RS_LineData{{2, 0}, {2, 2}}}},
        {{2, 2}, {0, 0}, false,
         {RS_LineData{{2, 2}, {2, 0}}, RS_ArcData{{1, 0}, 1, 0, pi, true}}},
        {{0, 0}, {0, 0}, true,
         {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
          RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}},
        {{2, 0}, {2, 0}, true,
         {RS_ArcData{{0, 0}, 2, 0, pi / 2, false},
          RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
          RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
          RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}},
        std::get<LC_OffsetPolylineData>(mixedBulgeSource->value),
        majorMinorBulgeData,
        reversedMajorMinorBulgeData,
        oppositeMajorBulgesData,
        unequalMajorBulgesData,
        reversedUnequalMajorBulgesData,
        reflectedUnequalMajorBulgesData,
        LC_OffsetPolylineData{{1, 0}, {1, 0}, true,
            {RS_LineData{{1, 0}, {12, 0}},
             RS_ArcData{{12, 2}, 2, 3 * pi / 2.0, 2 * pi, false},
             RS_LineData{{14, 2}, {14, 8.25}},
             RS_ArcData{{13.25, 8.25}, 0.75, 0, pi / 2.0, false},
             RS_LineData{{13.25, 9}, {1.5, 9}},
             RS_ArcData{{1.5, 7.5}, 1.5, pi / 2.0, pi, false},
             RS_LineData{{0, 7.5}, {0, 1}},
             RS_ArcData{{1, 1}, 1, pi, 3 * pi / 2.0, false}}}}};
    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    constexpr std::array<double, 4> scales{1e-3, 1.0, 1e3, 1e4};
    constexpr std::array<double, 2> translationRatios{1e4, 1e6};
    constexpr std::array<double, 4> normalizedDistances{-.25, -.1, .1, .25};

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
    const auto transform = [](LC_OffsetPolylineData data, const double scale,
                              const RS_Vector& translation) {
        const auto point = [&](RS_Vector& value) {
            value.x = value.x * scale + translation.x;
            value.y = value.y * scale + translation.y;
            value.z *= scale;
        };
        point(data.startpoint);
        point(data.endpoint);
        for (auto& segment : data.segments) {
            std::visit([&](auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, RS_LineData>) {
                    point(value.startpoint);
                    point(value.endpoint);
                } else {
                    point(value.center);
                    value.radius *= scale;
                }
            }, segment);
        }
        return data;
    };
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData line{1, false};
        line.controlPoints = {segment.start, segment.end};
        line.knotslist = {0, 0, 1, 1};
        line.weights = {1, 1};
        return line;
    };
    const auto sameBranchGeometry = [&](const req::Cutter& centered,
                                        const req::Cutter& translated,
                                        const RS_Vector& translation,
                                        const double tolerance) {
        if (centered.index() != translated.index()) return false;
        RS_Spline centeredSpline{nullptr, asSpline(centered)};
        RS_Spline translatedSpline{nullptr, asSpline(translated)};
        double centeredFirst = 0.0, centeredLast = 0.0;
        double translatedFirst = 0.0, translatedLast = 0.0;
        if (!centeredSpline.validate() || !translatedSpline.validate() ||
            !centeredSpline.getParameterDomain(centeredFirst, centeredLast) ||
            !translatedSpline.getParameterDomain(translatedFirst, translatedLast)) return false;
        constexpr std::size_t intervals = 4096;
        const auto sampleByLength = [&](const RS_Spline& spline, const double first,
                                        const double last)
            -> std::optional<std::array<RS_Vector, 513>> {
            std::array<double, intervals + 1> parameters{};
            std::array<double, intervals + 1> lengths{};
            std::array<RS_Vector, intervals + 1> points{};
            for (std::size_t i = 0; i <= intervals; ++i) {
                const double fraction = static_cast<double>(i) /
                    static_cast<double>(intervals);
                parameters[i] = first + (last - first) * fraction;
                const auto point = spline.getPointAt(parameters[i]);
                if (!point.valid) return std::nullopt;
                points[i] = {point.x, point.y};
                if (i > 0) lengths[i] = lengths[i - 1] + std::hypot(
                    points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
            }
            if (!(lengths.back() > 0.0) || !std::isfinite(lengths.back())) return std::nullopt;
            std::array<RS_Vector, 513> samples{};
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const double target = lengths.back() * static_cast<double>(i) /
                    static_cast<double>(samples.size() - 1);
                const auto upper = std::lower_bound(lengths.begin(), lengths.end(), target);
                const std::size_t high = static_cast<std::size_t>(upper - lengths.begin());
                if (high == 0) {
                    samples[i] = points.front();
                    continue;
                }
                const std::size_t low = high - 1;
                const double span = lengths[high] - lengths[low];
                const double ratio = span > 0.0 ? (target - lengths[low]) / span : 0.0;
                const double parameter = parameters[low] +
                    (parameters[high] - parameters[low]) * ratio;
                const auto point = spline.getPointAt(parameter);
                if (!point.valid) return std::nullopt;
                samples[i] = {point.x, point.y};
            }
            return samples;
        };
        const auto centeredSamples = sampleByLength(centeredSpline, centeredFirst, centeredLast);
        const auto translatedSamples = sampleByLength(
            translatedSpline, translatedFirst, translatedLast);
        if (!centeredSamples || !translatedSamples) return false;
        auto translatedLocal = *translatedSamples;
        for (RS_Vector& point : translatedLocal) {
            point.x -= translation.x;
            point.y -= translation.y;
        }
        const auto directedDistance = [](const auto& points, const auto& polyline) {
            double maximum = 0.0;
            for (const RS_Vector& point : points) {
                double nearest = std::numeric_limits<double>::infinity();
                for (std::size_t i = 1; i < polyline.size(); ++i) {
                    const RS_Vector start = polyline[i - 1];
                    const RS_Vector delta = polyline[i] - start;
                    const double lengthSquared = delta.x * delta.x + delta.y * delta.y;
                    const double fraction = lengthSquared > 0.0
                        ? std::clamp(((point.x - start.x) * delta.x +
                                      (point.y - start.y) * delta.y) / lengthSquared,
                                     0.0, 1.0)
                        : 0.0;
                    const double dx = point.x - (start.x + fraction * delta.x);
                    const double dy = point.y - (start.y + fraction * delta.y);
                    nearest = std::min(nearest, std::hypot(dx, dy));
                }
                maximum = std::max(maximum, nearest);
            }
            return maximum;
        };
        return std::max(directedDistance(*centeredSamples, translatedLocal),
                        directedDistance(translatedLocal, *centeredSamples)) <= 4.0 * tolerance;
    };

    std::size_t cells = 0;
    std::size_t generationRefusedCells = 0;
    std::size_t cacheRefusedCells = 0;
    std::size_t admittedCells = 0;
    std::size_t importedFiles = 0;
    std::size_t promotedFiles = 0;
    std::size_t fallbackFiles = 0;
    std::size_t partialCarrierCells = 0;
    for (std::size_t variant = 0; variant < variants.size(); ++variant) {
        for (const double scale : scales) {
            for (const double ratio : translationRatios) {
                const RS_Vector translation{ratio * scale, -ratio * scale};
                const LC_OffsetSourceGeometry centeredSource{
                    transform(variants[variant], scale, {})};
                const LC_OffsetSourceGeometry translatedSource{
                    transform(variants[variant], scale, translation)};
                REQUIRE(centeredSource.isWellFormed());
                REQUIRE(translatedSource.isWellFormed());
                for (const double normalizedDistance : normalizedDistances) {
                    ++cells;
                    CAPTURE(variant, scale, ratio, normalizedDistance);
                    const LC_OffsetSourceDefinition centeredDefinition{
                        centeredSource, normalizedDistance * scale, 1e-4, false};
                    const LC_OffsetSourceDefinition definition{
                        translatedSource, normalizedDistance * scale, 1e-4, false};
                    const auto centeredCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1},
                        req::GenerateSource{centeredDefinition, {}}});
                    const auto& centeredReply = centeredCompletion->reply();
                    REQUIRE(centeredReply.failure == result::Failure::None);
                    REQUIRE(centeredReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(centeredReply.result));
                    const auto& centered = std::get<result::Native>(centeredReply.result);
                    const auto centeredEntity = centeredSource.makeEntity();
                    REQUIRE(centeredEntity);
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(
                        centeredDefinition, *centeredEntity);
                    REQUIRE(centeredOptions);
                    const auto sourceEntity = translatedSource.makeEntity();
                    REQUIRE(sourceEntity);
                    const auto sourceOptions = LC_OffsetWorkerTolerance::directOptions(
                        definition, *sourceEntity);
                    REQUIRE(sourceOptions);
                    const auto generatedCompletion = runWorker({
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
                    const auto& generatedReply = generatedCompletion->reply();
                    REQUIRE(generatedReply.failure == result::Failure::None);
                    REQUIRE(generatedReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(generatedReply.result));
                    const auto& generated = std::get<result::Native>(generatedReply.result);
                    INFO("centered engine=" << (centered.engineStatus
                             ? static_cast<int>(*centered.engineStatus) : -1)
                         << " ordinary=" << static_cast<int>(centered.ordinaryStatus)
                         << " refusal=" << static_cast<int>(centered.refusal)
                         << " items=" << centered.ordinary.size()
                         << "; translated engine=" << (generated.engineStatus
                             ? static_cast<int>(*generated.engineStatus) : -1)
                         << " ordinary=" << static_cast<int>(generated.ordinaryStatus)
                         << " refusal=" << static_cast<int>(generated.refusal)
                         << " items=" << generated.ordinary.size());
                    CHECK(centered.engineStatus == generated.engineStatus);
                    CHECK(centered.ordinaryStatus == generated.ordinaryStatus);
                    CHECK(centered.ordinary.size() == generated.ordinary.size());
                    REQUIRE(centered.ordinary.size() == generated.ordinary.size());
                    std::vector<bool> matchedBranches(generated.ordinary.size(), false);
                    for (const auto& centeredBranch : centered.ordinary) {
                        bool matched = false;
                        for (std::size_t branch = 0; branch < generated.ordinary.size(); ++branch) {
                            if (matchedBranches[branch]) continue;
                            if (!sameBranchGeometry(centeredBranch, generated.ordinary[branch],
                                    translation, std::max(centeredOptions->tolerance.requestedGeometry,
                                        sourceOptions->tolerance.requestedGeometry))) continue;
                            matchedBranches[branch] = true;
                            matched = true;
                            break;
                        }
                        CHECK(matched);
                    }
                    if (generated.engineStatus != LC_CurveOffsetStatus::Ok ||
                        generated.ordinaryStatus != result::OrdinaryStatus::Complete ||
                        generated.ordinary.empty()) {
                        CHECK(generated.ordinary.empty());
                        CHECK_FALSE(generated.changed);
                        ++generationRefusedCells;
                        continue;
                    }

                    for (const auto& item : centered.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validationCompletion = runWorker({
                            {nextRequestId++, 1, 1, 1},
                            req::ValidateSourceCache{cache, centeredDefinition, {}}});
                        const auto& validationReply = validationCompletion->reply();
                        REQUIRE(validationReply.failure == result::Failure::None);
                        REQUIRE(validationReply.operation == 8);
                        REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                        const auto& validation =
                            std::get<result::Native>(validationReply.result);
                        if (centered.ordinary.size() == 1) {
                            REQUIRE(validation.refusal == LC_OffsetCurveRefusal::None);
                            REQUIRE(validation.changed);
                        } else {
                            CHECK(validation.refusal ==
                                  LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(validation.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }

                    bool admitted = false;
                    for (const auto& item : generated.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validationCompletion = runWorker({
                            {nextRequestId++, 1, 1, 1},
                            req::ValidateSourceCache{cache, definition, {}}});
                        const auto& validationReply = validationCompletion->reply();
                        REQUIRE(validationReply.failure == result::Failure::None);
                        REQUIRE(validationReply.operation == 8);
                        REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                        const auto& validation = std::get<result::Native>(validationReply.result);
                        if (generated.ordinary.size() == 1) {
                            REQUIRE(validation.refusal == LC_OffsetCurveRefusal::None);
                            REQUIRE(validation.changed);
                            admitted = true;
                        } else {
                            CHECK(validation.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(validation.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }
                    const bool partialCarrier = !admitted && generated.ordinary.size() > 1;
                    if (!admitted && !partialCarrier) {
                        ++cacheRefusedCells;
                        continue;
                    }
                    if (admitted) ++admittedCells;
                    else {
                        ++cacheRefusedCells;
                        ++partialCarrierCells;
                    }

                    const auto cache = asSpline(generated.ordinary.front());
                    RS_Spline expectedSpline{nullptr, cache};
                    REQUIRE(expectedSpline.validate());
                    const auto expectedSource = values::encodeSourceDefinition(definition);
                    REQUIRE(expectedSource);
                    for (const auto& format : formats) {
#ifndef DWGSUPPORT
                        if (format.dwg) continue;
#endif
                        xd::Definition metadata;
                        metadata.source = definition;
                        xd::Options encoding;
                        if (format.dwg) {
                            encoding.eed = true;
                            encoding.textEncoding = format.version == DRW::AC1015
                                ? xd::TextEncoding::Legacy : xd::TextEncoding::Utf16;
                            if (format.version == DRW::AC1015)
                                encoding.legacyEncodedBytes = [](std::string_view text)
                                    -> std::optional<std::size_t> { return text.size(); };
                        } else {
                            encoding.asciiDxf = false;
                        }
                        const auto tags = xd::forExport(
                            {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                            metadata, encoding);
                        REQUIRE(tags);
                        DRW_Spline carrier = f::raw(1, *tags);
                        carrier.controllist.clear();
                        for (const auto& point : cache.controlPoints)
                            carrier.controllist.push_back(
                                std::make_shared<DRW_Coord>(point.x, point.y, 0));
                        carrier.knotslist = cache.knotslist;
                        carrier.weightlist = cache.weights;
                        carrier.degree = cache.degree;
                        carrier.flags = 8;
                        carrier.m_scenario = 1;
                        carrier.ncontrol = carrier.controllist.size();
                        carrier.nknots = carrier.knotslist.size();
                        carrier.nfit = 0;
                        const auto input = directory.file(std::to_string(variant) + "-" +
                            std::to_string(scale) + "-" + std::to_string(ratio) + "-" +
                            std::to_string(normalizedDistance) + "-" + format.suffix);
#ifdef DWGSUPPORT
                        if (format.dwg) f::dwgFile(input, carrier, format.version);
                        else f::binaryDxf(input, carrier, format.version);
#else
                        f::binaryDxf(input, carrier, format.version);
#endif
                        const auto outcome = stagedImport(input, format.lane);
                        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                        REQUIRE(outcome.graphic);
                        REQUIRE(outcome.admitted + outcome.downgraded == 1);
                        const auto* imported = f::sole(*outcome.graphic);
                        REQUIRE(imported);
                        const auto* native = dynamic_cast<const LC_OffsetCurve*>(imported);
                        CHECK((native != nullptr) == admitted);
                        CHECK((native == nullptr) == !admitted);
                        CHECK(outcome.admitted == (admitted ? 1u : 0u));
                        CHECK(outcome.downgraded == (admitted ? 0u : 1u));
                        std::optional<QCborArray> actualSource;
                        if (native) {
                            REQUIRE(native->sourceDefinition());
                            actualSource = values::encodeSourceDefinition(*native->sourceDefinition());
                            ++promotedFiles;
                        } else {
                            REQUIRE_FALSE(outcome.diagnostics.empty());
                            const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                            REQUIRE(parsed.status == xd::Status::Schema2);
                            REQUIRE(parsed.definition);
                            REQUIRE(parsed.definition->source);
                            actualSource = values::encodeSourceDefinition(*parsed.definition->source);
                            ++fallbackFiles;
                        }
                        REQUIRE(actualSource);
                        CHECK(QCborValue(*expectedSource).toCbor() ==
                              QCborValue(*actualSource).toCbor());
                        const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                        REQUIRE(importedSpline);
                        CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) ==
                              RS_Spline::geometryFingerprint(cache));
                        double first = 0.0, last = 0.0;
                        double importedFirst = 0.0, importedLast = 0.0;
                        REQUIRE(expectedSpline.getParameterDomain(first, last));
                        REQUIRE(importedSpline->getParameterDomain(importedFirst, importedLast));
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double fraction = static_cast<double>(sample) / 128.0;
                            const auto expected = expectedSpline.getPointAt(first + (last - first) * fraction);
                            const auto actual = importedSpline->getPointAt(
                                importedFirst + (importedLast - importedFirst) * fraction);
                            REQUIRE(expected.valid);
                            REQUIRE(actual.valid);
                            const double coordinateMagnitude = std::max(
                                std::abs(expected.x), std::abs(expected.y));
                            const double coordinateUlp = std::nextafter(
                                coordinateMagnitude, std::numeric_limits<double>::infinity()) -
                                coordinateMagnitude;
                            CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <=
                                  4.0 * sourceOptions->tolerance.requestedGeometry +
                                  64.0 * coordinateUlp);
                        }
                        ++importedFiles;
                    }
                }
            }
        }
    }

    CHECK(cells == variants.size() * scales.size() * translationRatios.size() *
          normalizedDistances.size());
    CHECK(generationRefusedCells + cacheRefusedCells + admittedCells == cells);
#ifndef DWGSUPPORT
    CHECK(importedFiles == (admittedCells + partialCarrierCells) * 3);
    CHECK(promotedFiles == admittedCells * 3);
    CHECK(fallbackFiles == partialCarrierCells * 3);
#else
    CHECK(importedFiles == (admittedCells + partialCarrierCells) * formats.size());
    CHECK(promotedFiles == admittedCells * formats.size());
    CHECK(fallbackFiles == partialCarrierCells * formats.size());
#endif
    CHECK(promotedFiles + fallbackFiles == importedFiles);
}
