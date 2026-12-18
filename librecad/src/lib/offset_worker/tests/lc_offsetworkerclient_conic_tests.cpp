/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Worker client hyperbola and fit-point offsets and trims across file lanes.

#include "lc_offsetworkerclient_fixture.h"
#include "lc_offsetfiletestsupport.h"

TEST_CASE("Bounded hyperbola trim runs through worker preparation on both sides",
          "[lc-offsetcurve][worker-client][ordered-preparation][hyperbola][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::size_t requestId = 1;
    for (const auto& profile : {std::array<double, 2>{1.0, 1.5}, std::array<double, 2>{0.05, .4},
                                std::array<double, 2>{0.2, .4}}) {
        const double ratio = profile[0];
        const double parameterExtent = profile[1];
        const bool thin = ratio < 1.0;
        for (const bool oppositeBranch : {false, true}) {
            if (!thin && oppositeBranch) continue;
            for (const bool reverseBounds : {false, true}) {
                if (!thin && reverseBounds) continue;
                constexpr double semiMajor = 10.0;
                const LC_HyperbolaData hyperbolaData{{23, -17}, {semiMajor * std::cos(.37), semiMajor * std::sin(.37)},
                    ratio, reverseBounds ? parameterExtent : -parameterExtent,
                    reverseBounds ? -parameterExtent : parameterExtent, oppositeBranch};
                LC_Hyperbola source{nullptr, hyperbolaData};
                REQUIRE(source.isValid());
                const RS_Vector tangent = source.getTangentDirectionParam(0.0);
                REQUIRE(tangent.magnitude() > 0.0);
                RS_Vector normal{-tangent.y, tangent.x};
                normal = normal / normal.magnitude() * 8.0;
                const RS_Vector midpoint = source.getPoint(0.0, false);
                const std::array<RS_Vector, 2> sidePicks{{midpoint + normal, midpoint - normal}};
                const double vertexRadius = semiMajor * ratio * ratio;
                const std::array<double, 3> thinDistances{{.5 * vertexRadius, vertexRadius, 1.5 * vertexRadius}};
                const std::array<double, 2> thickDistances{{1.0, 4.0}};
                const std::size_t distanceCount = thin ? thinDistances.size() : thickDistances.size();

                for (std::size_t distanceIndex = 0; distanceIndex < distanceCount; ++distanceIndex) {
                    const double distance = thin ? thinDistances[distanceIndex] : thickDistances[distanceIndex];
                    for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                        CAPTURE(ratio, oppositeBranch, reverseBounds, distanceIndex, distance, side);
                        const std::size_t currentRequestId = requestId++;
                        Receipts receipts;
                        RS_OffsetData data;
                        data.coord = sidePicks[side]; data.distance = distance; data.number = 1;
                        data.multipleCopies = true; data.keepOriginals = true;
                        LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
                        LC_DocumentModificationBatch batch;

                        REQUIRE_FALSE(prepared.advance(batch));
                        CHECK(prepared.pendingSource() == &source);
                        auto request = prepared.request(token(currentRequestId));
                        REQUIRE(request);
                        REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                        const auto& operation = std::get<Req::Produce>(request->operation);
                        REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                        CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                              LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                        rt.until([&] { return receipts.calls[0] != 0; });
                        const auto& completion = completed(receipts.at(0), currentRequestId, 5);
                        REQUIRE(prepared.accept(completion));
                        REQUIRE(prepared.advance(batch));

                        REQUIRE(prepared.outcome().sources.size() == 1);
                        CHECK(prepared.outcome().sources.front().source == &source);
                        CHECK(prepared.outcome().sources.front().complete());
                        REQUIRE_FALSE(batch.entitiesToAdd.empty());
                        CHECK_FALSE(source.isDeleted());
                        prepared.release();
                        qDeleteAll(batch.entitiesToAdd);
                        batch.entitiesToAdd.clear();
                    }
                }
            }
        }
    }
}

