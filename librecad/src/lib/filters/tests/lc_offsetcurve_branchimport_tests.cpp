/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Branch topology, knot insertion, fit points and translated spline caches through DXF and DWG import.

#include "lc_offsetcurve_cacheimport_fixture.h"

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

  for (const auto &format : cacheFormats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto encoding = cacheEncoding(format.dwg);
        const auto cache = typedSplineCarrier(firstBranchCache, definition, encoding);

        const auto input = directory.file(std::string(side == LC_CurveOffsetSide::Left
            ? "left-" : "right-") + format.suffix);
        writeInput(input, format.lane, cache);
        if (format.dwg)
            preserveTypedSourceDwg(input, std::string("hyperbola-") +
                (side == LC_CurveOffsetSide::Left ? "left-" : "right-") + format.suffix);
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

    for (const auto& fileFormat : cacheFormats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto encoding = cacheEncoding(dwg);
        const auto cache = typedSplineCarrier(expectedCache, definition, encoding);

        const auto input = directory.file(std::string(
            side == LC_CurveOffsetSide::Left ? "left-rational-" : "right-rational-") + suffix);
        writeInput(input, lane, cache);
        if (dwg)
            preserveTypedSourceDwg(input, std::string("rational-") +
                (side == LC_CurveOffsetSide::Left ? "left-" : "right-") + suffix);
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

    for (const auto& fileFormat : cacheFormats) {
        const auto [lane, dwg, version, suffix] = fileFormat;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto encoding = cacheEncoding(dwg);
        const auto cache = typedSplineCarrier(expectedCache, definition, encoding);

        const auto input = directory.file(std::string(side == LC_CurveOffsetSide::Left
            ? "single-cache-left-" : "single-cache-right-") + suffix);
        writeInput(input, lane, cache);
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

            const auto generation = runImportWorker(worker, {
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
                const auto encoding = cacheEncoding(dwg);
                const auto cache = typedSplineCarrier(expectedCache, definition, encoding);

                const auto input = directory.file(
                    std::to_string(fixtureIndex) + "-" +
                    std::to_string(scale) + "-" +
                    std::to_string(distanceScale) + "-" +
                    (side == LC_CurveOffsetSide::Left ? "left-" : "right-") +
                    std::to_string(static_cast<int>(lane)) + (dwg ? ".dwg" : ".dxf"));
                writeInput(input, lane, cache);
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
        // Build the independent carrier in the same local frame as GenerateSource.
        // A second fit in world coordinates can exceed the cache's drift budget.
        const auto origin = displayedGeometry.splinePoints.front();
        for (auto& point : displayedGeometry.splinePoints) point -= origin;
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
        REQUIRE(expectedSpline->validate());
        auto expectedCache = expectedSpline->getData();
        for (auto& point : expectedCache.controlPoints) point += origin;

        for (const int format : {0, 1, 2, 3, 4}) {
            const bool dwg = format == 2 || format == 3;
            const bool r14 = format == 1;
            const bool r2000 = format == 3;
            const bool r2000Dxf = format == 4;
#ifndef DWGSUPPORT
            if (dwg) continue;
#endif
            const auto encoding = cacheEncoding(dwg, r2000);
            const auto cache = typedSplineCarrier(expectedCache, definition, encoding);

            const std::string suffix = std::to_string(variant + 3);
            const std::string extension = dwg ? ".dwg" : ".dxf";
            const std::string version = r14 ? "-r14" :
                (r2000Dxf ? "-r2000-dxf" :
                    (r2000 ? "-r2000-dwg" : (dwg ? "-dwg" : "-r2018")));
            const std::string sideName = side == LC_CurveOffsetSide::Left ? "-left" : "-right";
            const std::string distanceName = "-" +
                std::to_string(static_cast<int>(std::lround(magnitude * 100.0)));
            const auto input = directory.file("fit-points-" + suffix + sideName + distanceName + version + extension);
            const Lane lane = dwg ? (r2000 ? Lane::Eed2000 : Lane::Eed18)
                                  : (r14 ? Lane::Binary14 :
                                      (r2000Dxf ? Lane::Binary2000 : Lane::Binary18));
            writeInput(input, lane, cache);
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
    constexpr std::array<double, 2> scales{1.0, 1e3};
    constexpr std::array<double, 2> translationRatios{1e6, 1e9};
    constexpr std::array<double, 4> normalizedDistances{-.4, -.1, .1, .4};
    LC_OffsetWorkerClient worker;
    qint64 nextRequestId = 1;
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
                    auto generatedCompletion = runImportWorker(worker, {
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
                    auto validationCompletion = runImportWorker(worker, {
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

                    for (const auto& fileFormat : cacheFormats) {
#ifndef DWGSUPPORT
                        if (fileFormat.dwg) continue;
#endif
                        const auto encoding = cacheEncoding(fileFormat.dwg, fileFormat.version == DRW::AC1015);
                        const auto carrier = typedSplineCarrier(*cache, definition, encoding);
                        const auto input = directory.file(std::to_string(variantIndex) + "-" +
                            std::to_string(scale) + "-" + std::to_string(ratio) + "-" +
                            std::to_string(normalizedDistance) + "-" + fileFormat.suffix);
                        writeInput(input, fileFormat.lane, carrier);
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
    CHECK(importedFiles == admittedCells * cacheFormats.size());
#endif
    CHECK(promotedFiles + fallbackFiles == importedFiles);
    CHECK(promotedFiles > 0);
}
