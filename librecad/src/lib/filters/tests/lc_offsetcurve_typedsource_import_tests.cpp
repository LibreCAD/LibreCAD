/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Typed offset sources of conics and polylines through DXF and DWG save, reopen and cache promotion.

#include "lc_offsetcurve_hostilefile_fixture.h"

TEST_CASE("typed offset source survives real DXF and DWG file save reopen and second save",
          "[lc-offsetcurve][persistence][typed-source][file]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-typed-source-file-roundtrip");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    RS_SplineData splineSource{2, false};
    splineSource.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    splineSource.knotslist = {0, 0, 0, 1, 1, 1};
    splineSource.weights = {1, .7, 1};
    RS_SplineData nonuniformQuadratic{2, false};
    nonuniformQuadratic.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    nonuniformQuadratic.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    nonuniformQuadratic.weights = {1, .6, 1.8, .8, 1};
    RS_SplineData repeatedKnotCubic{3, false};
    repeatedKnotCubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    repeatedKnotCubic.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    repeatedKnotCubic.weights = {1, .7, 1.4, .9, 1.6, 1};
    RS_SplineData unweightedSpline{1, false};
    unweightedSpline.controlPoints = {{0, 0}, {1, 0}, {2, 0}};
    unweightedSpline.knotslist = {0, 0, .5, 1, 1};
    RS_SplineData rationalTangentCubic{3, false};
    rationalTangentCubic.controlPoints = {{0, 0}, {2, 3}, {6, 4}, {9, 0}};
    rationalTangentCubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    rationalTangentCubic.weights = {1.0, 0.75, 0.8, 1.0};
    rationalTangentCubic.fitTangentsConstrained = true;
    rationalTangentCubic.fitTolerance = 1e-2;
    rationalTangentCubic.fitStartTangent = {2, 3};
    rationalTangentCubic.fitEndTangent = {3, -4};
    RS_Spline rationalTangentEvaluator{nullptr, rationalTangentCubic};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(rationalTangentEvaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        rationalTangentCubic.fitPoints.push_back(jet.point);
    }
    RS_Spline rationalTangentCheck{nullptr, rationalTangentCubic};
    REQUIRE(rationalTangentCheck.fitTangentsMatchCurve());
    RS_SplineData rationalTangentQuadratic{2, false};
    rationalTangentQuadratic.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
    rationalTangentQuadratic.knotslist = {0, 0, 0, 1, 1, 1};
    rationalTangentQuadratic.weights = {1.0, 0.7, 1.0};
    rationalTangentQuadratic.fitTangentsConstrained = true;
    rationalTangentQuadratic.fitTolerance = 1e-2;
    rationalTangentQuadratic.fitStartTangent = {2, 3};
    rationalTangentQuadratic.fitEndTangent = {3, -3};
    RS_Spline rationalQuadraticEvaluator{nullptr, rationalTangentQuadratic};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(rationalQuadraticEvaluator.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        rationalTangentQuadratic.fitPoints.push_back(jet.point);
    }
    RS_Spline rationalQuadraticCheck{nullptr, rationalTangentQuadratic};
    REQUIRE(rationalQuadraticCheck.fitTangentsMatchCurve());
    RS_SplineData linearTangentSpline{1, false};
    linearTangentSpline.controlPoints = {{0, 0}, {4, 0}};
    linearTangentSpline.knotslist = {0, 0, 1, 1};
    linearTangentSpline.weights = {1.0, 0.5};
    linearTangentSpline.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
    linearTangentSpline.fitTangentsConstrained = true;
    linearTangentSpline.fitTolerance = 1e-8;
    linearTangentSpline.fitStartTangent = {1, 0};
    linearTangentSpline.fitEndTangent = {2, 0};
    RS_Spline linearTangentCheck{nullptr, linearTangentSpline};
    REQUIRE(linearTangentCheck.fitTangentsMatchCurve());
    RS_SplineData oneEndedLinearTangentSpline = linearTangentSpline;
    oneEndedLinearTangentSpline.fitEndTangent = {0, 0};
    RS_Spline oneEndedLinearTangentCheck{nullptr, oneEndedLinearTangentSpline};
    REQUIRE(oneEndedLinearTangentCheck.fitTangentsMatchCurve());
    LC_SplinePointsData tangentSplinePointsData{false, false};
    tangentSplinePointsData.splinePoints = {
        {0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    LC_SplinePoints tangentSplinePointsEntity{nullptr,
                                               tangentSplinePointsData};
    LC_CurveJet tangentPointsStart;
    LC_CurveJet tangentPointsEnd;
    REQUIRE(tangentSplinePointsEntity.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, tangentPointsStart));
    REQUIRE(tangentSplinePointsEntity.tryEvaluateJet(
        static_cast<double>(tangentSplinePointsEntity.getSegmentCount()),
        LC_CurveEvaluationSide::Left, tangentPointsEnd));
    tangentSplinePointsEntity.getData().fitTangentsConstrained = true;
    tangentSplinePointsEntity.getData().fitTolerance = 1e-7;
    tangentSplinePointsEntity.getData().fitStartTangent = tangentPointsStart.first;
    tangentSplinePointsEntity.getData().fitEndTangent = tangentPointsEnd.first;
    tangentSplinePointsData = tangentSplinePointsEntity.getData();
    REQUIRE(tangentSplinePointsEntity.fitTangentsMatchCurve());
    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30},
                                   RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setClosed(true);
    auto wrappedSpline = periodic.getData();
    wrappedSpline.weights.clear();
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const double quarterTurn = M_PI / 2.0;
    LC_OffsetPolylineData closedArcPolyline{{2, 0}, {2, 0}, true, {
        RS_ArcData{{0, 0}, 2, 0, quarterTurn, false},
        RS_ArcData{{0, 0}, 2, quarterTurn, M_PI, false},
        RS_ArcData{{0, 0}, 2, M_PI, 3 * quarterTurn, false},
        RS_ArcData{{0, 0}, 2, 3 * quarterTurn, 2 * M_PI, false}}};
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, 0.2);
    mixedBulgePolyline.addVertex({8, 0}, -0.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgePolylineSource =
        LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgePolylineSource);
    REQUIRE(mixedBulgePolylineSource->kind() ==
            LC_OffsetSourceGeometry::Kind::Polyline);
    const auto &mixedPolylineData =
        std::get<LC_OffsetPolylineData>(mixedBulgePolylineSource->value);
    REQUIRE(mixedPolylineData.closed);
    REQUIRE(mixedPolylineData.segments.size() == 4);
    REQUIRE(std::holds_alternative<RS_ArcData>(mixedPolylineData.segments[0]));
    REQUIRE(std::holds_alternative<RS_ArcData>(mixedPolylineData.segments[1]));
    REQUIRE(std::holds_alternative<RS_LineData>(mixedPolylineData.segments[2]));
    REQUIRE(std::holds_alternative<RS_LineData>(mixedPolylineData.segments[3]));
    const auto singleSpanRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 1.5 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quarticSpline = singleSpanRationalSpline(4);
    const RS_SplineData sexticSpline = singleSpanRationalSpline(6);
    const auto twoSpanRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 1; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 1);
            data.controlPoints.emplace_back(4.0 * t, 1.5 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.push_back(.5);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quarticTwoSpanSpline = twoSpanRationalSpline(4);
    const RS_SplineData sexticTwoSpanSpline = twoSpanRationalSpline(6);
    const auto nonuniformRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 2; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 2);
            data.controlPoints.emplace_back(4.0 * t, 1.5 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {.2, .7});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quarticNonuniformSpline = nonuniformRationalSpline(4);
    const RS_SplineData sexticNonuniformSpline = nonuniformRationalSpline(6);
    const auto repeatedKnotRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree + 2; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree + 2);
            data.controlPoints.emplace_back(4.0 * t, 1.5 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), 2, .4);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quarticRepeatedKnotSpline = repeatedKnotRationalSpline(4);
    const RS_SplineData sexticRepeatedKnotSpline = repeatedKnotRationalSpline(6);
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
    const RS_SplineData quarticAsymmetricSpline = asymmetricRationalSpline(4);
    const RS_SplineData sexticAsymmetricSpline = asymmetricRationalSpline(6);
    const std::array<LC_OffsetSourceGeometry, 44> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .5, 0, 1, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{1, -2}, {2, 0}, 1.4, .3, 2.3, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, 2 * M_PI, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, 0, true}},
        LC_OffsetSourceGeometry{RS_EllipseData{{-3, 1}, {2, 1}, .8, 1.8, .1, true}},
        LC_OffsetSourceGeometry{splineSource},
        LC_OffsetSourceGeometry{nonuniformQuadratic},
        LC_OffsetSourceGeometry{repeatedKnotCubic},
        LC_OffsetSourceGeometry{unweightedSpline},
        LC_OffsetSourceGeometry{rationalTangentCubic},
        LC_OffsetSourceGeometry{rationalTangentQuadratic},
        LC_OffsetSourceGeometry{linearTangentSpline},
        LC_OffsetSourceGeometry{oneEndedLinearTangentSpline},
        LC_OffsetSourceGeometry{quarticSpline},
        LC_OffsetSourceGeometry{sexticSpline},
        LC_OffsetSourceGeometry{quarticTwoSpanSpline},
        LC_OffsetSourceGeometry{sexticTwoSpanSpline},
        LC_OffsetSourceGeometry{quarticNonuniformSpline},
        LC_OffsetSourceGeometry{sexticNonuniformSpline},
        LC_OffsetSourceGeometry{quarticRepeatedKnotSpline},
        LC_OffsetSourceGeometry{sexticRepeatedKnotSpline},
        LC_OffsetSourceGeometry{quarticAsymmetricSpline},
        LC_OffsetSourceGeometry{sexticAsymmetricSpline},
        LC_OffsetSourceGeometry{wrappedSpline}, LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{tangentSplinePointsData},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{2, 1}, RS_Vector{1, 0}, RS_Vector{0, 1}}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{3, 4}, RS_Vector{-7, 9}, RS_Vector{3, 14}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, 0, 1, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 0}, false,
            {RS_LineData{{0, 0}, {2, 0}}}}},
        LC_OffsetSourceGeometry{closedArcPolyline},
        *mixedBulgePolylineSource
    };
    const auto app = std::make_shared<DRW_Variant>(1001, std::string("LibreCad"));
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
    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        const bool tangentSource = std::visit([](const auto& data) {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, RS_SplineData> ||
                          std::is_same_v<T, LC_SplinePointsData>)
                return data.fitTangentsConstrained;
            return false;
        }, sources[i].value);
        const auto expectedSchema = tangentSource ? xd::Status::Schema3
                                                  : xd::Status::Schema2;
        xd::Definition definition;
        definition.source = LC_OffsetSourceDefinition{sources[i], -.75, .00025, true};
        definition.reservedFlags = 0x10;
        definition.tail = {{1000, QStringLiteral("file roundtrip tail")}, {1070, std::int16_t{23}}};
        if (tangentSource) {
            const auto encodedSource = values::encodeSourceDefinition(*definition.source);
            REQUIRE(encodedSource);
            const auto decodedSource = values::decodeSourceDefinition(*encodedSource);
            REQUIRE(decodedSource);
        }

        const auto verify = [&](const std::filesystem::path &path, const Format& fileFormat,
                                bool secondSave) {
            CAPTURE(fileFormat.suffix);
            const auto captured = f::readCodec(path, fileFormat.dwg);
            REQUIRE(captured.splines.size() == 1);
            xd::Options options;
            if (fileFormat.dwg) {
                options.eed = true;
                options.textEncoding = xd::TextEncoding::Utf16;
            } else {
                options.asciiDxf = false;
            }
            CAPTURE(f::tagsState(captured.splines.front().extData));
            const auto parsed = xd::parseAndStrip(captured.splines.front().extData, options);
            REQUIRE(parsed.status == expectedSchema);
            REQUIRE(parsed.definition);
            REQUIRE(parsed.definition->source);
            CHECK(parsed.definition->reservedFlags == definition.reservedFlags);
            REQUIRE(parsed.definition->tail.size() == definition.tail.size());
            const auto before = values::encodeSourceDefinition(*definition.source);
            const auto after = values::encodeSourceDefinition(*parsed.definition->source);
            REQUIRE(before); REQUIRE(after);
            CHECK(QCborValue(*before).toCbor() == QCborValue(*after).toCbor());
            if (!secondSave) return;

            const auto repeat = directory.file("second-" + std::to_string(i) + "-" +
                                               fileFormat.suffix);
#ifdef DWGSUPPORT
            if (fileFormat.dwg)
                f::dwgFile(repeat, captured.splines.front(), fileFormat.version);
            else
                f::binaryDxf(repeat, captured.splines.front(), fileFormat.version);
#else
            REQUIRE_FALSE(fileFormat.dwg);
            f::binaryDxf(repeat, captured.splines.front(), fileFormat.version);
#endif
            const auto second = f::readCodec(repeat, fileFormat.dwg);
            REQUIRE(second.splines.size() == 1);
            const auto repeated = xd::parseAndStrip(second.splines.front().extData, options);
            REQUIRE(repeated.status == expectedSchema);
            REQUIRE(repeated.definition);
            REQUIRE(repeated.definition->source);
            const auto repeatedSource = values::encodeSourceDefinition(*repeated.definition->source);
            REQUIRE(repeatedSource);
            CHECK(QCborValue(*before).toCbor() == QCborValue(*repeatedSource).toCbor());

            // Keep one second-saved carrier per source family for optional
            // independent CAD inspection; default tests remain hermetic.
            constexpr std::array<std::size_t, 9> representativeSources{
                0, 5, 24, 26, 29, 38, 39, 40, 41};
            if (fileFormat.dwg &&
                std::find(representativeSources.begin(), representativeSources.end(), i) !=
                    representativeSources.end()) {
                preserveTypedSourceDwg(repeat,
                    "typed-source-" + std::to_string(i) + "-" + fileFormat.suffix);
            }
        };

        for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
            if (fileFormat.dwg) continue;
