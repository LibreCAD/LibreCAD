/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse and hyperbola typed sources and caches across scales and translations through file import.

#include "lc_offsetcurve_hostilefile_fixture.h"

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