TEST_CASE(
    "Thin bounded hyperbola cusp-boundary profiles cross the worker protocol",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][variants]") {
  auto &rt = runtime();
  OwnedClient client{rt};
  std::size_t requestId = 1;
  std::size_t cacheAdmissions = 0;
  std::size_t multiBranchRefusals = 0;

  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> intervalHalfWidths{{0.4, 0.8}};
  for (const double ratio : ratios) {
    constexpr double semiMajor = 10.0;
    const double vertexRadius = semiMajor * ratio * ratio;
    for (const bool oppositeBranch : {false, true}) {
      for (const bool reverseBounds : {false, true}) {
        for (const double halfWidth : intervalHalfWidths) {
          const LC_HyperbolaData data{
              RS_Vector{23.0, -17.0},
              RS_Vector{semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
              ratio,
              reverseBounds ? halfWidth : -halfWidth,
              reverseBounds ? -halfWidth : halfWidth,
              oppositeBranch};
          for (const double fraction : {0.5, 1.0, 1.5}) {
            for (const double sign : {-1.0, 1.0}) {
              CAPTURE(ratio, halfWidth, oppositeBranch, reverseBounds, fraction,
                      sign);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{data}, sign * fraction * vertexRadius,
                  1e-4, false};
              const qint64 generationId = static_cast<qint64>(requestId++);
              Receipts generationReceipts;
              REQUIRE(client.get().submit(
                  {token(generationId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generationReceipts.into(0)));
              rt.until([&] { return generationReceipts.calls[0] != 0; });
              const auto &generatedCompletion =
                  completed(generationReceipts.at(0), generationId, 7);
              const auto &generated =
                  std::get<Reply::Native>(generatedCompletion.reply().result);
              REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
              REQUIRE(generated.ordinaryStatus ==
                      Reply::OrdinaryStatus::Complete);
              REQUIRE_FALSE(generated.ordinary.empty());
              for (const auto &output : generated.ordinary)
                CHECK(std::holds_alternative<RS_SplineData>(output));
              const auto &cache =
                  std::get<RS_SplineData>(generated.ordinary.front());

              const qint64 validationId = static_cast<qint64>(requestId++);
              Receipts validationReceipts;
              REQUIRE(client.get().submit(
                  {token(validationId),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validationReceipts.into(0)));
              rt.until([&] { return validationReceipts.calls[0] != 0; });
              const auto &validationCompletion =
                  completed(validationReceipts.at(0), validationId, 8);
              const auto &validated =
                  std::get<Reply::Native>(validationCompletion.reply().result);
              if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++cacheAdmissions;
              } else {
                CHECK(validated.refusal ==
                      LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++multiBranchRefusals;
              }
            }
          }
        }
      }
    }
  }
  CHECK(cacheAdmissions + multiBranchRefusals ==
        ratios.size() * intervalHalfWidths.size() * 2 * 2 * 3 * 2);
  CHECK(cacheAdmissions > 0);
}

TEST_CASE(
    "Bounded hyperbola cusp profiles persist typed sources across file lanes",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][persistence][hyperbola-cusp-persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-hyperbola-cusp-persistence");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> intervalHalfWidths{{0.4, 0.8}};
  constexpr std::array<double, 3> curvatureFractions{{0.5, 1.0, 1.5}};
#ifdef DWGSUPPORT
  const QString libreDwgReader = lc::test::findDwgReader();
#endif

  qint64 requestId = 200000;
  std::size_t generatedRows = 0;
  std::size_t persistedRows = 0;
  std::size_t nativeCacheRefusals = 0;
  std::size_t persistedFallbackRows = 0;
  std::size_t persistedMultiBranchRows = 0;
  std::size_t highOriginGeneratedRows = 0;
  std::array<std::size_t, 3> highOriginFallbackRows{};
  auto persistOrdinaryFallback = [&](const auto &outputs, qint64 generationId,
                                     std::size_t originIndex) {
    REQUIRE_FALSE(outputs.empty());
    RS_Graphic ordinaryGraphic;
    ordinaryGraphic.initForNewDocument();
    auto *ordinaryLayer = new RS_Layer("OrdinaryOffset");
    ordinaryGraphic.addLayer(ordinaryLayer);
    std::vector<std::uint64_t> expectedSplineFragments;
    std::vector<RS_LineData> expectedLines;
    std::size_t expectedLineCount = 0;
    std::size_t expectedSplineCount = 0;
    const auto coordinateUlp = [](const double value) {
      return std::max(
          std::abs(std::nextafter(value,
                                  std::numeric_limits<double>::infinity()) -
                   value),
          std::abs(value -
                   std::nextafter(value,
                                  -std::numeric_limits<double>::infinity())));
    };
    const auto endpointTolerance = [&coordinateUlp](const RS_Vector &first,
                                                     const RS_Vector &second) {
      const double ulpX = std::max(coordinateUlp(first.x),
                                   coordinateUlp(second.x));
      const double ulpY = std::max(coordinateUlp(first.y),
                                   coordinateUlp(second.y));
      return std::max(1e-4, 4.0 * std::hypot(ulpX, ulpY));
    };
    for (const auto &output : outputs) {
      const auto *splineData = std::get_if<RS_SplineData>(&output);
      if (splineData) {
        RS_Spline spline{nullptr, *splineData};
        REQUIRE(spline.validate());
        auto *entity = new RS_Spline(&ordinaryGraphic, *splineData);
        entity->setLayer(ordinaryLayer);
        ordinaryGraphic.addEntity(entity);
        expectedSplineFragments.push_back(
            RS_Spline::geometryFingerprint(*splineData));
        ++expectedSplineCount;
        continue;
      }
      const auto *segment = std::get_if<Req::Segment>(&output);
      REQUIRE(segment);
      const RS_LineData lineData{segment->start, segment->end};
      auto *entity = new RS_Line(&ordinaryGraphic, lineData);
      entity->setLayer(ordinaryLayer);
      ordinaryGraphic.addEntity(entity);
      expectedLines.push_back(lineData);
      ++expectedLineCount;
    }
    REQUIRE(expectedSplineFragments.size() + expectedLines.size() ==
            outputs.size());

    for (const auto& lane : lc::test::drawingLanes) {
      CAPTURE(lane.extension);
#ifndef DWGSUPPORT
      if (lane.isDwg())
        continue;
#endif
      const auto path = directory.file(std::to_string(generationId) +
                                       "-ordinary-" + lane.extension);
      REQUIRE(lc::test::exportDrawing(ordinaryGraphic, path, lane.format));
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
      std::vector<std::uint64_t> actualSplineFragments;
      std::vector<RS_LineData> actualLines;
      for (RS_Entity *entity : reopened) {
        if (entity->isDeleted())
          continue;
        if (entity->rtti() == RS2::EntitySpline) {
          const auto *spline = dynamic_cast<const RS_Spline *>(entity);
          REQUIRE(spline);
          actualSplineFragments.push_back(
              RS_Spline::geometryFingerprint(spline->getData()));
        } else if (entity->rtti() == RS2::EntityLine) {
          const auto *line = dynamic_cast<const RS_Line *>(entity);
          REQUIRE(line);
          actualLines.push_back(line->getData());
        }
      }
      std::sort(actualSplineFragments.begin(), actualSplineFragments.end());
      std::sort(expectedSplineFragments.begin(), expectedSplineFragments.end());
      CHECK(actualSplineFragments == expectedSplineFragments);
      REQUIRE(actualLines.size() == expectedLines.size());
      for (const RS_LineData &expectedLine : expectedLines) {
        const auto match = std::find_if(
            actualLines.begin(), actualLines.end(),
            [&](const RS_LineData &actualLine) {
              return (actualLine.startpoint.distanceTo(expectedLine.startpoint) <=
                          endpointTolerance(actualLine.startpoint,
                                            expectedLine.startpoint) &&
                      actualLine.endpoint.distanceTo(expectedLine.endpoint) <=
                          endpointTolerance(actualLine.endpoint,
                                            expectedLine.endpoint)) ||
                     (actualLine.startpoint.distanceTo(expectedLine.endpoint) <=
                          endpointTolerance(actualLine.startpoint,
                                            expectedLine.endpoint) &&
                      actualLine.endpoint.distanceTo(expectedLine.startpoint) <=
                          endpointTolerance(actualLine.endpoint,
                                            expectedLine.startpoint));
            });
        REQUIRE(match != actualLines.end());
        actualLines.erase(match);
      }
    }
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) {
      for (const auto& lane : lc::test::drawingLanes) {
        if (!lane.isDwg())
          continue;
        const auto path = directory.file(std::to_string(generationId) +
                                         "-ordinary-" + lane.extension);
        const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
        std::size_t lineCount = 0;
        std::size_t splineCount = 0;
        for (const QJsonValue &objectValue : objects) {
          const QJsonObject object = objectValue.toObject();
          const QString entityType = object.value("entity").toString();
          if (entityType == "LINE") {
            ++lineCount;
            continue;
          }
          if (entityType != "SPLINE")
            continue;
          ++splineCount;
          const int degree = object.value("degree").toInt(-1);
          const QJsonArray knots = object.value("knots").toArray();
          const QJsonArray controls = object.value("ctrl_pts").toArray();
          CHECK(degree >= 1);
          CHECK(controls.size() >= degree + 1);
          CHECK(knots.size() == controls.size() + degree + 1);
        }
        CHECK(lineCount == expectedLineCount);
        CHECK(splineCount == expectedSplineCount);
      }
    }
#endif
    ++persistedFallbackRows;
    if (originIndex != 0)
      ++highOriginFallbackRows[originIndex - 1];
    if (outputs.size() > 1)
      ++persistedMultiBranchRows;
  };
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
  bool persistenceShardIsValid = false;
  const int persistenceShard = qEnvironmentVariableIntValue(
      "LC_OFFSET_CLIENT_HYPERBOLA_CUSP_SHARD", &persistenceShardIsValid);
  if (persistenceShardIsValid)
    REQUIRE((persistenceShard >= 0 &&
             persistenceShard < static_cast<int>(origins.size() * ratios.size())));
  for (std::size_t originIndex = 0; originIndex < origins.size();
       ++originIndex) {
    const RS_Vector &origin = origins[originIndex];
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    for (std::size_t ratioIndex = 0; ratioIndex < ratios.size(); ++ratioIndex) {
      if (persistenceShardIsValid &&
          persistenceShard != static_cast<int>(originIndex * ratios.size() + ratioIndex))
        continue;
      const double ratio = ratios[ratioIndex];
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const bool reverseBounds : {false, true}) {
          for (std::size_t widthIndex = 0;
               widthIndex < intervalHalfWidths.size(); ++widthIndex) {
            const double halfWidth = intervalHalfWidths[widthIndex];
            const LC_HyperbolaData data{origin,
                                        RS_Vector{semiMajor * std::cos(0.37),
                                                  semiMajor * std::sin(0.37)},
                                        ratio,
                                        reverseBounds ? halfWidth : -halfWidth,
                                        reverseBounds ? -halfWidth : halfWidth,
                                        oppositeBranch};
            for (const double fraction : curvatureFractions) {
              for (const double sign : {-1.0, 1.0}) {
                CAPTURE(origin.x, origin.y, ratio, halfWidth, oppositeBranch,
                        reverseBounds, fraction, sign);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{data},
                    sign * fraction * vertexRadius, 1e-4, false};
                const qint64 generationId = requestId++;
                Receipts generationReceipts;
                REQUIRE(client.get().submit(
                    {token(generationId), Req::GenerateSource{definition, {}}},
                    Client::Mode::Commit, generationReceipts.into(0)));
                rt.until([&] { return generationReceipts.calls[0] != 0; });
                const auto &generatedCompletion =
                    completed(generationReceipts.at(0), generationId, 7);
                const auto &generated =
                    std::get<Reply::Native>(generatedCompletion.reply().result);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus ==
                        Reply::OrdinaryStatus::Complete);
                REQUIRE_FALSE(generated.ordinary.empty());
                ++generatedRows;
                const bool highOriginProfile = originIndex != 0;
                if (highOriginProfile)
                  ++highOriginGeneratedRows;
                if (generated.ordinary.size() != 1) {
                  ++nativeCacheRefusals;
                  persistOrdinaryFallback(generated.ordinary, generationId,
                                          originIndex);
                  continue;
                }

                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                            cache));
                const qint64 validationId = requestId++;
                Receipts validationReceipts;
                REQUIRE(client.get().submit(
                    {token(validationId),
                     Req::ValidateSourceCache{cache, definition, {}}},
                    Client::Mode::Commit, validationReceipts.into(0)));
                rt.until([&] { return validationReceipts.calls[0] != 0; });
                const auto &validationCompletion =
                    completed(validationReceipts.at(0), validationId, 8);
                const auto &validated = std::get<Reply::Native>(
                    validationCompletion.reply().result);
                if (validated.refusal != LC_OffsetCurveRefusal::None ||
                    !validated.changed) {
                  ++nativeCacheRefusals;
                  persistOrdinaryFallback(generated.ordinary, generationId,
                                          originIndex);
                  continue;
                }

                auto admitted =
                    validationCompletion.nativeValidatedSource(attributes);
                REQUIRE(admitted);
                REQUIRE(admitted->sourceDefinition());
                CHECK(admitted->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                exactCache(admitted->getData(), cache);
                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto *layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                admitted->setLayer(layer);
                graphic.addEntity(admitted.release());
                const auto fingerprint = RS_Spline::geometryFingerprint(cache);

                for (const auto& lane : lc::test::drawingLanes) {
                  CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                  if (lane.isDwg())
                    continue;
#endif
                  const auto path = directory.file(
                      std::to_string(generationId) + "-" + lane.extension);
                  REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                  for (int pass = 0; pass < 2; ++pass) {
                    RS_Graphic reopened;
                    REQUIRE(
                        lc::test::importDrawing(reopened, path, lane.format));
                    LC_OffsetCurve *reopenedOffset = nullptr;
                    for (RS_Entity *entity : reopened) {
                      if (entity->isDeleted() ||
                          entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                      REQUIRE(reopenedOffset == nullptr);
                      reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
                    }
                    REQUIRE(reopenedOffset);
                    REQUIRE(reopenedOffset->sourceDefinition());
                    CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                          LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                    CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                          definition.signedDistance);
                    CHECK(RS_Spline::geometryFingerprint(
                              reopenedOffset->getData()) == fingerprint);
                    const auto *reopenedData = std::get_if<LC_HyperbolaData>(
                        &reopenedOffset->sourceDefinition()->source.value);
                    REQUIRE(reopenedData);
                    CHECK(reopenedData->center.distanceTo(data.center) < 1e-9);
                    CHECK(reopenedData->majorP.distanceTo(data.majorP) < 1e-9);
                    CHECK(reopenedData->ratio == data.ratio);
                    CHECK(reopenedData->angle1 == data.angle1);
                    CHECK(reopenedData->angle2 == data.angle2);
                    CHECK(reopenedData->reversed == data.reversed);
                    if (pass == 0)
                      REQUIRE(
                          lc::test::exportDrawing(reopened, path, lane.format));
                  }
#ifdef DWGSUPPORT
                  if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                    const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                    CHECK(std::any_of(
                        objects.begin(), objects.end(),
                        [](const QJsonValue &objectValue) {
                          const QJsonObject object = objectValue.toObject();
                          if (object.value("entity").toString() != "SPLINE")
                            return false;
                          bool offsetApp = false;
                          bool typedSource = false;
                          for (const QJsonValue &record :
                               object.value("eed").toArray()) {
                            const QString value =
                                record.toObject().value("value").toString();
                            offsetApp = offsetApp || value == "LC_OFFSET_CURVE";
                            typedSource =
                                typedSource || value == "TYPED_SOURCE";
                          }
                          return offsetApp && typedSource;
                        }));
                  }
#endif
                }
                ++persistedRows;
              }
            }
          }
        }
      }
    }
  }
  const std::size_t baseOriginRows = ratios.size() * intervalHalfWidths.size() *
                                     2 * 2 * curvatureFractions.size() * 2;
  const std::size_t highOriginRows =
      (origins.size() - 1) * ratios.size() * 2 * 2 * intervalHalfWidths.size() *
      curvatureFractions.size() * 2;
  if (persistenceShardIsValid) {
    const std::size_t rowsPerRatio =
        2 * 2 * intervalHalfWidths.size() * curvatureFractions.size() * 2;
    const std::size_t originIndex =
        static_cast<std::size_t>(persistenceShard) / ratios.size();
    CHECK(generatedRows == rowsPerRatio);
    CHECK(highOriginGeneratedRows == (originIndex == 0 ? 0 : rowsPerRatio));
    if (originIndex > 0)
      CHECK(highOriginFallbackRows[originIndex - 1] > 0);
  } else {
    CHECK(generatedRows == baseOriginRows + highOriginRows);
    CHECK(highOriginGeneratedRows == highOriginRows);
    CHECK(highOriginFallbackRows[0] > 0);
    CHECK(highOriginFallbackRows[1] > 0);
    CHECK(highOriginFallbackRows[2] > 0);
  }
  CHECK(persistedRows > 0);
  CHECK(persistedFallbackRows > 0);
  CHECK(persistedMultiBranchRows > 0);
  CHECK(persistedRows + nativeCacheRefusals == generatedRows);
}