#endif
            xd::Options options;
            if (fileFormat.dwg) {
                options.eed = true;
                options.textEncoding = xd::TextEncoding::Utf16;
            }
            else options.asciiDxf = false;
            const auto tags = xd::forExport({app}, definition, options);
            REQUIRE(tags);
            if (tangentSource) {
                CAPTURE(fileFormat.suffix);
                const auto immediate = xd::parseAndStrip(*tags, options);
                CHECK(immediate.status == xd::Status::Schema3);
            }
            auto entity = f::raw(1, *tags);
            const auto path = directory.file(std::to_string(i) + "-" + fileFormat.suffix);
#ifdef DWGSUPPORT
            if (fileFormat.dwg) f::dwgFile(path, entity, fileFormat.version);
            else f::binaryDxf(path, entity, fileFormat.version);
#else
            f::binaryDxf(path, entity, fileFormat.version);
#endif
            verify(path, fileFormat, true);
        }
    }
}

TEST_CASE("noded parabola materialization preserves crossing through native DXF and DWG lanes",
          "[lc-offsetcurve][persistence][noded-materialization][file]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-noded-parabola-materialized-roundtrip");

    RS_Spline source{nullptr, RS_SplineData{2, false}};
    source.getData().controlPoints = {{-2, 4}, {0, -4}, {2, 4}};
    source.getData().weights = {1.0, 1.0, 1.0};
    source.getData().knotslist = {0, 0, 0, 1, 1, 1};
    auto options = LC_CurveOffset::makeDirectOptions(source, 1.0);
    options.nodeIntersections = true;
    const RS_Vector node{0, 1.25};
    auto output = LC_CurveOffset::createEntities(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(output.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(output.entities.size() == 3);

    RS_Graphic drawing;
    drawing.initForNewDocument();
    drawing.onLoadingCompleted();
    for (auto& entity : output.entities) {
        entity->setLayer(drawing.getActiveLayer());
        drawing.addEntity(entity.release());
    }

    struct FileLane {
        RS2::FormatType format;
        const char* suffix;
        bool dwg;
    };
    const std::array<FileLane, 5> formats{{
        {RS2::FormatDXFRW2004, "r2004.dxf", false},
        {RS2::FormatDWG2004, "r2004.dwg", true},
        {RS2::FormatDXFRW2013, "r2013.dxf", false},
        {RS2::FormatDXFRW2018, "r2018.dxf", false},
        {RS2::FormatDWG2018, "r2018.dwg", true}
    }};
    for (const auto& lane : formats) {
#ifndef DWGSUPPORT
        if (lane.dwg) continue;
#endif
        CAPTURE(lane.suffix);
        const QString path = QString::fromStdString(directory.file(lane.suffix).string());
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(drawing, path, lane.format));

        RS_Graphic reopened;
        RS_FilterDXFRW reader;
        REQUIRE(reader.fileImport(reopened, path, lane.format));
        std::vector<const RS_Spline*> splines;
        for (const RS_Entity* entity : reopened)
            if (const auto* spline = dynamic_cast<const RS_Spline*>(entity)) splines.push_back(spline);
        REQUIRE(splines.size() == 3);

        std::size_t crossingEnds = 0;
        const auto nearNode = [&](const RS_Vector& point) { return point.distanceTo(node) < 1e-8; };
        for (const RS_Spline* spline : splines) {
            crossingEnds += nearNode(spline->getStartpoint()) ? 1u : 0u;
            crossingEnds += nearNode(spline->getEndpoint()) ? 1u : 0u;
            const auto& controls = spline->getData().controlPoints;
            const std::size_t degree = static_cast<std::size_t>(spline->getDegree());
            for (std::size_t k = degree; k + degree < controls.size(); k += degree)
                crossingEnds += nearNode(controls[k]) ? 2u : 0u;
        }
        CHECK(crossingEnds == 4);
    }
}

