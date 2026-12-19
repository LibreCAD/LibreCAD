/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Translated parabola caches and refused partial branches through DXF and DWG import.

#include "lc_offsetcurve_cacheimport_fixture.h"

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
    constexpr std::array<double, 5> scales{1e-8, 1e-3, 1.0, 1e3, 1e8};
    constexpr std::array<double, 6> normalizedDistances{-3.0, -2.5, -2.0, 2.0, 2.5, 3.0};

    LC_OffsetWorkerClient worker;
    qint64 nextRequestId = 1;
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

                    const auto centeredCompletion = runImportWorker(worker, {
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{centeredDefinition, {}}});
                    const auto translatedCompletion = runImportWorker(worker, {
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
                            const auto validationCompletion = runImportWorker(worker, {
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
                    for (const auto& format : cacheFormats) {
#ifndef DWGSUPPORT
                        if (format.dwg) continue;
#endif
                        const auto encoding = cacheEncoding(format.dwg, format.version == DRW::AC1015);
                        const auto carrier = typedSplineCarrier(cache, translatedDefinition, encoding);
                        const auto input = directory.file(std::to_string(variantIndex) + "-" +
                            std::to_string(scale) + "-" + std::to_string(ratio) + "-" +
                            std::to_string(normalizedDistance) + "-" + format.suffix);
                        writeInput(input, format.lane, carrier);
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
    CHECK(importedFiles == admittedTranslatedCaches * cacheFormats.size());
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

    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
    for (std::size_t branch = 0; branch < caches.size(); ++branch) {
        RS_Spline expectedCache{nullptr, caches[branch]};
        REQUIRE(expectedCache.validate());
        for (const auto& formatLane : cacheFormats) {
            const auto encoding = cacheEncoding(formatLane.dwg, formatLane.version == DRW::AC1015);
            const auto carrier = typedSplineCarrier(caches[branch], definition, encoding);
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
