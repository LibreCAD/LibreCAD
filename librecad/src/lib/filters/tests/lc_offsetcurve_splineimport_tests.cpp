/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Spline variants and wrapped periodic caches through DXF and DWG import.

#include "lc_offsetcurve_cacheimport_fixture.h"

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

    for (const auto& fileFormat : cacheFormats) {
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
        writeInput(input, lane, cache);
        const auto outcome = stagedImport(input, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        auto* imported = dynamic_cast<LC_OffsetCurve*>(f::sole(*outcome.graphic));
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
        REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput, format(lane)));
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
        const auto encoding = cacheEncoding(dwg, version == DRW::AC1015);
        const auto cache = typedSplineCarrier(cacheData, definition, encoding);

        const auto input = directory.file(variantName +
            (side == LC_CurveOffsetSide::Left ? "-left-" : "-right-") + suffix +
            (dwg ? ".dwg" : ".dxf"));
        writeInput(input, lane, cache);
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

    for (const auto& fileFormat : cacheFormats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto encoding = cacheEncoding(dwg);
        const auto cache = typedSplineCarrier(expectedCache, definition, encoding);

        const auto input = directory.file(std::string("scale-") +
            std::to_string(scale) + "-distance-" + std::to_string(distanceFactor) +
            "-degree-" + std::to_string(degree) +
            (degree <= 3 ? (sixControlLayout ? "-six-control" : "-five-control")
                         : (sixControlLayout ? "-plus-three-control" : "-plus-two-control")) +
            (rational ? "-rational" : "-unit") +
            (side == LC_CurveOffsetSide::Left
                ? "-wrapped-left-" : "-wrapped-right-") + suffix);
        writeInput(input, lane, cache);
        if (dwg)
            preserveTypedSourceDwg(input,
                "wrapped-periodic-" + input.filename().string());
        const auto outcome = stagedImport(input, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 1);
        CHECK(outcome.downgraded == 0);
        auto* imported = dynamic_cast<LC_OffsetCurve*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        REQUIRE(imported->sourceDefinition());
        const auto expectedSource = values::encodeSourceDefinition(definition);
        const auto receivedSource = values::encodeSourceDefinition(*imported->sourceDefinition());
        REQUIRE(expectedSource); REQUIRE(receivedSource);
        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
        CHECK(RS_Spline::geometryFingerprint(imported->getData()) ==
              RS_Spline::geometryFingerprint(expectedCache));

        const auto nativeOutput = directory.file("native-" + input.filename().string());
        REQUIRE(lc::test::exportDrawing(*outcome.graphic, nativeOutput, format(lane)));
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

    for (const auto& fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        const auto encoding = cacheEncoding(fileFormat.dwg);
        const auto raw = typedSplineCarrier(carrierCache, definition, encoding);

        const auto input = directory.file(
            profileName + "-controls-" + std::to_string(controlCount) + "-scale-" +
            std::to_string(scale) + "-distance-" +
            std::to_string(distanceFactor) +
            (side == LC_CurveOffsetSide::Left ? "-left-" : "-right-") +
            fileFormat.suffix);
        writeInput(input, fileFormat.lane, raw);
        if (fileFormat.dwg)
            preserveTypedSourceDwg(input, degreeName + "-periodic-" + input.filename().string());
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

            for (const auto& format : cacheFormats) {
#ifndef DWGSUPPORT
                if (format.dwg) continue;
#endif
                const auto encoding = cacheEncoding(format.dwg);
                const auto raw = typedSplineCarrier(cache, definition, encoding);

                const std::string basename = "profile-" +
                    std::to_string(profileIndex) +
                    (signedDistance > 0 ? "-left-" : "-right-");
                const auto input = directory.file(basename + format.suffix);
                writeInput(input, format.lane, raw);
                if (format.dwg)
                    preserveTypedSourceDwg(input, "conditioned-open-" +
                        basename + format.suffix);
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