TEST_CASE("trimmed typed-parabola geometry round-trips through native DXF and DWG lanes",
          "[lc-offsetcurve][persistence][trim][parabola][file]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-trimmed-typed-parabola-roundtrip");
    const std::array<LC_ParabolaData, 4> sources{{
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}},
        LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}},
        LC_ParabolaData{{RS_Vector{4, -3}, RS_Vector{15, 3}, RS_Vector{19, -5}}},
        LC_ParabolaData{{RS_Vector{7, -2}, RS_Vector{5, 7.25}, RS_Vector{-5, 0.5}}}
    }};
    struct FileLane {
        RS2::FormatType format;
        const char* suffix;
        bool dwg;
    };
    const std::array<FileLane, 5> formats{{
        {RS2::FormatDXFRW2004, "r2004.dxf", false},
        {RS2::FormatDWG2004, "r2004.dwg", true},
        {RS2::FormatDXFRW2013, "r2013.dxf", false},
        {RS2::FormatDXFRW2018, "r2018.dxf", false},
        {RS2::FormatDWG2018, "r2018.dwg", true}
    }};
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    std::size_t independentlyReadFiles = 0;

    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        LC_Parabola source{nullptr, sources[sourceIndex]};
        REQUIRE(source.getData().isValid());
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.25, 2.75}) {
                CAPTURE(sourceIndex, side, distance);
                auto options = LC_CurveOffset::makeOffsetOptions(source, distance);
                const auto generated = LC_CurveOffset::createEntities(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(generated.entities.empty());

                RS_Graphic drawing;
                drawing.initForNewDocument();
                drawing.onLoadingCompleted();
                std::vector<const RS_Spline*> expected;
                for (const auto& entity : generated.entities) {
                    const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                    REQUIRE(spline);
                    expected.push_back(spline);
                    auto* copy = dynamic_cast<RS_Entity*>(entity->clone());
                    REQUIRE(copy);
                    copy->setLayer(drawing.getActiveLayer());
                    drawing.addEntity(copy);
                }

                for (const auto& lane : formats) {
#ifndef DWGSUPPORT
                    if (lane.dwg) continue;
#endif
                    CAPTURE(lane.suffix);
                    const QString path = QString::fromStdString(
                        directory.file(std::to_string(sourceIndex) + "-" +
                            std::to_string(static_cast<int>(side)) + "-" +
                            std::to_string(distance) + "-" + lane.suffix).string());
                    RS_FilterDXFRW writer;
                    REQUIRE(writer.fileExport(drawing, path, lane.format));

                    RS_Graphic reopened;
                    RS_FilterDXFRW reader;
                    REQUIRE(reader.fileImport(reopened, path, lane.format));
                    std::vector<const RS_Spline*> actual;
                    for (const RS_Entity* entity : reopened)
                        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity))
                            actual.push_back(spline);
                    REQUIRE(actual.size() == expected.size());
                    for (std::size_t splineIndex = 0; splineIndex < expected.size(); ++splineIndex) {
                        for (int sample = 0; sample <= 32; ++sample) {
                            const double t = static_cast<double>(sample) / 32.0;
                            const RS_Vector before = expected[splineIndex]->getPointAt(t);
                            const RS_Vector after = actual[splineIndex]->getPointAt(t);
                            REQUIRE(before.valid);
                            REQUIRE(after.valid);
                            CHECK(before.distanceTo(after) < 1e-8);
                        }
                    }
#ifdef DWGSUPPORT
                    if (lane.format == RS2::FormatDWG2018 && !libreDwgReader.isEmpty()) {
                        QProcess reader;
                        reader.start(libreDwgReader,
                            {"-O", "minJSON", path});
                        REQUIRE(reader.waitForStarted());
                        REQUIRE(reader.waitForFinished(30000));
                        INFO(reader.readAllStandardError().toStdString());
                        REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                        REQUIRE(reader.exitCode() == 0);
                        QJsonParseError parseError;
                        const QJsonDocument document = QJsonDocument::fromJson(
                            reader.readAllStandardOutput(), &parseError);
                        REQUIRE(parseError.error == QJsonParseError::NoError);
                        REQUIRE(document.isObject());
                        std::vector<QJsonObject> externalSplines;
                        for (const QJsonValue& value : document.object()
                                 .value("OBJECTS").toArray()) {
                            const QJsonObject object = value.toObject();
                            if (object.value("entity").toString() == "SPLINE")
                                externalSplines.push_back(object);
                        }
                        REQUIRE(externalSplines.size() == expected.size());
                        for (std::size_t splineIndex = 0;
                             splineIndex < expected.size(); ++splineIndex) {
                            const auto& data = expected[splineIndex]->getData();
                            const QJsonObject& external = externalSplines[splineIndex];
                            CHECK(external.value("degree").toInt() == data.degree);
                            const QJsonArray controls = external.value("ctrl_pts").toArray();
                            REQUIRE(controls.size() == static_cast<qsizetype>(data.controlPoints.size()));
                            for (qsizetype controlIndex = 0; controlIndex < controls.size(); ++controlIndex) {
                                const RS_Vector& point = data.controlPoints[static_cast<std::size_t>(controlIndex)];
                                const QJsonObject parsed = controls[controlIndex].toObject();
                                CHECK(parsed.value("x").toDouble() == Catch::Approx(point.x).margin(1e-10));
                                CHECK(parsed.value("y").toDouble() == Catch::Approx(point.y).margin(1e-10));
                            }
                        }
                        ++independentlyReadFiles;
                    }
#endif
                }
            }
        }
    }
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) CHECK(independentlyReadFiles == 16);
#endif
}

