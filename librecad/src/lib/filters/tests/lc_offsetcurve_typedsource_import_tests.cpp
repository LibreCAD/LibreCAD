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

TEST_CASE("translated ellipse scale matrix preserves typed source and cache through file import",
          "[lc-offsetcurve][import-session][typed-source][ellipse][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-ellipse-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    constexpr double tau = 2.0 * M_PI;
    const std::array<RS_EllipseData, 27> variants{
        RS_EllipseData{{2, -3}, {4, 0}, .6, .2, 2.1, false},
        RS_EllipseData{{-1, 2}, {3, 1}, .8, 1.8, .1, true},
        RS_EllipseData{{3, 1}, {2, -1}, 1.4, .3, 2.3, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI - .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI - .2, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, .4, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, .4, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI - .2, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI - .2, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, .4, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, .4, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {2, 0}, .01, 0, tau, false},
        RS_EllipseData{{0, 0}, {2, 0}, .001, 0, tau, false}};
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
    constexpr std::array<double, 3> scales{1e-3, 1.0, 1e12};
    constexpr std::array<double, 3> translationRatios{1e6, 1e9, 1e12};
    constexpr std::array<double, 4> ordinaryDistances{-.4, -.1, .1, .4};
    constexpr std::array<double, 8> thinDistances{-.09, -.08, -.07, -.05, .05, .07, .08, .09};
    constexpr std::array<double, 6> partialThinDistances{-.09, -.08, -.07, .07, .08, .09};

    const auto buildSingleCache = [](const LC_OffsetSourceDefinition& definition,
                                     double& requestedTolerance) -> std::optional<RS_SplineData> {
        LC_OffsetSourceDefinition workingDefinition = definition;
        RS_Vector outputTranslation{0, 0};
        if (auto* ellipse = std::get_if<RS_EllipseData>(&workingDefinition.source.value)) {
            outputTranslation = {ellipse->center.x, ellipse->center.y};
            ellipse->center.x = 0.0;
            ellipse->center.y = 0.0;
        }
        auto source = workingDefinition.source.makeEntity();
        if (!source) return std::nullopt;
        const double magnitude = std::abs(workingDefinition.signedDistance);
        const auto options = LC_OffsetWorkerTolerance::directOptions(
            *source, magnitude, workingDefinition.relativeTolerance);
        if (!options) return std::nullopt;
        requestedTolerance = options->tolerance.requestedGeometry;
        const auto generated = LC_CurveOffset::buildDirectBranches(
            *source,
            LC_CurveOffset::makeSideRequest(workingDefinition.signedDistance < 0
                ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, magnitude),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        if (generated.status != LC_CurveOffsetStatus::Ok) return std::nullopt;
        auto materialized = LC_CurveOffset::materializeBranches(
            *source, generated, *options, LC_CurveOffset::makeDirectSourceBudget());
        if (materialized.status != LC_CurveOffsetStatus::Ok || materialized.entities.size() != 1)
            return std::nullopt;
        if (const auto* spline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get())) {
            if (!spline->validate()) return std::nullopt;
            RS_SplineData cache = spline->getData();
            for (RS_Vector& point : cache.controlPoints) {
                point.x += outputTranslation.x;
                point.y += outputTranslation.y;
            }
            for (RS_Vector& point : cache.fitPoints) {
                point.x += outputTranslation.x;
                point.y += outputTranslation.y;
            }
            return cache;
        }
        if (const auto* line = dynamic_cast<const RS_Line*>(materialized.entities.front().get())) {
            RS_SplineData cache{1, false};
            RS_Vector start = line->getStartpoint();
            RS_Vector end = line->getEndpoint();
            start.x += outputTranslation.x;
            start.y += outputTranslation.y;
            end.x += outputTranslation.x;
            end.y += outputTranslation.y;
            cache.controlPoints = {start, end};
            cache.knotslist = {0, 0, 1, 1};
            cache.weights = {1, 1};
            return cache;
        }
        return std::nullopt;
    };

    std::size_t importedCases = 0;
    std::size_t refusedCases = 0;
    std::size_t ellipseNativeWriterCases = 0;
    std::size_t libreDwgCases = 0;
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    std::array<std::size_t, scales.size()> importsByScale{};
    std::array<std::size_t, scales.size()> refusalsByScale{};
    for (std::size_t scaleIndex = 0; scaleIndex < scales.size(); ++scaleIndex) {
        const double scale = scales[scaleIndex];
        CAPTURE(scale);
        for (std::size_t ratioIndex = 0; ratioIndex < translationRatios.size(); ++ratioIndex) {
          const double translationRatio = translationRatios[ratioIndex];
          CAPTURE(translationRatio);
          const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
          for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
            const auto& base = variants[variantIndex];
            const RS_EllipseData centeredData{{base.center.x * scale, base.center.y * scale, base.center.z},
                                              {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                              base.ratio, base.angle1, base.angle2, base.reversed};
            const RS_EllipseData translatedData{{centeredData.center.x + translation.x,
                                                 centeredData.center.y + translation.y, centeredData.center.z},
                                                centeredData.majorP, centeredData.ratio,
                                                centeredData.angle1, centeredData.angle2, centeredData.reversed};
            const LC_OffsetSourceGeometry centered{centeredData};
            const LC_OffsetSourceGeometry translated{translatedData};
            REQUIRE(centered.isWellFormed());
            REQUIRE(translated.isWellFormed());
            const bool thin = base.ratio <= .2;
            const bool thinFull = thin && base.angle1 == 0.0 &&
                (base.angle2 == tau || base.angle2 == 0.0);
            std::vector<double> distances;
            if (thinFull) {
                const double cuspScale = base.majorP.magnitude() * base.ratio * base.ratio / .08;
                for (const double distance : thinDistances)
                    distances.push_back(distance * cuspScale);
            } else if (thin) {
                const double cuspScale = base.majorP.magnitude() * base.ratio * base.ratio / .08;
                for (const double distance : partialThinDistances)
                    distances.push_back(distance * cuspScale);
            } else {
                distances.assign(ordinaryDistances.begin(), ordinaryDistances.end());
            }
            for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
                const double normalizedDistance = distances[distanceIndex];
                const double signedDistance = normalizedDistance * scale;
                CAPTURE(variantIndex, normalizedDistance);
                const LC_OffsetSourceDefinition centeredDefinition{centered, signedDistance, 1e-4, false};
                const LC_OffsetSourceDefinition translatedDefinition{translated, signedDistance, 1e-4, false};
                double centeredTolerance = 0;
                double translatedTolerance = 0;
                const auto centeredCache = buildSingleCache(centeredDefinition, centeredTolerance);
                const auto translatedCache = buildSingleCache(translatedDefinition, translatedTolerance);
                if (!centeredCache || !translatedCache) {
                    ++refusedCases;
                    ++refusalsByScale[scaleIndex];
                    continue;
                }

                RS_Spline expectedSpline{nullptr, *translatedCache};
                bool allLanesAdmitted = true;
                for (const auto& fileFormat : formats) {
#ifndef DWGSUPPORT
                    if (fileFormat.dwg) continue;
#endif
                    xd::Definition metadata;
                    metadata.source = translatedDefinition;
                    xd::Options encoding;
                    if (fileFormat.dwg) {
                        encoding.eed = true;
                        encoding.textEncoding = xd::TextEncoding::Utf16;
                    }
                    else {
                        encoding.asciiDxf = false;
                    }
                    const auto tags = xd::forExport(
                        {std::make_shared<DRW_Variant>(1001, std::string("LibreCad"))},
                        metadata, encoding);
                    REQUIRE(tags);
                    DRW_Spline carrier = f::raw(1, *tags);
                    carrier.controllist.clear();
                    for (const auto& point : translatedCache->controlPoints)
                        carrier.controllist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0));
                    carrier.knotslist = translatedCache->knotslist;
                    carrier.weightlist = translatedCache->weights;
                    carrier.degree = translatedCache->degree;
                    carrier.flags = 8;
                    carrier.m_scenario = 1;
                    carrier.ncontrol = carrier.controllist.size();
                    carrier.nknots = carrier.knotslist.size();
                    carrier.nfit = 0;

                    const auto input = directory.file(std::to_string(scaleIndex) + "-" +
                        std::to_string(ratioIndex) + "-" + std::to_string(variantIndex) + "-" +
                        std::to_string(distanceIndex) + "-" + fileFormat.suffix);
#ifdef DWGSUPPORT
                    if (fileFormat.dwg) f::dwgFile(input, carrier, fileFormat.version);
                    else f::binaryDxf(input, carrier, fileFormat.version);
#else
                    f::binaryDxf(input, carrier, fileFormat.version);
#endif
                    const auto outcome = stagedImport(input, fileFormat.lane);
                    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                    REQUIRE(outcome.graphic);
                    const auto* imported = f::sole(*outcome.graphic);
                    REQUIRE(imported);
                    const auto* nativeOffset = dynamic_cast<const LC_OffsetCurve*>(imported);
                    CHECK(outcome.admitted == (nativeOffset ? 1u : 0u));
                    CHECK(outcome.downgraded == (nativeOffset ? 0u : 1u));
                    allLanesAdmitted &= nativeOffset != nullptr;
                    const auto expectedSource = values::encodeSourceDefinition(translatedDefinition);
                    REQUIRE(expectedSource);
                    if (nativeOffset) {
                        REQUIRE(nativeOffset->sourceDefinition());
                        const auto receivedSource = values::encodeSourceDefinition(*nativeOffset->sourceDefinition());
                        REQUIRE(receivedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());

                        const bool roundTripNativeWriter = distanceIndex == 0 ||
                            (scaleIndex == 1 && ratioIndex == 0);
                        if (roundTripNativeWriter) {
                            const auto nativeOutput = directory.file(
                                "native-" + std::to_string(scaleIndex) + "-" +
                                std::to_string(ratioIndex) + "-" +
                                std::to_string(variantIndex) + "-" +
                                std::to_string(distanceIndex) + "-" +
                                fileFormat.suffix);
                            REQUIRE(lc::test::exportDrawing(
                                *outcome.graphic, nativeOutput,
                                ::format(fileFormat.lane)));
#ifdef DWGSUPPORT
                            if (!libreDwgReader.isEmpty() && fileFormat.dwg &&
                                scaleIndex == 1 && ratioIndex == 0 && variantIndex == 0 &&
                                distanceIndex == 0) {
                                QProcess reader;
                                reader.start(libreDwgReader,
                                    {"-O", "minJSON", lc::test::toQString(nativeOutput)});
                                REQUIRE(reader.waitForStarted());
                                REQUIRE(reader.waitForFinished(30000));
                                INFO(reader.readAllStandardError().toStdString());
                                CHECK(reader.exitStatus() == QProcess::NormalExit);
                                CHECK(reader.exitCode() == 0);
                                const QByteArray output = reader.readAllStandardOutput();
                                CHECK_FALSE(output.isEmpty());
                                QJsonParseError parseError;
                                const QJsonDocument document = QJsonDocument::fromJson(
                                    output, &parseError);
                                REQUIRE(parseError.error == QJsonParseError::NoError);
                                REQUIRE(document.isObject());
                                const QJsonArray objects = document.object()
                                    .value("OBJECTS").toArray();
                                QJsonObject externalSpline;
                                for (const QJsonValue& object : objects) {
                                    const QJsonObject candidate = object.toObject();
                                    if (candidate.value("entity").toString() == "SPLINE") {
                                        externalSpline = candidate;
                                        break;
                                    }
                                }
                                REQUIRE(!externalSpline.isEmpty());
                                CHECK(externalSpline.value("degree").toInt() ==
                                      translatedCache->degree);
                                const QJsonArray knots =
                                    externalSpline.value("knots").toArray();
                                REQUIRE(knots.size() == static_cast<qsizetype>(
                                    translatedCache->knotslist.size()));
                                for (qsizetype i = 0; i < knots.size(); ++i)
                                    CHECK(knots[i].toDouble() == Catch::Approx(
                                        translatedCache->knotslist[static_cast<std::size_t>(i)])
                                        .margin(1e-12));
                                const QJsonArray controls =
                                    externalSpline.value("ctrl_pts").toArray();
                                REQUIRE(controls.size() == static_cast<qsizetype>(
                                    translatedCache->controlPoints.size()));
                                for (qsizetype i = 0; i < controls.size(); ++i) {
                                    const auto& expected = translatedCache->controlPoints[
                                        static_cast<std::size_t>(i)];
                                    const QJsonObject actual = controls[i].toObject();
                                    CHECK(actual.value("x").toDouble() ==
                                          Catch::Approx(expected.x).margin(1e-11));
                                    CHECK(actual.value("y").toDouble() ==
                                          Catch::Approx(expected.y).margin(1e-11));
                                    CHECK(actual.value("z").toDouble() ==
                                          Catch::Approx(expected.z).margin(1e-11));
                                }
                                ++libreDwgCases;
                            }
#endif
                            const auto nativeRoundTrip = stagedImport(
                                nativeOutput, fileFormat.lane);
                            INFO("native translated-ellipse writer round-trip "
                                 << variantIndex << " " << fileFormat.suffix);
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
                                      *translatedCache));
                            ++ellipseNativeWriterCases;
                        }
                    } else {
                        CHECK_FALSE(outcome.diagnostics.empty());
                        const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                        REQUIRE(parsed.status == xd::Status::Schema2);
                        REQUIRE(parsed.definition);
                        REQUIRE(parsed.definition->source);
                        const auto receivedSource = values::encodeSourceDefinition(*parsed.definition->source);
                        REQUIRE(receivedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
                    }
                    const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                    REQUIRE(importedSpline);
                    CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) ==
                          RS_Spline::geometryFingerprint(*translatedCache));
                    double maximumDeviation = 0;
                    for (int sample = 0; sample <= 128; ++sample) {
                        const double parameter = static_cast<double>(sample) / 128.0;
                        const RS_Vector expected = expectedSpline.getPointAt(parameter);
                        const RS_Vector actual = importedSpline->getPointAt(parameter);
                        REQUIRE(expected.valid);
                        REQUIRE(actual.valid);
                        maximumDeviation = std::max(maximumDeviation,
                            std::hypot(actual.x - expected.x, actual.y - expected.y));
                    }
                    const double coordinateUlpAllowance = 64.0 * std::numeric_limits<double>::epsilon() *
                        std::max(std::abs(translation.x), std::abs(translation.y));
                    CHECK(maximumDeviation <= 4.0 * translatedTolerance + coordinateUlpAllowance);
                }
                if (allLanesAdmitted) {
                    ++importedCases;
                    ++importsByScale[scaleIndex];
                } else {
                    ++refusedCases;
                    ++refusalsByScale[scaleIndex];
                }
            }
          }
        }
    }
    CHECK(importedCases > 0);
    CHECK(refusedCases > 0);
    CHECK(ellipseNativeWriterCases > 0);
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) CHECK(libreDwgCases == 2);
#endif
    const std::size_t cellsPerRatio = 3 * ordinaryDistances.size() + 8 * thinDistances.size() +
        16 * partialThinDistances.size();
    const std::size_t expectedCells = scales.size() * translationRatios.size() * cellsPerRatio;
    CHECK(importedCases + refusedCases == expectedCells);
    for (std::size_t i = 0; i < scales.size(); ++i) {
        CAPTURE(scales[i]);
        CHECK(importsByScale[i] + refusalsByScale[i] == translationRatios.size() * cellsPerRatio);
    }
}