TEST_CASE("asymmetric hyperbola intervals persist across DXF and DWG lanes",
          "[lc-offsetcurve][worker-client][hyperbola][cusp][asymmetric]["
          "persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory(
      "offset-hyperbola-asymmetric-persistence");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  constexpr std::array<std::pair<double, double>, 4> intervals{
      {{-0.4, 0.8}, {-0.8, 0.4}, {0.0, 0.8}, {-0.8, 0.0}}};
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
#ifdef DWGSUPPORT
  const QString libreDwgReader = lc::test::findDwgReader();
#endif
  qint64 requestId = 250000;
  std::size_t persistedRows = 0;
  for (std::size_t originIndex = 0; originIndex < origins.size();
       ++originIndex) {
    const RS_Vector &origin = origins[originIndex];
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    constexpr double ratio = 0.2;
    const double vertexRadius = semiMajor * ratio * ratio;
    const std::size_t intervalCount = intervals.size();
    for (std::size_t intervalIndex = 0; intervalIndex < intervalCount;
         ++intervalIndex) {
      const auto [intervalStart, intervalEnd] = intervals[intervalIndex];
      for (const bool reverseBounds : {false, true}) {
        for (const bool oppositeBranch : {false, true}) {
          for (const double sign : {-1.0, 1.0}) {
            const LC_HyperbolaData data{
                origin,
                RS_Vector{semiMajor * std::cos(0.37),
                          semiMajor * std::sin(0.37)},
                ratio,
                reverseBounds ? intervalEnd : intervalStart,
                reverseBounds ? intervalStart : intervalEnd,
                oppositeBranch};
            const double tolerance = veryHighOrigin ? 0.05 : 1e-4;
            const std::array<double, 2> fractions{{0.25, 1.0}};
            const std::size_t fractionCount = veryHighOrigin ? 2 : 1;
            for (std::size_t fractionIndex = 0; fractionIndex < fractionCount;
                 ++fractionIndex) {
              const double fraction = fractions[fractionIndex];
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{data}, sign * vertexRadius * fraction,
                  tolerance, false};
              CAPTURE(originIndex, intervalStart, intervalEnd, reverseBounds,
                      oppositeBranch, sign, fraction);

              const qint64 generationId = requestId++;
              Receipts generationReceipts;
              REQUIRE(client.get().submit(
                  {token(generationId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generationReceipts.into(0)));
              rt.until([&] { return generationReceipts.calls[0] != 0; });
              const auto &generationCompletion =
                  completed(generationReceipts.at(0), generationId, 7);
              const auto &generated =
                  std::get<Reply::Native>(generationCompletion.reply().result);
              REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
              REQUIRE(generated.ordinaryStatus ==
                      Reply::OrdinaryStatus::Complete);
              REQUIRE(generated.ordinary.size() == 1);
              RS_SplineData cache;
              REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                          cache));

              const qint64 validationId = requestId++;
              Receipts validationReceipts;
              REQUIRE(client.get().submit(
                  {token(validationId),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validationReceipts.into(0)));
              rt.until([&] { return validationReceipts.calls[0] != 0; });
              const auto &validationCompletion =
                  completed(validationReceipts.at(0), validationId, 8);
              const auto &validated =
                  std::get<Reply::Native>(validationCompletion.reply().result);
              REQUIRE(validated.refusal == LC_OffsetCurveRefusal::None);
              REQUIRE(validated.changed);
              auto admitted =
                  validationCompletion.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());

              RS_Graphic graphic;
              graphic.initForNewDocument();
              auto *layer = new RS_Layer("Offset");
              graphic.addLayer(layer);
              admitted->setLayer(layer);
              graphic.addEntity(admitted.release());
              const auto fingerprint = RS_Spline::geometryFingerprint(cache);
              for (const auto& lane : lc::test::drawingLanes) {
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.isDwg())
                  continue;
#endif
                const auto path = directory.file(std::to_string(generationId) +
                                                 "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                for (int pass = 0; pass < 2; ++pass) {
                  RS_Graphic reopened;
                  REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                  LC_OffsetCurve *reopenedOffset = nullptr;
                  for (RS_Entity *entity : reopened) {
                    if (entity->isDeleted() ||
                        entity->rtti() != RS2::EntityOffsetCurve)
                      continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
                  }
                  REQUIRE(reopenedOffset);
                  REQUIRE(reopenedOffset->sourceDefinition());
                  CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                        definition.signedDistance);
                  CHECK(RS_Spline::geometryFingerprint(
                            reopenedOffset->getData()) == fingerprint);
                  const auto *reopenedData = std::get_if<LC_HyperbolaData>(
                      &reopenedOffset->sourceDefinition()->source.value);
                  REQUIRE(reopenedData);
                  CHECK(reopenedData->center.distanceTo(data.center) < 1e-9);
                  CHECK(reopenedData->majorP.distanceTo(data.majorP) < 1e-9);
                  CHECK(reopenedData->ratio == data.ratio);
                  CHECK(reopenedData->angle1 == data.angle1);
                  CHECK(reopenedData->angle2 == data.angle2);
                  CHECK(reopenedData->reversed == data.reversed);
                  CHECK(reopenedOffset->sourceDefinition()->relativeTolerance == definition.relativeTolerance);
                  if (pass == 0)
                    REQUIRE(
                        lc::test::exportDrawing(reopened, path, lane.format));
                }
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                  const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                  CHECK(std::any_of(
                      objects.begin(), objects.end(),
                      [](const QJsonValue &value) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() != "SPLINE")
                          return false;
                        bool offsetApp = false;
                        bool typedSource = false;
                        for (const QJsonValue &record :
                             object.value("eed").toArray()) {
                          const QString entry =
                              record.toObject().value("value").toString();
                          offsetApp = offsetApp || entry == "LC_OFFSET_CURVE";
                          typedSource = typedSource || entry == "TYPED_SOURCE";
                        }
                        return offsetApp && typedSource;
                      }));
                }
#endif
              }
              ++persistedRows;
            }
          }
        }
      }
    }
  }
  CHECK(persistedRows == origins.size() * intervals.size() * 2 * 2 * 2 +
                             intervals.size() * 2 * 2 * 2);
}

