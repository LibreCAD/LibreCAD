/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Nonuniform and repeated spline knots, including C2 rational cusps through DXF and DWG import.

#include "lc_offsetcurve_cacheimport_fixture.h"

TEST_CASE("nonuniform periodic spline knots preserve seam through staged import",
          "[lc-offsetcurve][import-session][typed-source][spline-variant]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-nonuniform-periodic-spline-import");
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

    for (const auto& fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        const auto encoding = cacheEncoding(fileFormat.dwg);
        const auto raw = typedSplineCarrier(expectedCache, definition, encoding);

        const auto input = directory.file(
            std::string(side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
            fileFormat.suffix);
        writeInput(input, fileFormat.lane, raw);
        if (fileFormat.dwg)
            preserveTypedSourceDwg(input, "nonuniform-periodic-" + input.filename().string());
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

    for (const auto& fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
        if (fileFormat.dwg) continue;
#endif
        const auto encoding = cacheEncoding(fileFormat.dwg);
        const auto raw = typedSplineCarrier(cacheData, definition, encoding);

        const auto input = directory.file(
            std::string(side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
            fileFormat.suffix);
        writeInput(input, fileFormat.lane, raw);
        if (fileFormat.dwg)
            preserveTypedSourceDwg(input, "repeated-knot-" + input.filename().string());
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
    namespace values = LC_OffsetWorkerRequest::Values;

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

          for (const auto &fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
            if (fileFormat.dwg)
              continue;
#endif
            CAPTURE(degree, knot, curvatureSign, signedDistance,
                    fileFormat.suffix);
            const auto encoding = cacheEncoding(fileFormat.dwg);
            const auto raw = typedSplineCarrier(cacheData, definition, encoding);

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
    namespace values = LC_OffsetWorkerRequest::Values;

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

            for (const auto& fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
                if (fileFormat.dwg)
                    continue;
#endif
                CAPTURE(fileFormat.suffix);
                const auto encoding = cacheEncoding(fileFormat.dwg);
                const auto raw = typedSplineCarrier(cacheData, definition, encoding);

                std::string knotLabel;
                for (const double knot : interiorKnots)
                    knotLabel += std::to_string(static_cast<int>(std::lround(knot * 100.0))) + "-";
                const std::string fixtureName = "degree-" + std::to_string(degree) + "-knots-" + knotLabel + "target-" +
                    std::to_string(static_cast<int>(std::lround(targetKnot * 100.0))) + "-" + weightProfileName +
                    (curvatureSign < 0 ? "negative-" : "positive-");
                const auto input = directory.file(fixtureName + fileFormat.suffix);
                writeInput(input, fileFormat.lane, raw);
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