TEST_CASE("translated hyperbola imports preserve local cache and typed source",
          "[lc-offsetcurve][import-session][typed-source][hyperbola][precision]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-hyperbola-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    const RS_Vector translation{1e9, -1e9};
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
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
    std::size_t promotedCases = 0;
    std::size_t fallbackCases = 0;

    for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
        const auto& base = variants[variantIndex];
        const LC_HyperbolaData translatedData{{base.center.x + translation.x, base.center.y + translation.y, base.center.z},
                                              base.majorP,
                                              base.ratio,
                                              base.angle1,
                                              base.angle2,
                                              base.reversed};
        for (const double signedDistance : {-1.05, 1.05, -1.08, 1.08, -1.09, 1.09}) {
            CAPTURE(variantIndex, signedDistance);
            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{translatedData}, signedDistance, 1e-4, false};
            // The worker offsets a hyperbola about its own centre and moves the
            // result back; generate the cache the same way.
            LC_HyperbolaData local = translatedData;
            local.center.x = 0.0;
            local.center.y = 0.0;
            auto source = LC_OffsetSourceGeometry{local}.makeEntity();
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
            RS_SplineData expectedCache = firstBranch->getData();
            for (RS_Vector& point : expectedCache.controlPoints) {
                point.x += translatedData.center.x;
                point.y += translatedData.center.y;
            }
            const RS_Spline expectedSpline{nullptr, expectedCache};
            const bool shouldPromote = materialized.entities.size() == 1;
            if (shouldPromote)
                ++promotedCases;
            else
                ++fallbackCases;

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

                const auto input =
                    directory.file(std::to_string(variantIndex) + "-" + std::to_string(signedDistance) + "-" + format.suffix);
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
                auto* imported = f::sole(*outcome.graphic);
                REQUIRE(imported);
                const auto* nativeOffset = dynamic_cast<const LC_OffsetCurve*>(imported);
                CHECK((nativeOffset != nullptr) == shouldPromote);
                const auto* importedSpline = dynamic_cast<const RS_Spline*>(imported);
                REQUIRE(importedSpline);
                const RS_Spline actualSpline{nullptr, importedSpline->getData()};
                double maximumDeviation = 0.0;
                for (int sample = 0; sample <= 128; ++sample) {
                    const double parameter = static_cast<double>(sample) / 128.0;
                    const RS_Vector expected = expectedSpline.getPointAt(parameter);
                    const RS_Vector actual = actualSpline.getPointAt(parameter);
                    REQUIRE(expected.valid);
                    REQUIRE(actual.valid);
                    maximumDeviation = std::max(maximumDeviation, std::hypot(expected.x - actual.x, expected.y - actual.y));
                }
                const double roundingAllowance =
                    64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
                CHECK(maximumDeviation <= 4.0 * options.tolerance.requestedGeometry + roundingAllowance);

                const auto expectedSource = values::encodeSourceDefinition(definition);
                REQUIRE(expectedSource);
                std::optional<LC_OffsetSourceDefinition> receivedDefinition;
                if (shouldPromote) {
                    REQUIRE(nativeOffset);
                    REQUIRE(nativeOffset->sourceDefinition());
                    receivedDefinition = *nativeOffset->sourceDefinition();
                }
                else {
                    const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                    REQUIRE(parsed.status == xd::Status::Schema2);
                    REQUIRE(parsed.definition);
                    REQUIRE(parsed.definition->source);
                    receivedDefinition = *parsed.definition->source;
                }
                const auto receivedSource = values::encodeSourceDefinition(*receivedDefinition);
                REQUIRE(receivedSource);
                CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
            }
        }
    }
    CHECK(promotedCases > 0);
    CHECK(fallbackCases > 0);
}