TEST_CASE(
    "high-origin bounded hyperbola cusp results persist across file lanes",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][large-origin]["
    "persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-hyperbola-high-origin");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  const std::array<RS_Vector, 3> origins{{{1e6, -1e6},
                                         {1e9, -2e9},
                                         {1e12, -2e12}}};

#ifdef DWGSUPPORT
  const QString libreDwgReader = lc::test::findDwgReader();
#endif

  qint64 requestId = 220000;
  std::size_t admittedRows = 0;
  for (const RS_Vector &origin : origins) {
    const bool veryHighOrigin = std::abs(origin.x) > 1e11 ||
                                std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    for (const double ratio : {0.05, 0.2}) {
      const LC_HyperbolaData data{
          origin, {semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
          ratio,  -0.4,
          0.4,    false};
      const LC_OffsetSourceGeometry source{data};
      REQUIRE(source.isWellFormed());
      const double vertexRadius = data.majorP.magnitude() * ratio * ratio;
      for (const double fraction : {0.5, 1.0, 1.5}) {
        for (const double sign : {-1.0, 1.0}) {
          const double signedDistance = sign * fraction * vertexRadius;
          CAPTURE(origin.x, origin.y, ratio, fraction, sign, signedDistance);
          const double requestedTolerance = veryHighOrigin ? 0.05 : 1e-4;
          const LC_OffsetSourceDefinition definition{
              source, signedDistance, requestedTolerance, false};
          const qint64 generationId = requestId++;
          Receipts generationReceipts;
          REQUIRE(client.get().submit(
              {token(generationId), Req::GenerateSource{definition, {}}},
              Client::Mode::Commit, generationReceipts.into(0)));
          rt.until([&] { return generationReceipts.calls[0] != 0; });
          const auto &generationCompletion =
              completed(generationReceipts.at(0), generationId, 7);
          const auto &generated =
              std::get<Reply::Native>(generationCompletion.reply().result);
          REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
          REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
          REQUIRE_FALSE(generated.ordinary.empty());

          RS_SplineData cache;
          REQUIRE(
              LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
          const qint64 validationId = requestId++;
          Receipts validationReceipts;
          REQUIRE(client.get().submit(
              {token(validationId),
               Req::ValidateSourceCache{cache, definition, {}}},
              Client::Mode::Commit, validationReceipts.into(0)));
          rt.until([&] { return validationReceipts.calls[0] != 0; });
          const auto &validationCompletion =
              completed(validationReceipts.at(0), validationId, 8);
          const auto &validated =
              std::get<Reply::Native>(validationCompletion.reply().result);
          REQUIRE(validated.refusal == LC_OffsetCurveRefusal::None);
          REQUIRE(validated.changed);
          auto admitted =
              validationCompletion.nativeValidatedSource(attributes);
          REQUIRE(admitted);
          ++admittedRows;

          RS_Graphic graphic;
          graphic.initForNewDocument();
          auto *layer = new RS_Layer("Offset");
          graphic.addLayer(layer);
          REQUIRE(admitted->sourceDefinition());
          CHECK(admitted->sourceDefinition()->source.kind() ==
                LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
          CHECK(admitted->sourceDefinition()->signedDistance == signedDistance);
          exactCache(admitted->getData(), cache);
          const std::uint64_t expectedFingerprint =
              RS_Spline::geometryFingerprint(admitted->getData());
          admitted->setLayer(layer);
          graphic.addEntity(admitted.release());

          for (const auto& lane : lc::test::drawingLanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.isDwg())
              continue;
#endif
            const auto path = directory.file(std::to_string(generationId) +
                                             "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            std::vector<std::uint64_t> actualFragments;
            LC_OffsetCurve *reopenedOffset = nullptr;
            for (RS_Entity *entity : reopened) {
              if (entity->isDeleted())
                continue;
              if (entity->rtti() == RS2::EntityOffsetCurve) {
                REQUIRE(reopenedOffset == nullptr);
                reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
              } else if (entity->rtti() == RS2::EntitySpline) {
                const auto *spline = dynamic_cast<RS_Spline *>(entity);
                REQUIRE(spline);
                actualFragments.push_back(
                    RS_Spline::geometryFingerprint(spline->getData()));
              }
            }
            REQUIRE(reopenedOffset);
            REQUIRE(reopenedOffset->sourceDefinition());
            CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
            CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                  signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                  expectedFingerprint);
            CHECK(actualFragments.empty());

#ifdef DWGSUPPORT
            if (!libreDwgReader.isEmpty() && lane.isDwg()) {
              const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
              std::size_t splineCount = 0;
              bool hasOffsetApp = false;
              bool hasTypedSource = false;
              for (const QJsonValue &objectValue : objects) {
                const QJsonObject object = objectValue.toObject();
                if (object.value("entity").toString() != "SPLINE")
                  continue;
                ++splineCount;
                for (const QJsonValue &record : object.value("eed").toArray()) {
                  const QString value =
                      record.toObject().value("value").toString();
                  hasOffsetApp = hasOffsetApp || value == "LC_OFFSET_CURVE";
                  hasTypedSource = hasTypedSource || value == "TYPED_SOURCE";
                }
              }
              CHECK(splineCount == 1);
              CHECK(hasOffsetApp);
              CHECK(hasTypedSource);
            }
#endif
          }
        }
      }
    }
  }
  CHECK(admittedRows == origins.size() * 2 * 3 * 2);
}

TEST_CASE("Tangent-constrained fit-point spline-points trim runs through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][fit-points][tangents][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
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

    std::array<LC_SplinePointsData, 5> profiles;
    profiles[0] = source.getData();
    LC_SplinePoints reversed{nullptr, profiles[0]};
    reversed.revertDirection();
    REQUIRE(reversed.fitTangentsMatchCurve());
    profiles[1] = reversed.getData();
    LC_SplinePoints affine{nullptr, profiles[0]};
    affine.scale({0, 0}, {1.5, 0.75});
    REQUIRE(affine.fitTangentsMatchCurve());
    profiles[2] = affine.getData();
    LC_SplinePointsData repeatedFitPoints{false, false};
    repeatedFitPoints.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[3] = repeatedFitPoints;
    LC_SplinePointsData separatedRepeatedFitPoints{false, false};
    separatedRepeatedFitPoints.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0},
                                                {3, 1}, {3, 1}, {4, 0}};
    profiles[4] = separatedRepeatedFitPoints;

    const std::array<double, 2> distances{{0.2, 0.5}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints profile{nullptr, profiles[profileIndex]};
        LC_CurveJet midpoint;
        for (double parameter = 0.1; parameter < static_cast<double>(profile.getSegmentCount()); parameter += 0.1) {
            if (profile.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, midpoint) &&
                midpoint.first.magnitude() > 0.0) {
                break;
            }
        }
        REQUIRE(midpoint.first.magnitude() > 0.0);
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        REQUIRE(normal.magnitude() > 0.0);
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};

        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(distanceIndex, side);
                const std::size_t requestId = 1 + profileIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distances[distanceIndex]; data.number = 1;
                data.multipleCopies = true; data.keepOriginals = true;
                LC_OffsetBatchPreparation prepared{data, {&profile}, false, {}};
                LC_DocumentModificationBatch batch;

                REQUIRE_FALSE(prepared.advance(batch));
                CHECK(prepared.pendingSource() == &profile);
                auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& operation = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                      LC_OffsetSourceGeometry::Kind::SplinePoints);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &profile);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                CHECK_FALSE(profile.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}