TEST_CASE("trimmed bounded-hyperbola geometry round-trips through native file lanes",
          "[lc-offsetcurve][persistence][trim][hyperbola][file]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-trimmed-bounded-hyperbola-roundtrip");
    struct Profile {
        LC_HyperbolaData data;
        double distance;
        double scale = 1.0;
    };
    std::vector<Profile> profiles{{LC_HyperbolaData{{0, 0}, {3, 0}, 1.0, -1.5, 1.5, false}, 1.0},
                                  {LC_HyperbolaData{{0, 0}, {3, 0}, 1.0, -1.5, 1.5, false}, 4.0}};
    for (const double ratio : {.05, .2}) {
        constexpr double semiMajor = 10.0;
        const double vertexRadius = semiMajor * ratio * ratio;
        for (const bool oppositeBranch : {false, true}) {
            for (const bool reverseBounds : {false, true}) {
                const LC_HyperbolaData data{{23, -17}, {semiMajor * std::cos(.37), semiMajor * std::sin(.37)},
                    ratio, reverseBounds ? .4 : -.4, reverseBounds ? -.4 : .4, oppositeBranch};
                for (const double fraction : {.5, 1.0, 1.5})
                    profiles.push_back({data, fraction * vertexRadius});
            }
        }
    }
    const std::array<double, 3> transformedScales{{1e-3, 1.0, 1e4}};
    const std::array<RS_Vector, 3> transformedOrigins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    for (std::size_t transformIndex = 0; transformIndex < transformedScales.size(); ++transformIndex) {
        const double scale = transformedScales[transformIndex];
        const RS_Vector origin = transformedOrigins[transformIndex] * scale;
        for (const double ratio : {.05, .2}) {
            constexpr double semiMajor = 10.0;
            const double vertexRadius = semiMajor * scale * ratio * ratio;
            const LC_HyperbolaData data{origin,
                {semiMajor * scale * std::cos(.37), semiMajor * scale * std::sin(.37)},
                ratio, -.4, .4, false};
            for (const double fraction : {.5, 1.0, 1.5})
                profiles.push_back({data, fraction * vertexRadius, scale});
        }
    }
    struct FileLane {
        RS2::FormatType format;
        const char* suffix;
        bool dwg;
    };
    const std::array<FileLane, 5> formats{{
        {RS2::FormatDXFRW2004, "r2004.dxf", false},
        {RS2::FormatDWG2004, "r2004.dwg", true},
        {RS2::FormatDXFRW2013, "r2013.dxf", false},
        {RS2::FormatDXFRW2018, "r2018.dxf", false},
        {RS2::FormatDWG2018, "r2018.dwg", true}
    }};
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    std::size_t independentlyReadFiles = 0;

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        const auto& profile = profiles[profileIndex];
        LC_Hyperbola source{nullptr, profile.data};
        REQUIRE(source.isValid());
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            const double distance = profile.distance;
            CAPTURE(profileIndex, profile.scale, profile.data.ratio, profile.data.reversed,
                    profile.data.angle1, profile.data.angle2, side, distance);
            auto options = LC_CurveOffset::makeOffsetOptions(source, distance);
            const auto generated = LC_CurveOffset::createEntities(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(generated.entities.empty());

            RS_Graphic drawing;
            drawing.initForNewDocument();
            drawing.onLoadingCompleted();
            std::vector<const RS_Spline*> expected;
            for (const auto& entity : generated.entities) {
                const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                REQUIRE(spline);
                expected.push_back(spline);
                auto* copy = entity->clone();
                REQUIRE(copy);
                copy->setLayer(drawing.getActiveLayer());
                drawing.addEntity(copy);
            }

            for (const auto& lane : formats) {
#ifndef DWGSUPPORT
                if (lane.dwg) continue;
#endif
                CAPTURE(lane.suffix);
                const QString path = QString::fromStdString(directory.file(
                    std::to_string(profileIndex) + "-" + std::to_string(static_cast<int>(side)) + "-" +
                    lane.suffix).string());
                RS_FilterDXFRW writer;
                REQUIRE(writer.fileExport(drawing, path, lane.format));

                RS_Graphic reopened;
                RS_FilterDXFRW reader;
                REQUIRE(reader.fileImport(reopened, path, lane.format));
                std::vector<const RS_Spline*> actual;
                for (const RS_Entity* entity : reopened)
                    if (const auto* spline = dynamic_cast<const RS_Spline*>(entity))
                        actual.push_back(spline);
                REQUIRE(actual.size() == expected.size());
                for (std::size_t splineIndex = 0; splineIndex < expected.size(); ++splineIndex) {
                    for (int sample = 0; sample <= 32; ++sample) {
                        const double t = static_cast<double>(sample) / 32.0;
                        const RS_Vector before = expected[splineIndex]->getPointAt(t);
                        const RS_Vector after = actual[splineIndex]->getPointAt(t);
                        REQUIRE(before.valid);
                        REQUIRE(after.valid);
                        const double coordinateScale = std::max({1.0, std::abs(before.x), std::abs(before.y),
                                                                 std::abs(after.x), std::abs(after.y)});
                        const double roundTripTolerance = std::max(
                            1e-8 * profile.scale,
                            64.0 * std::numeric_limits<double>::epsilon() * coordinateScale);
                        CHECK(before.distanceTo(after) < roundTripTolerance);
                    }
                }
#ifdef DWGSUPPORT
                if (lane.format == RS2::FormatDWG2018 && !libreDwgReader.isEmpty()) {
                    QProcess process;
                    process.start(libreDwgReader, {"-O", "minJSON", path});
                    REQUIRE(process.waitForStarted());
                    REQUIRE(process.waitForFinished(30000));
                    INFO(process.readAllStandardError().toStdString());
                    REQUIRE(process.exitStatus() == QProcess::NormalExit);
                    REQUIRE(process.exitCode() == 0);
                    QJsonParseError parseError;
                    const QJsonDocument document = QJsonDocument::fromJson(
                        process.readAllStandardOutput(), &parseError);
                    REQUIRE(parseError.error == QJsonParseError::NoError);
                    REQUIRE(document.isObject());
                    std::vector<QJsonObject> externalSplines;
                    for (const QJsonValue& value : document.object()
                             .value("OBJECTS").toArray()) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() == "SPLINE")
                            externalSplines.push_back(object);
                    }
                    REQUIRE(externalSplines.size() == expected.size());
                    for (std::size_t splineIndex = 0;
                         splineIndex < expected.size(); ++splineIndex) {
                        const auto& data = expected[splineIndex]->getData();
                        const QJsonObject& external = externalSplines[splineIndex];
                        CHECK(external.value("degree").toInt() == data.degree);
                        const QJsonArray controls = external.value("ctrl_pts").toArray();
                        REQUIRE(controls.size() == static_cast<qsizetype>(data.controlPoints.size()));
                        for (qsizetype controlIndex = 0; controlIndex < controls.size(); ++controlIndex) {
                            const RS_Vector& point = data.controlPoints[static_cast<std::size_t>(controlIndex)];
                            const QJsonObject parsed = controls[controlIndex].toObject();
                            CHECK(parsed.value("x").toDouble() == Catch::Approx(point.x).margin(1e-10));
                            CHECK(parsed.value("y").toDouble() == Catch::Approx(point.y).margin(1e-10));
                        }
                    }
                    ++independentlyReadFiles;
                }