TEST_CASE("combined scale and translation hyperbola imports preserve typed cache behavior",
          "[lc-offsetcurve][import-session][typed-source][hyperbola][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-hyperbola-combined-scale-translation-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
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
    constexpr std::array<double, 6> normalizedDistances{-1.05, 1.05, -1.08, 1.08, -1.09, 1.09};
    std::array<std::size_t, scales.size()> promotedByScale{};
    std::array<std::size_t, scales.size()> fallbackByScale{};

    for (std::size_t scaleIndex = 0; scaleIndex < scales.size(); ++scaleIndex) {
        const double scale = scales[scaleIndex];
        CAPTURE(scale);
        const RS_Vector translation{1e9 * scale, -1e9 * scale};
        for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
            const auto& base = variants[variantIndex];
            const LC_HyperbolaData data{{base.center.x * scale + translation.x, base.center.y * scale + translation.y, base.center.z},
                                        {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                        base.ratio,
                                        base.angle1,
                                        base.angle2,
                                        base.reversed};
            for (const double normalizedDistance : normalizedDistances) {
                const double signedDistance = normalizedDistance * scale;
                CAPTURE(variantIndex, normalizedDistance, signedDistance);
                const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
                // The worker offsets a hyperbola about its own centre and moves the
                // result back; generate the cache the same way.
                LC_HyperbolaData local = data;
                local.center.x = 0.0;
                local.center.y = 0.0;
                auto source = LC_OffsetSourceGeometry{local}.makeEntity();
                REQUIRE(source);
                const double magnitude = std::abs(signedDistance);
                const auto options = LC_OffsetWorkerTolerance::directOptions(*source, magnitude, definition.relativeTolerance);
                REQUIRE(options);
                const auto generated = LC_CurveOffset::buildDirectBranches(
                    *source,
                    LC_CurveOffset::makeSideRequest(signedDistance < 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, magnitude),
                    *options, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(generated.status == LC_CurveOffsetStatus::Ok);
                const auto materialized =
                    LC_CurveOffset::materializeBranches(*source, generated, *options, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(materialized.entities.empty());
                const auto* firstBranch = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
                REQUIRE(firstBranch);
                REQUIRE(firstBranch->validate());
                RS_SplineData expectedCache = firstBranch->getData();
                for (RS_Vector& point : expectedCache.controlPoints) {
                    point.x += data.center.x;
                    point.y += data.center.y;
                }
                const RS_Spline expectedSpline{nullptr, expectedCache};
                const bool shouldPromote = materialized.entities.size() == 1;
                if (shouldPromote)
                    ++promotedByScale[scaleIndex];
                else
                    ++fallbackByScale[scaleIndex];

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
                    const RS_Spline actualSpline{nullptr, importedSpline->getData()};
                    double maximumDeviation = 0.0;
                    for (int sample = 0; sample <= 128; ++sample) {
                        const double parameter = static_cast<double>(sample) / 128.0;
                        const RS_Vector expected = expectedSpline.getPointAt(parameter);
                        const RS_Vector actual = actualSpline.getPointAt(parameter);
                        REQUIRE(expected.valid);
                        REQUIRE(actual.valid);
                        maximumDeviation = std::max(maximumDeviation, std::hypot(expected.x - actual.x, expected.y - actual.y));
                    }
                    const double roundingAllowance =
                        64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
                    CHECK(maximumDeviation <= 4.0 * options->tolerance.requestedGeometry + roundingAllowance);

                    const auto expectedSource = values::encodeSourceDefinition(definition);
                    REQUIRE(expectedSource);
                    std::optional<LC_OffsetSourceDefinition> receivedDefinition;
                    if (shouldPromote) {
                        REQUIRE(nativeOffset);
                        REQUIRE(nativeOffset->sourceDefinition());
                        receivedDefinition = *nativeOffset->sourceDefinition();
                    }
                    else {
                        const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                        REQUIRE(parsed.status == xd::Status::Schema2);
                        REQUIRE(parsed.definition);
                        REQUIRE(parsed.definition->source);
                        receivedDefinition = *parsed.definition->source;
                    }
                    const auto receivedSource = values::encodeSourceDefinition(*receivedDefinition);
                    REQUIRE(receivedSource);
                    CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
                }
            }
        }
        CHECK(promotedByScale[scaleIndex] > 0);
        CHECK(fallbackByScale[scaleIndex] > 0);
    }
}

TEST_CASE("hyperbola relative-translation boundaries round-trip admissible caches",
          "[lc-offsetcurve][import-session][typed-source][hyperbola][precision][translation-boundary]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-hyperbola-relative-translation-boundary-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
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
    constexpr std::array<double, 3> scales{1e-3, 1.0, 1e12};
    constexpr std::array<double, 3> translationRatios{1e6, 1e9, 1e12};
    constexpr std::array<double, 6> normalizedDistances{-1.05, 1.05, -1.08, 1.08, -1.09, 1.09};
    std::array<std::array<std::size_t, translationRatios.size()>, scales.size()> importedByCell{};
    std::array<std::array<std::size_t, translationRatios.size()>, scales.size()> refusedByCell{};

    for (std::size_t scaleIndex = 0; scaleIndex < scales.size(); ++scaleIndex) {
        const double scale = scales[scaleIndex];
        CAPTURE(scale);
        for (std::size_t ratioIndex = 0; ratioIndex < translationRatios.size(); ++ratioIndex) {
            const double translationRatio = translationRatios[ratioIndex];
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            CAPTURE(translationRatio);
            for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
                const auto& base = variants[variantIndex];
                const LC_HyperbolaData data{{base.center.x * scale + translation.x, base.center.y * scale + translation.y, base.center.z},
                                            {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                            base.ratio,
                                            base.angle1,
                                            base.angle2,
                                            base.reversed};
                for (const double normalizedDistance : normalizedDistances) {
                    const double signedDistance = normalizedDistance * scale;
                    CAPTURE(variantIndex, normalizedDistance);
                    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
                    auto source = definition.source.makeEntity();
                    REQUIRE(source);
                    const double magnitude = std::abs(signedDistance);
                    const auto options = LC_OffsetWorkerTolerance::directOptions(*source, magnitude, definition.relativeTolerance);
                    if (!options) {
                        ++refusedByCell[scaleIndex][ratioIndex];
                        continue;
                    }
                    const auto generated = LC_CurveOffset::buildDirectBranches(
                        *source,
                        LC_CurveOffset::makeSideRequest(signedDistance < 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                                        magnitude),
                        *options, LC_CurveOffset::makeDirectSourceBudget());
                    if (generated.status != LC_CurveOffsetStatus::Ok) {
                        CHECK(generated.status != LC_CurveOffsetStatus::Ok);
                        CHECK(generated.branches.empty());
                        ++refusedByCell[scaleIndex][ratioIndex];
                        continue;
                    }
                    // The file carries the cache the worker writes: it offsets a hyperbola
                    // about its own centre and moves the result back.
                    LC_HyperbolaData local = data;
                    local.center.x = 0.0;
                    local.center.y = 0.0;
                    const auto localSource = LC_OffsetSourceGeometry{local}.makeEntity();
                    REQUIRE(localSource);
                    const auto localGenerated = LC_CurveOffset::buildDirectBranches(
                        *localSource,
                        LC_CurveOffset::makeSideRequest(signedDistance < 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                                        magnitude),
                        *options, LC_CurveOffset::makeDirectSourceBudget());
                    REQUIRE(localGenerated.status == LC_CurveOffsetStatus::Ok);
                    const auto materialized =
                        LC_CurveOffset::materializeBranches(*localSource, localGenerated, *options, LC_CurveOffset::makeDirectSourceBudget());
                    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
                    REQUIRE_FALSE(materialized.entities.empty());
                    const auto* firstBranch = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
                    REQUIRE(firstBranch);
                    REQUIRE(firstBranch->validate());
                    RS_SplineData expectedCache = firstBranch->getData();
                    for (RS_Vector& point : expectedCache.controlPoints) {
                        point.x += data.center.x;
                        point.y += data.center.y;
                    }
                    const RS_Spline expectedSpline{nullptr, expectedCache};
                    const bool shouldPromote = materialized.entities.size() == 1;
                    ++importedByCell[scaleIndex][ratioIndex];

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

                        const auto input =
                            directory.file(std::to_string(scaleIndex) + "-" + std::to_string(ratioIndex) + "-" +
                                           std::to_string(variantIndex) + "-" + std::to_string(normalizedDistance) + "-" + format.suffix);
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
                        const RS_Spline actualSpline{nullptr, importedSpline->getData()};
                        double maximumDeviation = 0.0;
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double parameter = static_cast<double>(sample) / 128.0;
                            const RS_Vector expected = expectedSpline.getPointAt(parameter);
                            const RS_Vector actual = actualSpline.getPointAt(parameter);
                            REQUIRE(expected.valid);
                            REQUIRE(actual.valid);
                            maximumDeviation = std::max(maximumDeviation, std::hypot(expected.x - actual.x, expected.y - actual.y));
                        }
                        const double roundingAllowance =
                            64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
                        CHECK(maximumDeviation <= 4.0 * options->tolerance.requestedGeometry + roundingAllowance);

                        const auto expectedSource = values::encodeSourceDefinition(definition);
                        REQUIRE(expectedSource);
                        std::optional<LC_OffsetSourceDefinition> receivedDefinition;
                        if (shouldPromote) {
                            REQUIRE(nativeOffset);
                            REQUIRE(nativeOffset->sourceDefinition());
                            receivedDefinition = *nativeOffset->sourceDefinition();
                        }
                        else {
                            const auto parsed = xd::parseAndStrip(imported->getDrwExtData(), encoding);
                            REQUIRE(parsed.status == xd::Status::Schema2);
                            REQUIRE(parsed.definition);
                            REQUIRE(parsed.definition->source);
                            receivedDefinition = *parsed.definition->source;
                        }
                        const auto receivedSource = values::encodeSourceDefinition(*receivedDefinition);
                        REQUIRE(receivedSource);
                        CHECK(QCborValue(*expectedSource).toCbor() == QCborValue(*receivedSource).toCbor());
                    }
                }
            }
            CHECK(importedByCell[scaleIndex][ratioIndex] + refusedByCell[scaleIndex][ratioIndex] ==
                  variants.size() * normalizedDistances.size());
        }
    }
    std::size_t importedCases = 0;
    std::size_t refusedCases = 0;
    for (const auto& row : importedByCell)
        importedCases += std::accumulate(row.begin(), row.end(), std::size_t{0});
    for (const auto& row : refusedByCell)
        refusedCases += std::accumulate(row.begin(), row.end(), std::size_t{0});
    CHECK(importedCases > 0);
    CHECK(refusedCases > 0);
}