TEST_CASE("Repeated fit-point trims round-trip through DXF and DWG",
          "[lc-offsetcurve][worker-client][fit-points][trim][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-repeated-fit-point-trim");
    auto& rt = runtime();
    OwnedClient owned{rt};
    LC_SplinePointsData sourceData{false, false};
    sourceData.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0},
                               {3, 1}, {3, 1}, {4, 0}};
    LC_SplinePointsData leadingRepeated = sourceData;
    leadingRepeated.splinePoints = {{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    LC_SplinePointsData trailingRepeated = sourceData;
    trailingRepeated.splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}};
    LC_SplinePointsData closedRepeated{true, false};
    closedRepeated.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, 0}};
    LC_SplinePointsData closedInteriorRepeated{true, false};
    closedInteriorRepeated.splinePoints = {{0, 0}, {10, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData closedNearCoincident{true, false};
    closedNearCoincident.splinePoints = {{0, 0}, {10, 0}, {10.001, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData openNearCoincident{false, false};
    openNearCoincident.splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    std::array<LC_SplinePointsData, 27> sourceProfiles{{sourceData, sourceData,
                                                      leadingRepeated, trailingRepeated,
                                                      closedRepeated, closedInteriorRepeated,
                                                      closedNearCoincident, openNearCoincident}};
    std::reverse(sourceProfiles[1].splinePoints.begin(), sourceProfiles[1].splinePoints.end());
    const std::array<double, 3> conditioningScales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> conditioningOrigins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    for (std::size_t transformIndex = 0; transformIndex < conditioningScales.size(); ++transformIndex) {
        const double scale = conditioningScales[transformIndex];
        const RS_Vector origin = conditioningOrigins[transformIndex] * scale;
        const bool reflected = transformIndex == 2;
        LC_SplinePointsData openBoundary{false, false};
        openBoundary.fitTolerance = 1e-8 * scale;
        openBoundary.splinePoints = {{0, 0}, {1, 1}, {1.000051, 1.000051}, {2, 0}, {3, 1}};
        LC_SplinePointsData closedBoundary{true, false};
        closedBoundary.fitTolerance = 1e-8 * scale;
        closedBoundary.splinePoints = {{0, 0}, {10, 0}, {10.00051, 0}, {13, 8}, {4, 13}, {-3, 8}};
        for (LC_SplinePointsData* profile : {&openBoundary, &closedBoundary}) {
            for (RS_Vector& point : profile->splinePoints) {
                point.x = origin.x + scale * point.x;
                point.y = origin.y + scale * (reflected ? -point.y : point.y);
            }
        }
        sourceProfiles[8 + transformIndex * 2] = openBoundary;
        sourceProfiles[9 + transformIndex * 2] = closedBoundary;
    }
    const double openPlacementGap = 2e-4;
    const double closedPlacementGap = 2e-3;
    sourceProfiles[14] = LC_SplinePointsData{false, false};
    sourceProfiles[14].splinePoints = {{0, 0}, {openPlacementGap, 0}, {1, 1}, {2, 0}, {3, 1}};
    sourceProfiles[15] = LC_SplinePointsData{false, false};
    sourceProfiles[15].splinePoints = {{0, 0}, {1, 1}, {1 + openPlacementGap, 1 + openPlacementGap}, {2, 0}, {3, 1}};
    sourceProfiles[16] = LC_SplinePointsData{false, false};
    sourceProfiles[16].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + openPlacementGap, 1}};
    sourceProfiles[17] = sourceProfiles[15];
    std::reverse(sourceProfiles[17].splinePoints.begin(), sourceProfiles[17].splinePoints.end());
    sourceProfiles[18] = LC_SplinePointsData{true, false};
    sourceProfiles[18].splinePoints = {{0, 0}, {closedPlacementGap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[19] = LC_SplinePointsData{true, false};
    sourceProfiles[19].splinePoints = {{0, 0}, {10, 0}, {10 + closedPlacementGap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[20] = LC_SplinePointsData{true, false};
    sourceProfiles[20].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + closedPlacementGap, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[21] = LC_SplinePointsData{true, false};
    sourceProfiles[21].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, closedPlacementGap}};
    sourceProfiles[22] = LC_SplinePointsData{true, false};
    sourceProfiles[22].splinePoints = {{-5, -3}, {5, 3}, {-5, 3}, {5, -3}};
    sourceProfiles[23] = sourceProfiles[22];
    for (RS_Vector& point : sourceProfiles[23].splinePoints) {
        const double reflectedY = -point.y;
        point = {-18.0 + 0.5 * (point.x * std::cos(0.41) - reflectedY * std::sin(0.41)),
                 27.0 + 0.5 * (point.x * std::sin(0.41) + reflectedY * std::cos(0.41))};
    }
    std::reverse(sourceProfiles[23].splinePoints.begin(), sourceProfiles[23].splinePoints.end());
    sourceProfiles[24] = LC_SplinePointsData{true, false};
    constexpr double starPi = 3.14159265358979323846;
    for (const std::size_t vertex : {0U, 2U, 4U, 1U, 3U}) {
        const double angle = -starPi / 2.0 + 2.0 * starPi * static_cast<double>(vertex) / 5.0;
        sourceProfiles[24].splinePoints.emplace_back(8.0 * std::cos(angle),
                                                      8.0 * std::sin(angle));
    }
    sourceProfiles[25] = sourceProfiles[24];
    const RS_Vector repeatedStarPoint = sourceProfiles[25].splinePoints[1];
    sourceProfiles[25].splinePoints.insert(sourceProfiles[25].splinePoints.begin() + 2,
                                           repeatedStarPoint);
    sourceProfiles[26] = sourceProfiles[24];
    for (RS_Vector& point : sourceProfiles[26].splinePoints) {
        const double reflectedY = -point.y;
        point = {1.0e6 + 1.25 * (point.x * std::cos(0.73) - reflectedY * std::sin(0.73)),
                 -2.0e6 + 1.25 * (point.x * std::sin(0.73) + reflectedY * std::cos(0.73))};
    }
    std::reverse(sourceProfiles[26].splinePoints.begin(), sourceProfiles[26].splinePoints.end());
    for (std::size_t profileIndex = 14; profileIndex < sourceProfiles.size(); ++profileIndex)
        sourceProfiles[profileIndex].fitTolerance = 1e-8;
    const std::array<double, 2> distances{{0.2, 0.5}};
    const std::array<double, 2> sides{{1.0, -1.0}};
#ifdef DWGSUPPORT
    const QString libreDwgReader = lc::test::findDwgReader();
#endif

    std::size_t fixture = 0;
    for (std::size_t profileIndex = 0; profileIndex < sourceProfiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, sourceProfiles[profileIndex]};
        LC_CurveJet sourceJet;
        REQUIRE(source.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, sourceJet));
        REQUIRE(sourceJet.first.magnitude() > 0.0);
        const RS_Vector leftNormal{-sourceJet.first.y / sourceJet.first.magnitude(), sourceJet.first.x / sourceJet.first.magnitude()};
        const double distanceScale = profileIndex == 7 ? 0.1
            : profileIndex >= 24 && profileIndex <= 26 ? 1.0
            : profileIndex >= 14 ? ((profileIndex % 2 == 0) ? 0.01 : 0.1)
            : profileIndex >= 8 ? conditioningScales[(profileIndex - 8) / 2] *
                                     ((profileIndex % 2 == 0) ? 0.1 : 1.0)
                                : 1.0;
        const double pickScale = profileIndex >= 8 && profileIndex < 14
            ? conditioningScales[(profileIndex - 8) / 2]
            : 1.0;
        for (const double distance : distances) {
            for (const double side : sides) {
                const double actualDistance = distance * distanceScale;
                CAPTURE(distance, actualDistance, side);
                RS_OffsetData offset;
                offset.coord = sourceJet.point + leftNormal * (side * 8.0 * pickScale);
                offset.distance = actualDistance;
                offset.number = 1;
                offset.multipleCopies = true;
                offset.keepOriginals = true;
                offset.sideFallback = offset.coord;
                LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
                LC_DocumentModificationBatch batch;
                REQUIRE_FALSE(prepared.advance(batch));
                const qint64 requestId = static_cast<qint64>(fixture + 1);
                const auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& produce = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(produce.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(produce.source).kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
                Receipts receipts;
                REQUIRE(owned.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                REQUIRE(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());

                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* offsetLayer = new RS_Layer("Offset");
                graphic.addLayer(offsetLayer);
                std::vector<RS_SplineData> expected;
                for (const RS_Entity* generated : batch.entitiesToAdd) {
                    REQUIRE(generated);
                    const auto* spline = dynamic_cast<const RS_Spline*>(generated);
                    REQUIRE(spline);
                    expected.push_back(spline->getData());
                    auto copy = std::unique_ptr<RS_Entity>{generated->clone()};
                    REQUIRE(copy);
                    copy->setLayer(offsetLayer);
                    graphic.addEntity(copy.release());
                }
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
                CHECK_FALSE(source.isDeleted());

                for (const auto& lane : lc::test::drawingLanes) {
#ifndef DWGSUPPORT
                    if (lane.isDwg())
                        continue;
#endif
                    CAPTURE(lane.extension);
                    const auto path = directory.file(std::to_string(fixture) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
                    if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                        const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                        std::vector<bool> matchedObjects(static_cast<std::size_t>(objects.size()), false);
                        for (const RS_SplineData& wanted : expected) {
                            bool found = false;
                            for (qsizetype objectIndex = 0; objectIndex < objects.size(); ++objectIndex) {
                                if (matchedObjects[static_cast<std::size_t>(objectIndex)])
                                    continue;
                                const QJsonObject object = objects[objectIndex].toObject();
                                if (object.value("entity").toString() != "SPLINE" || object.value("degree").toInt() != wanted.degree)
                                    continue;
                                const QJsonArray knots = object.value("knots").toArray();
                                const QJsonArray controls = object.value("ctrl_pts").toArray();
                                if (knots.size() != static_cast<qsizetype>(wanted.knotslist.size()) ||
                                    controls.size() != static_cast<qsizetype>(wanted.controlPoints.size()))
                                    continue;
                                bool matches = true;
                                for (qsizetype i = 0; i < knots.size() && matches; ++i)
                                    matches = std::abs(knots[i].toDouble() - wanted.knotslist[static_cast<std::size_t>(i)]) <= 1e-10;
                                for (qsizetype i = 0; i < controls.size() && matches; ++i) {
                                    const std::size_t index = static_cast<std::size_t>(i);
                                    const QJsonObject point = controls[i].toObject();
                                    const double weight = wanted.weights.empty() ? 1.0 : wanted.weights[index];
                                    matches = std::abs(point.value("x").toDouble() - wanted.controlPoints[index].x) <= 1e-9 &&
                                        std::abs(point.value("y").toDouble() - wanted.controlPoints[index].y) <= 1e-9 &&
                                        std::abs(point.value("z").toDouble() - wanted.controlPoints[index].z) <= 1e-9 &&
                                        std::abs(point.value("w").toDouble(1.0) - weight) <= 1e-9;
                                }
                                if (matches) {
                                    matchedObjects[static_cast<std::size_t>(objectIndex)] = true;
                                    found = true;
                                    break;
                                }
                            }
                            CHECK(found);
                        }
                    }
#endif
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<RS_SplineData> actual;
                    for (const RS_Entity* entity : reopened) {
                        if (entity->isDeleted() || !entity->getLayer() || entity->getLayer()->getName() != "Offset")
                            continue;
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        actual.push_back(spline->getData());
                    }
                    REQUIRE(actual.size() == expected.size());
                    for (std::size_t i = 0; i < expected.size(); ++i) {
                        REQUIRE(actual[i].degree == expected[i].degree);
                        REQUIRE(actual[i].knotslist.size() == expected[i].knotslist.size());
                        REQUIRE(actual[i].weights.size() == expected[i].weights.size());
                        REQUIRE(actual[i].controlPoints.size() == expected[i].controlPoints.size());
                        for (std::size_t knot = 0; knot < expected[i].knotslist.size(); ++knot)
                            CHECK(std::abs(actual[i].knotslist[knot] - expected[i].knotslist[knot]) <= 1e-9);
                        for (std::size_t weight = 0; weight < expected[i].weights.size(); ++weight)
                            CHECK(std::abs(actual[i].weights[weight] - expected[i].weights[weight]) <= 1e-9);
                        for (std::size_t point = 0; point < expected[i].controlPoints.size(); ++point)
                            CHECK(actual[i].controlPoints[point].distanceTo(expected[i].controlPoints[point]) <= 1e-8);
                    }
                }
                ++fixture;
            }
        }
    }
}

TEST_CASE("All-coincident fit-point trims fail closed through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][fit-points][singular]"
          "[trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::array<LC_SplinePointsData, 1> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        const auto originalData = source.getData();
        RS_OffsetData data;
        data.coord = {0.5, 0.5};
        data.distance = 0.2;
        data.number = 1;
        data.multipleCopies = true;
        data.keepOriginals = true;
        LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
        LC_DocumentModificationBatch batch;

        REQUIRE_FALSE(prepared.advance(batch));
        CHECK(prepared.pendingSource() == &source);
        auto request = prepared.request(token(1 + profileIndex));
        REQUIRE(request);
        REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
        const auto& operation = std::get<Req::Produce>(request->operation);
        REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
        CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);

        Receipts receipts;
        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), 1 + profileIndex, 5);
        const auto* result = std::get_if<Reply::Produced>(&completion.reply().result);
        REQUIRE(result);
        CHECK(result->outputStatus == Reply::OrdinaryStatus::None);
        CHECK(result->source.status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(result->source.copiesMade == 0);
        CHECK(result->source.engineStatus != LC_CurveOffsetStatus::Ok);
        CHECK(result->outputs.empty());

        REQUIRE(prepared.accept(completion));
        REQUIRE(prepared.advance(batch));
        REQUIRE(prepared.outcome().sources.size() == 1);
        CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK_FALSE(prepared.outcome().sources.front().complete());
        CHECK(batch.entitiesToAdd.empty());
        CHECK(batch.entitiesToDelete.empty());
        CHECK_FALSE(source.isDeleted());
        CHECK(source.getData().splinePoints == originalData.splinePoints);
        CHECK(source.getData().controlPoints == originalData.controlPoints);
        prepared.release();
    }
}