#endif
            }
        }
    }
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) CHECK(independentlyReadFiles == profiles.size() * 2);
#endif
}

TEST_CASE("trimmed spline-points geometry round-trips through native file lanes",
          "[lc-offsetcurve][persistence][trim][spline-points][fit-points][tangents][stationary][file]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-trimmed-fit-point-tangent-roundtrip");
    LC_SplinePointsData sourceData{false, false};
    sourceData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    sourceData.fitTangentsConstrained = true;
    sourceData.fitTolerance = 1e-10;
    LC_SplinePoints source{nullptr, sourceData};
    LC_CurveJet start;
    LC_CurveJet end;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
    REQUIRE(source.tryEvaluateJet(static_cast<double>(source.getSegmentCount()),
                                  LC_CurveEvaluationSide::Left, end));
    source.getData().fitStartTangent = start.first;
    source.getData().fitEndTangent = end.first;
    REQUIRE(source.fitTangentsMatchCurve());
    std::array<LC_SplinePointsData, 10> profiles;
    profiles[0] = source.getData();
    LC_SplinePoints reversed{nullptr, profiles[0]};
    reversed.revertDirection();
    REQUIRE(reversed.fitTangentsMatchCurve());
    profiles[1] = reversed.getData();
    LC_SplinePoints affine{nullptr, profiles[0]};
    affine.scale({0, 0}, {1.5, 0.75});
    REQUIRE(affine.fitTangentsMatchCurve());
    profiles[2] = affine.getData();
    profiles[3] = LC_SplinePointsData{false, false};
    profiles[3].useControlPoints = true;
    profiles[3].controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}};
    profiles[4] = LC_SplinePointsData{false, false};
    profiles[4].useControlPoints = true;
    profiles[4].controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                                 {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    profiles[5] = LC_SplinePointsData{false, false};
    profiles[5].useControlPoints = true;
    profiles[5].controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                                 {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    profiles[6] = LC_SplinePointsData{false, false};
    profiles[6].useControlPoints = true;
    profiles[6].controlPoints = {{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[7] = LC_SplinePointsData{false, false};
    profiles[7].useControlPoints = true;
    profiles[7].controlPoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}};
    profiles[8] = LC_SplinePointsData{false, false};
    profiles[8].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[9] = LC_SplinePointsData{false, false};
    profiles[9].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}};

    struct FileLane {
        RS2::FormatType format;
        const char* suffix;
        bool dwg;
    };
    const std::array<FileLane, 5> formats{{
        {RS2::FormatDXFRW2004, "r2004.dxf", false},
        {RS2::FormatDWG2004, "r2004.dwg", true},
        {RS2::FormatDXFRW2013, "r2013.dxf", false},
        {RS2::FormatDXFRW2018, "r2018.dxf", false},
        {RS2::FormatDWG2018, "r2018.dwg", true}
    }};
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    std::size_t independentlyReadFiles = 0;

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints profile{nullptr, profiles[profileIndex]};
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.2, 0.5}) {
                CAPTURE(side, distance);
                const auto options = LC_CurveOffset::makeOffsetOptions(profile, distance);
                const auto generated = LC_CurveOffset::createEntities(
                    profile, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(generated.entities.empty());

                RS_Graphic drawing;
                drawing.initForNewDocument();
                drawing.onLoadingCompleted();
                std::vector<const RS_Entity*> expected;
                for (const auto& entity : generated.entities) {
                    REQUIRE((dynamic_cast<const RS_Spline*>(entity.get()) != nullptr ||
                             dynamic_cast<const RS_Polyline*>(entity.get()) != nullptr ||
                             dynamic_cast<const RS_Line*>(entity.get()) != nullptr));
                    expected.push_back(entity.get());
                    auto* copy = entity->clone();
                    REQUIRE(copy);
                    copy->setLayer(drawing.getActiveLayer());
                    drawing.addEntity(copy);
                }

            for (const auto& lane : formats) {
#ifndef DWGSUPPORT
                if (lane.dwg) continue;
#endif
                CAPTURE(lane.suffix);
                const QString path = QString::fromStdString(directory.file(
                    std::to_string(profileIndex) + "-" +
                    std::to_string(static_cast<int>(side)) + "-" +
                    std::to_string(distance) + "-" + lane.suffix).string());
                RS_FilterDXFRW writer;
                REQUIRE(writer.fileExport(drawing, path, lane.format));

                RS_Graphic reopened;
                RS_FilterDXFRW reader;
                REQUIRE(reader.fileImport(reopened, path, lane.format));
                std::vector<const RS_Entity*> actual;
                for (const RS_Entity* entity : reopened)
                    if (dynamic_cast<const RS_Spline*>(entity) != nullptr ||
                        dynamic_cast<const RS_Polyline*>(entity) != nullptr ||
                        dynamic_cast<const RS_Line*>(entity) != nullptr)
                        actual.push_back(entity);
                REQUIRE(actual.size() == expected.size());
                for (std::size_t splineIndex = 0; splineIndex < expected.size(); ++splineIndex) {
                    const RS_Entity* beforeEntity = expected[splineIndex];
                    const RS_Entity* afterEntity = actual[splineIndex];
                    REQUIRE(beforeEntity->rtti() == afterEntity->rtti());
                    if (const auto* beforeSpline = dynamic_cast<const RS_Spline*>(beforeEntity)) {
                        const auto* afterSpline = dynamic_cast<const RS_Spline*>(afterEntity);
                        REQUIRE(afterSpline);
                        for (int sample = 0; sample <= 32; ++sample) {
                            const double t = static_cast<double>(sample) / 32.0;
                            const RS_Vector p0 = beforeSpline->getPointAt(t);
                            const RS_Vector p1 = afterSpline->getPointAt(t);
                            REQUIRE(p0.valid);
                            REQUIRE(p1.valid);
                            CHECK(p0.distanceTo(p1) < 1e-8);
                        }
                    } else if (const auto* beforePolyline = dynamic_cast<const RS_Polyline*>(beforeEntity)) {
                        const auto* afterPolyline = dynamic_cast<const RS_Polyline*>(afterEntity);
                        REQUIRE(beforePolyline);
                        REQUIRE(afterPolyline);
                        CHECK(beforePolyline->isClosed() == afterPolyline->isClosed());
                        const QList<RS_Vector> beforeVertices = beforePolyline->getVertexes();
                        const QList<RS_Vector> afterVertices = afterPolyline->getVertexes();
                        REQUIRE(beforeVertices.size() == afterVertices.size());
                        for (qsizetype vertex = 0; vertex < beforeVertices.size(); ++vertex) {
                            CHECK(beforeVertices[vertex].distanceTo(afterVertices[vertex]) < 1e-8);
                        }
                        const QList<RS_Entity*>& beforeSegments = beforePolyline->getEntityList();
                        const QList<RS_Entity*>& afterSegments = afterPolyline->getEntityList();
                        REQUIRE(beforeSegments.size() == afterSegments.size());
                        for (qsizetype segment = 0; segment < beforeSegments.size(); ++segment) {
                            CHECK(beforeSegments[segment]->rtti() == afterSegments[segment]->rtti());
                            CHECK(beforeSegments[segment]->getStartpoint().distanceTo(
                                      afterSegments[segment]->getStartpoint()) < 1e-8);
                            CHECK(beforeSegments[segment]->getEndpoint().distanceTo(
                                      afterSegments[segment]->getEndpoint()) < 1e-8);
                            if (const auto* beforeArc = dynamic_cast<const RS_Arc*>(beforeSegments[segment])) {
                                const auto* afterArc = dynamic_cast<const RS_Arc*>(afterSegments[segment]);
                                REQUIRE(afterArc);
                                CHECK(beforeArc->getBulge() == Catch::Approx(afterArc->getBulge()).margin(1e-10));
                            }
                        }
                    } else {
                        const auto* beforeLine = dynamic_cast<const RS_Line*>(beforeEntity);
                        const auto* afterLine = dynamic_cast<const RS_Line*>(afterEntity);
                        REQUIRE(beforeLine);
                        REQUIRE(afterLine);
                        CHECK(beforeLine->getStartpoint().distanceTo(afterLine->getStartpoint()) < 1e-8);
                        CHECK(beforeLine->getEndpoint().distanceTo(afterLine->getEndpoint()) < 1e-8);
                    }
                }
#ifdef DWGSUPPORT
                if (lane.format == RS2::FormatDWG2018 && !libreDwgReader.isEmpty()) {
                    QProcess process;
                    process.start(libreDwgReader, {"-O", "minJSON", path});
                    REQUIRE(process.waitForStarted());
                    REQUIRE(process.waitForFinished(30000));
                    INFO(process.readAllStandardError().toStdString());
                    REQUIRE(process.exitStatus() == QProcess::NormalExit);
                    REQUIRE(process.exitCode() == 0);
                    QJsonParseError parseError;
                    const QJsonDocument document = QJsonDocument::fromJson(
                        process.readAllStandardOutput(), &parseError);
                    REQUIRE(parseError.error == QJsonParseError::NoError);
                    REQUIRE(document.isObject());
                    std::vector<QJsonObject> externalSplines;
                    std::vector<QJsonObject> externalLines;
                    std::vector<QJsonObject> externalPolylines;
                    for (const QJsonValue& value : document.object()
                             .value("OBJECTS").toArray()) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() == "SPLINE")
                            externalSplines.push_back(object);
                        else if (object.value("entity").toString() == "LINE")
                            externalLines.push_back(object);
                        else if (object.value("entity").toString() == "LWPOLYLINE" ||
                                 object.value("entity").toString() == "POLYLINE")
                            externalPolylines.push_back(object);
                    }
                    const std::size_t expectedSplineCount = static_cast<std::size_t>(std::count_if(
                        expected.begin(), expected.end(), [](const auto* entity) {
                            return dynamic_cast<const RS_Spline*>(entity) != nullptr;
                        }));
                    const std::size_t expectedLineCount = static_cast<std::size_t>(std::count_if(
                        expected.begin(), expected.end(), [](const auto* entity) {
                            return dynamic_cast<const RS_Line*>(entity) != nullptr;
                        }));
                    const std::size_t expectedPolylineCount = expected.size() - expectedSplineCount - expectedLineCount;
                    REQUIRE(externalSplines.size() == expectedSplineCount);
                    REQUIRE(externalLines.size() == expectedLineCount);
                    REQUIRE(externalPolylines.size() == expectedPolylineCount);
                    std::size_t externalSplineIndex = 0;
                    std::size_t externalLineIndex = 0;
                    for (const auto* expectedEntity : expected) {
                        const auto* expectedSpline = dynamic_cast<const RS_Spline*>(expectedEntity);
                        if (expectedSpline != nullptr) {
                            const auto& data = expectedSpline->getData();
                            const QJsonObject& external = externalSplines[externalSplineIndex++];
                            CHECK(external.value("degree").toInt() == data.degree);
                            const QJsonArray controls = external.value("ctrl_pts").toArray();
                            REQUIRE(controls.size() == static_cast<qsizetype>(data.controlPoints.size()));
                            for (qsizetype controlIndex = 0; controlIndex < controls.size(); ++controlIndex) {
                                const RS_Vector& point = data.controlPoints[static_cast<std::size_t>(controlIndex)];
                                const QJsonObject parsed = controls[controlIndex].toObject();
                                CHECK(parsed.value("x").toDouble() == Catch::Approx(point.x).margin(1e-10));
                                CHECK(parsed.value("y").toDouble() == Catch::Approx(point.y).margin(1e-10));
                            }
                        } else if (const auto* expectedLine = dynamic_cast<const RS_Line*>(expectedEntity)) {
                            const QJsonObject& external = externalLines[externalLineIndex++];
                            const QJsonArray start = external.value("start").toArray();
                            const QJsonArray end = external.value("end").toArray();
                            REQUIRE(start.size() == 3);
                            REQUIRE(end.size() == 3);
                            const RS_Vector expectedStart = expectedLine->getStartpoint();
                            const RS_Vector expectedEnd = expectedLine->getEndpoint();
                            CHECK(start[0].toDouble() == Catch::Approx(expectedStart.x).margin(1e-10));
                            CHECK(start[1].toDouble() == Catch::Approx(expectedStart.y).margin(1e-10));
                            CHECK(start[2].toDouble() == Catch::Approx(expectedStart.z).margin(1e-10));
                            CHECK(end[0].toDouble() == Catch::Approx(expectedEnd.x).margin(1e-10));
                            CHECK(end[1].toDouble() == Catch::Approx(expectedEnd.y).margin(1e-10));
                            CHECK(end[2].toDouble() == Catch::Approx(expectedEnd.z).margin(1e-10));
                        }
                    }
                    ++independentlyReadFiles;
                }
#endif
                }
            }
        }
    }
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) CHECK(independentlyReadFiles == 40);
#endif
}