TEST_CASE("Stationary control-point spline-points trim runs through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][spline-points][stationary][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    const auto makeProfile = [](std::vector<RS_Vector> controls) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = std::move(controls);
        return data;
    };
    const std::array<LC_SplinePointsData, 5> profiles{{
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                     {3, 1}, {3, 1}, {3, 1}, {4, 0}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                     {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}}),
        makeProfile({{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}}),
        makeProfile({{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}})
    }};
    const std::array<double, 2> distances{{0.2, 0.5}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        const std::vector<RS_Vector> originalControls = source.getData().controlPoints;
        LC_CurveJet midpoint;
        const double endParameter = static_cast<double>(source.getSegmentCount());
        for (double parameter = 0.1; parameter < endParameter; parameter += 0.1) {
            if (source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, midpoint) &&
                midpoint.first.magnitude() > 0.0) {
                break;
            }
        }
        REQUIRE(midpoint.first.magnitude() > 0.0);
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};

        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(distanceIndex, side);
                const std::size_t requestId = 1 + profileIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distances[distanceIndex]; data.number = 1;
                data.multipleCopies = true; data.keepOriginals = true;
                LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
                LC_DocumentModificationBatch batch;

                REQUIRE_FALSE(prepared.advance(batch));
                CHECK(prepared.pendingSource() == &source);
                auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& operation = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                      LC_OffsetSourceGeometry::Kind::SplinePoints);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &source);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                CHECK(source.getData().controlPoints == originalControls);
                CHECK_FALSE(source.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}