TEST_CASE("ODA-round-tripped typed-source DWGs retain all modeled source families",
          "[lc-offsetcurve][persistence][typed-source][external][oda]") {
    Setup setup;
#ifndef DWGSUPPORT
    SKIP("requires DWGSUPPORT to read the original EED fixtures");
#endif

    const auto fixtureRoot = std::filesystem::path(__FILE__).parent_path() /
        "testdata" / "offsetcurve_independent" / "oda_typed_source";
    const char* sourceOverride = std::getenv("LIBRECAD_TYPED_SOURCE_DWG_DIR");
    const char* dxfOverride = std::getenv("LIBRECAD_TYPED_SOURCE_ODA_DXF_DIR");
    const auto sourceDirectory = sourceOverride != nullptr && *sourceOverride != '\0'
        ? std::filesystem::path(sourceOverride) : fixtureRoot / "dwg";
    const auto directory = dxfOverride != nullptr && *dxfOverride != '\0'
        ? std::filesystem::path(dxfOverride) : fixtureRoot / "dxf";

    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    using Kind = LC_OffsetSourceGeometry::Kind;
    struct Representative {
        std::size_t sourceIndex;
        Kind kind;
    };
    constexpr std::array<Representative, 9> representatives{{
        {0, Kind::Ellipse}, {5, Kind::Spline}, {14, Kind::SplinePoints},
        {16, Kind::Parabola}, {19, Kind::BoundedHyperbola}, {28, Kind::Line},
        {29, Kind::Arc}, {30, Kind::Circle}, {31, Kind::Polyline}}};

    for (const auto& representative : representatives) {
        CAPTURE(representative.sourceIndex, static_cast<int>(representative.kind));
        for (const char* release : {"r2000", "r2018"}) {
            CAPTURE(release);
            const auto sourcePath = sourceDirectory /
                ("typed-source-" + std::to_string(representative.sourceIndex) + "-" +
                 release + ".dwg");
            const auto path = directory /
                ("typed-source-" + std::to_string(representative.sourceIndex) + "-" +
                 release + ".dxf");
            REQUIRE(std::filesystem::is_regular_file(sourcePath));
            REQUIRE(std::filesystem::is_regular_file(path));
            const auto originalDrawing = f::readCodec(sourcePath, true);
            REQUIRE(originalDrawing.splines.size() == 1);
            const auto drawing = f::readCodec(path, false);
            REQUIRE(drawing.splines.size() == 1);
            xd::Options sourceEncoding;
            sourceEncoding.eed = true;
            sourceEncoding.textEncoding = xd::TextEncoding::Utf16;
            const auto original = xd::parseAndStrip(
                originalDrawing.splines.front().extData, sourceEncoding);
            REQUIRE(original.status == xd::Status::Schema2);
            REQUIRE(original.definition);
            REQUIRE(original.definition->source);
            xd::Options dxfEncoding;
            dxfEncoding.asciiDxf = true;
            const auto converted = xd::parseAndStrip(
                drawing.splines.front().extData, dxfEncoding);
            REQUIRE(converted.status == xd::Status::Schema2);
            REQUIRE(converted.definition);
            REQUIRE(converted.definition->source);
            CHECK(converted.definition->source->source.kind() == representative.kind);
            CHECK(converted.definition->source->isWellFormed());
            const auto originalSource = values::encodeSourceDefinition(*original.definition->source);
            const auto convertedSource = values::encodeSourceDefinition(*converted.definition->source);
            REQUIRE(originalSource);
            REQUIRE(convertedSource);
            CHECK(QCborValue(*originalSource).toCbor() ==
                  QCborValue(*convertedSource).toCbor());
            CHECK(converted.definition->reservedFlags == original.definition->reservedFlags);
            REQUIRE(converted.definition->tail.size() == original.definition->tail.size());
            REQUIRE(original.remaining);
            REQUIRE(converted.remaining);
            CHECK(f::tagsState(*converted.remaining) == f::tagsState(*original.remaining));

            const auto imported = stagedImport(path, Lane::Binary18);
            REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(imported.graphic);
            CHECK(imported.admitted == 0);
            CHECK(imported.downgraded == 1);
            auto* fallback = f::sole(*imported.graphic);
            REQUIRE(fallback);
            const auto retained = xd::parseAndStrip(fallback->getDrwExtData(), dxfEncoding);
            REQUIRE(retained.status == xd::Status::Schema2);
            REQUIRE(retained.definition);
            REQUIRE(retained.definition->source);
            const auto retainedSource = values::encodeSourceDefinition(
                *retained.definition->source);
            REQUIRE(retainedSource);
            CHECK(QCborValue(*originalSource).toCbor() ==
                  QCborValue(*retainedSource).toCbor());
        }
    }
}

TEST_CASE("ODA all-family DWG audit preserves typed sources and carrier geometry",
          "[lc-offsetcurve][persistence][typed-source][external][oda][all-family]") {
#ifndef DWGSUPPORT
    SKIP("requires DWGSUPPORT to read the original DWGs");
#else
    const char* dwgDir = std::getenv("LIBRECAD_ALL_FAMILY_ODA_DWG_DIR");
    const char* dxfDir = std::getenv("LIBRECAD_ALL_FAMILY_ODA_DXF_DIR");
    if ((!dwgDir || !*dwgDir) && (!dxfDir || !*dxfDir))
        SKIP("set both all-family ODA fixture directories");
    REQUIRE(dwgDir); REQUIRE(*dwgDir);
    REQUIRE(dxfDir); REQUIRE(*dxfDir);
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    constexpr auto kinds = LC_OffsetSourceGeometry::SupportedKinds;
    using SplineArray = std::array<const DRW_Spline*, kinds.size()>;
    for (const char* release : {"r2000", "r2004", "r2007", "r2010", "r2013", "r2018"}) {
        CAPTURE(release);
        const std::string base = std::string("offset-source-picker-all-families-") + release;
        const auto dwgPath = std::filesystem::path(dwgDir) / (base + ".dwg");
        const auto dxfPath = std::filesystem::path(dxfDir) / (base + ".dxf");
        REQUIRE(std::filesystem::is_regular_file(dwgPath));
        REQUIRE(std::filesystem::is_regular_file(dxfPath));
        const auto original = f::readCodec(dwgPath, true);
        const auto converted = f::readCodec(dxfPath);
        xd::Options dwgOptions;
        dwgOptions.eed = true;
        dwgOptions.textEncoding = (std::string(release) == "r2000" || std::string(release) == "r2004")
            ? xd::TextEncoding::Legacy : xd::TextEncoding::Utf16;
        dwgOptions.legacyEncodedBytes = [](std::string_view text) -> std::optional<std::size_t> {
            if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x80; }))
                return std::nullopt;
            return text.size();
        };
        xd::Options dxfOptions;
        dxfOptions.asciiDxf = true;
        SplineArray before{}, after{};
        const auto collect = [&](const auto& splines, const xd::Options& options, SplineArray& result) {
            for (const auto& spline : splines) {
                if (f::markerCount(spline.extData) == 0) continue;
                const auto parsed = xd::parseAndStrip(spline.extData, options);
                REQUIRE(parsed.status == xd::Status::Schema2);
                REQUIRE(parsed.definition);
                REQUIRE(parsed.definition->source);
                const auto it = std::find(kinds.begin(), kinds.end(), parsed.definition->source->source.kind());
                REQUIRE(it != kinds.end());
                const auto index = static_cast<std::size_t>(std::distance(kinds.begin(), it));
                REQUIRE(result[index] == nullptr);
                result[index] = &spline;
            }
            REQUIRE(std::all_of(result.begin(), result.end(), [](const auto* value) { return value != nullptr; }));
        };
        collect(original.splines, dwgOptions, before);
        collect(converted.splines, dxfOptions, after);
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            CAPTURE(i);
            const auto source = xd::parseAndStrip(before[i]->extData, dwgOptions);
            const auto output = xd::parseAndStrip(after[i]->extData, dxfOptions);
            REQUIRE(source.definition); REQUIRE(source.definition->source);
            REQUIRE(output.definition); REQUIRE(output.definition->source);
            const auto a = values::encodeSourceDefinition(*source.definition->source);
            const auto b = values::encodeSourceDefinition(*output.definition->source);
            REQUIRE(a); REQUIRE(b);
            CHECK(QCborValue(*a).toCbor() == QCborValue(*b).toCbor());
            CHECK(source.definition->reservedFlags == 0x10);
            CHECK(source.definition->reservedFlags == output.definition->reservedFlags);
            REQUIRE(source.definition->tail.size() == output.definition->tail.size());
            REQUIRE(source.definition->tail.size() == 5);
            const auto& tail = source.definition->tail;
            REQUIRE(tail[0].code == 1000); REQUIRE(std::holds_alternative<QString>(tail[0].value));
            CHECK(std::get<QString>(tail[0].value) == QStringLiteral("owned"));
            REQUIRE(tail[1].code == 1010); REQUIRE(std::holds_alternative<RS_Vector>(tail[1].value));
            CHECK(std::get<RS_Vector>(tail[1].value).x == 3.0);
            CHECK(std::get<RS_Vector>(tail[1].value).y == 4.0);
            CHECK(std::get<RS_Vector>(tail[1].value).z == 0.0);
            REQUIRE(tail[2].code == 1040); REQUIRE(std::holds_alternative<double>(tail[2].value));
            CHECK(std::get<double>(tail[2].value) == .125);
            REQUIRE(tail[3].code == 1070); REQUIRE(std::holds_alternative<std::int16_t>(tail[3].value));
            CHECK(std::get<std::int16_t>(tail[3].value) == 7);
            REQUIRE(tail[4].code == 1071); REQUIRE(std::holds_alternative<std::int32_t>(tail[4].value));
            CHECK(std::get<std::int32_t>(tail[4].value) == 123456);
            for (std::size_t tailIndex = 0; tailIndex < source.definition->tail.size(); ++tailIndex) {
                const auto& left = source.definition->tail[tailIndex];
                const auto& right = output.definition->tail[tailIndex];
                CHECK(left.code == right.code);
                REQUIRE(left.value.index() == right.value.index());
                std::visit([&](const auto& value) {
                    using Value = std::decay_t<decltype(value)>;
                    const auto& other = std::get<Value>(right.value);
                    if constexpr (std::is_same_v<Value, RS_Vector>) {
                        CHECK(f::bits(value.x) == f::bits(other.x));
                        CHECK(f::bits(value.y) == f::bits(other.y));
                        CHECK(f::bits(value.z) == f::bits(other.z));
                    } else if constexpr (std::is_same_v<Value, double>) {
                        CHECK(f::bits(value) == f::bits(other));
                    } else {
                        CHECK(value == other);
                    }
                }, left.value);
            }
            REQUIRE(source.remaining); REQUIRE(output.remaining);
            CHECK(f::tagsState(*source.remaining) == f::tagsState(*output.remaining));
            CHECK(before[i]->degree == after[i]->degree);
            REQUIRE(before[i]->knotslist.size() == after[i]->knotslist.size());
            REQUIRE(before[i]->controllist.size() == after[i]->controllist.size());
            REQUIRE((before[i]->weightlist.empty() || before[i]->weightlist.size() == before[i]->controllist.size()));
            REQUIRE((after[i]->weightlist.empty() || after[i]->weightlist.size() == after[i]->controllist.size()));
            for (std::size_t j = 0; j < before[i]->knotslist.size(); ++j)
                CHECK(after[i]->knotslist[j] == Catch::Approx(before[i]->knotslist[j]).epsilon(2e-12).margin(1e-13));
            for (std::size_t j = 0; j < before[i]->controllist.size(); ++j) {
                REQUIRE(before[i]->controllist[j]); REQUIRE(after[i]->controllist[j]);
                CHECK(after[i]->controllist[j]->x == Catch::Approx(before[i]->controllist[j]->x).epsilon(2e-12).margin(1e-13));
                CHECK(after[i]->controllist[j]->y == Catch::Approx(before[i]->controllist[j]->y).epsilon(2e-12).margin(1e-13));
                CHECK(after[i]->controllist[j]->z == Catch::Approx(before[i]->controllist[j]->z).epsilon(2e-12).margin(1e-13));
                const double w1 = before[i]->weightlist.empty() ? 1.0 : before[i]->weightlist.at(j);
                const double w2 = after[i]->weightlist.empty() ? 1.0 : after[i]->weightlist.at(j);
                CHECK(w2 == Catch::Approx(w1).epsilon(2e-12).margin(1e-13));
            }
            if (std::string(release) != "r2000") CHECK(before[i]->color24 == after[i]->color24);
            CHECK(before[i]->lineType == after[i]->lineType);
        }
    }
#endif
}
