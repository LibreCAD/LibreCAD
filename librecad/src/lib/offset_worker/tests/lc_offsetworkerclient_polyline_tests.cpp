/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Worker client polyline offsets: self-crossing regions, bulges and region outcomes.

#include "lc_offsetworkerclient_fixture.h"
#include "lc_offsetfiletestsupport.h"

TEST_CASE("Modify produces the same ordinary polyline offsets directly and through the joined worker",
          "[lc-offsetcurve][worker-client][polyline][area][join]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    RS_Layer layer{QStringLiteral("area boundary")};
    RS_Polyline path;
    RS_OffsetData data;
    data.mode = LC_OffsetMode::Area;
    data.asOffsetCurve = true; // Neither polyline mode turns the result into a native definition.
    data.distance = .6;
    data.coord = {1, 2};
    enum class Shape { Neck, Star, Square, Ring };
    const Shape shape = GENERATE(Shape::Neck, Shape::Star, Shape::Square, Shape::Ring);
    if (shape == Shape::Ring) {
        path.addVertex({0, 0}, 1.);
        path.addVertex({4, 0}, 1.);
        data.coord = {0, 0};
        data.sideFallback = {2, 0};
    } else if (shape == Shape::Square) {
        for (const auto& p : std::vector<RS_Vector>{{0, 0}, {4, 0}, {4, 4}, {0, 4}}) path.addVertex(p);
    } else if (shape == Shape::Star) {
        for (int index : {0, 2, 4, 1, 3}) {
            const double angle = -.5 * M_PI + 2. * M_PI * index / 5.;
            path.addVertex({10. * std::cos(angle), 10. * std::sin(angle)});
        }
        data.distance = .2;
        data.coord = {0, 0};
    } else {
        for (const auto& p : std::vector<RS_Vector>{{0,0}, {4,0}, {4,1.5}, {8,1.5}, {8,0}, {12,0},
                                                   {12,4}, {8,4}, {8,2.5}, {4,2.5}, {4,4}, {0,4}})
            path.addVertex(p);
    }
    path.setClosed(true);
    path.endPolyline();
    path.setLayer(&layer);
    path.firstEntity()->revertDirection();
    const auto firstStart = path.firstEntity()->getStartpoint();
    LC_OffsetPreviewCache cache;
    qint64 id = 0;
    const auto compare = [&](const QList<RS_Entity*>& sources, const LC_OffsetBatchLimits& limits,
                             LC_OffsetSourceStatus status, const std::vector<std::size_t>& counts) {
        CAPTURE(shape, data.mode, data.join, data.fillRule, data.distance, limits.perSource.maxOutputEntities,
                limits.maxDeepEntitiesPerRequest);
        LC_DocumentModificationBatch direct;
        const auto expected = RS_Modification::offsetWithOutcome(data, sources, false, limits, direct, &cache);
        std::vector<std::unique_ptr<RS_Entity>> roots;
        for (auto* root : direct.entitiesToAdd) roots.emplace_back(root);
        REQUIRE(expected.sources.size() == sources.size());
        const auto& ref = expected.sources.front();
        REQUIRE(ref.status == status);
        REQUIRE(ref.copyOutputCounts == counts);

        LC_OffsetBatchPreparation staged{data, sources, false, limits};
        LC_DocumentModificationBatch batch;
        REQUIRE_FALSE(staged.advance(batch, &cache));
        CHECK(batch.entitiesToAdd.empty());
        CHECK(staged.pendingSource() == sources.front());
        auto request = staged.request(token(++id), &cache);
        REQUIRE(request);
        const auto* op = std::get_if<Req::Produce>(&request->operation);
        REQUIRE(op);
        CHECK(op->mode == data.mode);
        CHECK(op->join == (data.mode == LC_OffsetMode::Curve ? data.join : LC_OffsetJoin::Miter));
        CHECK(op->fillRule == data.fillRule);
        CHECK_FALSE(op->asOffsetCurve);
        CHECK(op->minimum == path.getMin());
        CHECK(op->maximum == path.getMax());
        Receipts receipts;
        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        REQUIRE(staged.accept(completed(receipts.at(0), id, 5)));
        REQUIRE(staged.advance(batch, &cache));
        REQUIRE(staged.outcome().sources.size() == sources.size());
        const auto& row = staged.outcome().sources.front();
        CHECK(row.source == sources.front());
        CHECK(row.status == status);
        CHECK(row.stoppedBy == ref.stoppedBy);
        CHECK(row.engineStatus == ref.engineStatus);
        CHECK(row.resolvedSide == ref.resolvedSide);
        CHECK(row.copyOutputCounts == counts);
        CHECK(row.cacheEngineRuns == ref.cacheEngineRuns);
        CHECK(row.reusedCacheCopies == 0);
        CHECK(row.adoptionAttempts == 0);
        CHECK(row.usage.deepEntities == ref.usage.deepEntities);
        CHECK(row.attemptedOutputUsage.outputEntities == ref.attemptedOutputUsage.outputEntities);
        CHECK(batch.entitiesToDelete == direct.entitiesToDelete);
        REQUIRE(std::size_t(batch.entitiesToAdd.size()) == roots.size());
        for (qsizetype i = 0; i < batch.entitiesToAdd.size(); ++i) {
            const auto* output = batch.entitiesToAdd.at(i);
            CHECK(output->getLayer(false) == roots[i]->getLayer(false));
            if (data.mode == LC_OffsetMode::Curve) {
                REQUIRE(output->rtti() == RS2::EntityPolyline);
                const auto actual = LC_OffsetSourceGeometry::captureForGeneration(*output);
                const auto wanted = LC_OffsetSourceGeometry::captureForGeneration(*roots[i]);
                REQUIRE(actual);
                REQUIRE(wanted);
                CHECK(Req::Values::encodeProducedGeometry(*actual) == Req::Values::encodeProducedGeometry(*wanted));
                CHECK(std::get<LC_OffsetPolylineData>(actual->value).closed == op->polyline()->closed);
                continue;
            }
            REQUIRE(output->rtti() == RS2::EntitySpline);
            REQUIRE(roots[i]->rtti() == RS2::EntitySpline);
            CHECK(output->getLayer(false) == &layer);
            CHECK(RS_Spline::geometryFingerprint(static_cast<const RS_Spline*>(output)->getData()) ==
                  RS_Spline::geometryFingerprint(static_cast<const RS_Spline*>(roots[i].get())->getData()));
        }
        const auto published = batch.entitiesToAdd;
        REQUIRE(staged.advance(batch, &cache));
        CHECK(batch.entitiesToAdd == published);
        for (qsizetype i = 0; i < sources.size(); ++i) {
            const auto& actual = staged.outcome().sources.at(i);
            const auto& wanted = expected.sources.at(i);
            CHECK(actual.source == wanted.source);
            CHECK(actual.status == wanted.status);
            CHECK(actual.sourceRemoved == wanted.sourceRemoved);
            CHECK(actual.createdEntities.size() == wanted.createdEntities.size());
            if (i) CHECK(actual.createdEntities.empty());
        }
        CHECK(path.firstEntity()->getStartpoint() == firstStart);
        return staged.outcome().sources.front().usage.deepEntities;
    };
    using Status = LC_OffsetSourceStatus;
    if (shape == Shape::Ring) {
        compare({&path}, {}, Status::Succeeded, {1});
    } else if (shape == Shape::Square) {
        // Four geometry pieces become five stored spans after the closed seam split.
        LC_OffsetBatchLimits limits;
        limits.perSource.maxCubicPieces = 4;
        compare({&path}, limits, Status::Succeeded, {1});
        limits.perSource.maxCubicPieces = 3;
        compare({&path}, limits, Status::LimitExceeded, {});

        data.mode = LC_OffsetMode::Curve;
        data.coord = {5, 3};
        data.distance = 1;
        for (auto join : {LC_OffsetJoin::Miter, LC_OffsetJoin::Round}) {
            data.join = join;
            const bool round = join == LC_OffsetJoin::Round;
            CHECK(compare({&path}, {}, Status::Succeeded, {1}) == (round ? 8u : 4u));
            compare({&path, path.entityAt(1), path.entityAt(2)}, {}, Status::Succeeded, {1});
            CHECK(compare({path.entityAt(1), path.entityAt(2)}, {}, Status::Succeeded, {1}) == (round ? 3u : 2u));
        }
    } else if (shape == Shape::Star) {
        compare({&path}, {}, Status::Succeeded, {1});
        data.fillRule = LC_CurveFillRule::EvenOdd;
        compare({&path}, {}, Status::Succeeded, {2});
    } else {
        QList<RS_Entity*> members;
        for (auto* piece : path) members.prepend(piece);
        data.mode = LC_OffsetMode::Curve;
        for (auto join : {LC_OffsetJoin::Miter, LC_OffsetJoin::Round}) {
            data.join = join;
            compare({&path}, {}, Status::Succeeded, {2});
        }
        data.mode = LC_OffsetMode::Area;
        const auto cost = compare(members, {}, Status::Succeeded, {2});
        REQUIRE(cost > 1);
        LC_OffsetBatchLimits limits;
        limits.maxDeepEntitiesPerRequest = cost;
        compare({&path}, limits, Status::Succeeded, {2});
        --limits.maxDeepEntitiesPerRequest;
        compare({&path}, limits, Status::LimitExceeded, {});
        data.distance = 2.1;
        compare({&path}, {}, Status::Vanished, {});
        data.multipleCopies = true;
        data.number = 2;
        data.distance = .25;
        compare({&path}, {}, Status::Succeeded, {1});
        data.distance = .3;
        compare({&path}, {}, Status::Succeeded, {1, 2});
        limits = {};
        limits.perSource.maxOutputEntities = 2;
        compare({&path}, limits, Status::LimitExceeded, {});
    }
}

TEST_CASE("Worker client materializes self-crossing polyline regions as ordinary output only",
          "[lc-offsetcurve][worker-client][polyline][region-boundary]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("bow-tie source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    struct Profile {
        RS_Vector origin;
        double scale;
        double angle;
        bool reversed;
        double distance;
    };
    const std::array<Profile, 2> profiles{{
        {{100000, -250000}, 1.0, 0.0, false, 0.5},
        // Match the rotated, reversed high-origin fixture in the direct region test.
        {{1e9, -2e9}, 1000.0, 0.63, true, 1000.0},
    }};
    qint64 nextRequestId = 301;
    for (const auto& profile : profiles) {
        CAPTURE(profile.origin.x, profile.origin.y, profile.scale, profile.angle, profile.reversed);
        std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
        if (profile.reversed) std::reverse(vertices.begin(), vertices.end());
        const double cosine = std::cos(profile.angle);
        const double sine = std::sin(profile.angle);
        RS_Polyline polyline;
        for (const auto& point : vertices) {
            const double x = point.x * profile.scale;
            const double y = point.y * profile.scale;
            polyline.addVertex({profile.origin.x + cosine * x - sine * y,
                                 profile.origin.y + sine * x + cosine * y});
        }
        polyline.setClosed(true);
        polyline.endPolyline();

        CHECK_FALSE(LC_OffsetSourceGeometry::capture(polyline));
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(polyline);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const auto [signedDistance, expectedOutputs] :
             {std::pair<double, std::size_t>{profile.distance, 2}, {-profile.distance, 1}}) {
            CAPTURE(signedDistance);
            const qint64 requestId = nextRequestId++;
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), requestId, 7);
            REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == expectedOutputs);
            CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(result.curve);
            CHECK_FALSE(completion.nativeSource(attributes));

            auto ordinary = completion.ordinary(attributes);
            REQUIRE(ordinary);
            REQUIRE(ordinary->size() == expectedOutputs);
            for (const auto& entity : *ordinary) {
                REQUIRE(entity);
                CHECK(entity->rtti() == RS2::EntitySpline);
                CHECK(entity->getParent() == &owner);
                CHECK(entity->getLayer(false) == &layer);
                const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                REQUIRE(spline);
                CHECK(spline->validate());
                double firstParameter = 0.0, lastParameter = 0.0;
                LC_CurveJet first, last;
                REQUIRE(spline->getParameterDomain(firstParameter, lastParameter));
                REQUIRE(spline->tryEvaluateJet(firstParameter, LC_CurveEvaluationSide::Right, first));
                REQUIRE(spline->tryEvaluateJet(lastParameter, LC_CurveEvaluationSide::Left, last));
                CHECK(first.point.distanceTo(last.point) <= 1e-5 * profile.scale);
                const double extent = 100.0 * profile.scale;
                for (const auto& point : spline->getData().controlPoints) {
                    CHECK(std::isfinite(point.x));
                    CHECK(std::isfinite(point.y));
                    CHECK(point.x > profile.origin.x - extent);
                    CHECK(point.x < profile.origin.x + extent);
                    CHECK(point.y > profile.origin.y - extent);
                    CHECK(point.y < profile.origin.y + extent);
                }
            }
            CHECK(owner.count() == 0);
        }
    }
}

TEST_CASE("Worker client handles a five-crossing polyline region",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][multi-crossing]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("five-crossing source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    std::vector<RS_Vector> points;
    for (const int index : {0, 2, 4, 1, 3}) {
        const double angle = -0.5 * M_PI + 2.0 * M_PI * index / 5.0;
        points.emplace_back(10.0 * std::cos(angle), 10.0 * std::sin(angle));
    }
    std::vector<LC_OffsetPolylineSegment> segments;
    for (std::size_t i = 0; i < points.size(); ++i)
        segments.emplace_back(RS_LineData{points[i], points[(i + 1) % points.size()]});
    const LC_OffsetSourceGeometry source{LC_OffsetPolylineData{
        points.front(), points.front(), true, std::move(segments)}};
    CHECK_FALSE(source.isWellFormed());
    REQUIRE(source.isWellFormedForGeneration());

    for (const auto [requestId, signedDistance] :
         {std::pair<qint64, double>{401, 0.2}, {402, -0.2}}) {
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });

        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        REQUIRE(result.ordinary.size() == 1);
        CHECK_FALSE(completion.nativeSource(attributes));
        auto ordinary = completion.ordinary(attributes);
        REQUIRE(ordinary);
        REQUIRE(ordinary->size() == 1);
        const auto* spline = dynamic_cast<const RS_Spline*>(ordinary->front().get());
        REQUIRE(spline);
        CHECK(spline->validate());
        CHECK(spline->getStartpoint().distanceTo(spline->getEndpoint()) < 0.02);
        CHECK(ordinary->front()->getParent() == &owner);
        CHECK(ordinary->front()->getLayer(false) == &layer);
    }
}

TEST_CASE("Worker client transports and persists concave polyline neck-collapse branches",
          "[lc-offsetcurve][worker-client][polyline][concave][components][persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-worker-concave-neck-collapse");
  auto &rt = runtime();
  OwnedClient owned{rt};
  const double rotation = GENERATE(0.0, 0.37);
  const double origin = GENERATE(0.0, 1e9);
  CAPTURE(rotation, origin);

  RS_Polyline sourceEntity;
  const double cosine = std::cos(rotation);
  const double sine = std::sin(rotation);
  for (const RS_Vector &point : std::vector<RS_Vector>{{0, 0},
                                                       {4, 0},
                                                       {4, 1.5},
                                                       {8, 1.5},
                                                       {8, 0},
                                                       {12, 0},
                                                       {12, 4},
                                                       {8, 4},
                                                       {8, 2.5},
                                                       {4, 2.5},
                                                       {4, 4},
                                                       {0, 4}}) {
    sourceEntity.addVertex({origin + point.x * cosine - point.y * sine,
                            -origin + point.x * sine + point.y * cosine});
  }
  sourceEntity.setClosed(true);
  sourceEntity.endPolyline();
  const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
  REQUIRE(source);
  REQUIRE(source->isWellFormed());

#ifdef DWGSUPPORT
  const QString libreDwgReader = lc::test::findDwgReader();
#endif

  const qint64 requestId = 2101;
  const double signedDistance = .6;
  CAPTURE(signedDistance);
  const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
  const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
  Receipts receipts;
  REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
  rt.until([&] { return receipts.calls[0] != 0; });
  const auto &completion = completed(receipts.at(0), requestId, 7);
  const auto &generated = std::get<Reply::Native>(completion.reply().result);
  REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
  REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
  CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
  CHECK_FALSE(generated.curve);
  REQUIRE_FALSE(generated.ordinary.empty());

  auto directSource = source->makeGenerationEntity();
  REQUIRE(directSource);
  const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
  REQUIRE(options);
  CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);
  const LC_OffsetSourceDefinition outwardDefinition{*source, -signedDistance, 1e-4, false};
  const auto outwardOptions =
      LC_OffsetWorkerTolerance::directOptions(outwardDefinition, *directSource);
  REQUIRE(outwardOptions);
  CHECK(outwardOptions->mode == LC_CurveOffsetMode::Direct);
  const LC_CurveOffsetSide side = signedDistance > 0.0
                                      ? LC_CurveOffsetSide::Left
                                      : LC_CurveOffsetSide::Right;
  const auto direct = LC_CurveOffset::buildDirectBranches(
      *directSource,
      LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), *options,
      LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
  CHECK(direct.branches.size() == (signedDistance > 0.0 ? 2u : 1u));
  CHECK(direct.branches.size() == generated.ordinary.size());
  const auto materialized = LC_CurveOffset::materializeBranches(
      *directSource, direct, *options,
      LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
  REQUIRE(materialized.entities.size() == generated.ordinary.size());

  const auto checkSplineSets = [](const std::vector<RS_SplineData> &actual,
                                  const std::vector<RS_SplineData> &expected) {
    REQUIRE(actual.size() == expected.size());
    std::vector<bool> matched(actual.size(), false);
    for (const RS_SplineData &expectedData : expected) {
      RS_Spline expectedSpline{nullptr, expectedData};
      std::size_t best = actual.size();
      double bestEndpointDistance = std::numeric_limits<double>::infinity();
      for (std::size_t i = 0; i < actual.size(); ++i) {
        if (matched[i])
          continue;
        RS_Spline actualSpline{nullptr, actual[i]};
        const double endpointDistance =
            std::min(actualSpline.getStartpoint().distanceTo(expectedSpline.getStartpoint()) +
                         actualSpline.getEndpoint().distanceTo(expectedSpline.getEndpoint()),
                     actualSpline.getStartpoint().distanceTo(expectedSpline.getEndpoint()) +
                         actualSpline.getEndpoint().distanceTo(expectedSpline.getStartpoint()));
        if (endpointDistance < bestEndpointDistance) {
          best = i;
          bestEndpointDistance = endpointDistance;
        }
      }
      REQUIRE(best < actual.size());
      matched[best] = true;
      const RS_SplineData &actualData = actual[best];
      CHECK(actualData.degree == expectedData.degree);
      CHECK(actualData.knotslist == expectedData.knotslist);
      CHECK(actualData.weights == expectedData.weights);
      REQUIRE(actualData.controlPoints.size() == expectedData.controlPoints.size());
      double maxControlPointDelta = 0.0;
      for (std::size_t i = 0; i < actualData.controlPoints.size(); ++i) {
        maxControlPointDelta = std::max(
            maxControlPointDelta,
            actualData.controlPoints[i].distanceTo(expectedData.controlPoints[i]));
      }
      CHECK(maxControlPointDelta < 0.02);
    }
  };

  std::vector<RS_SplineData> expectedSplines;
  for (const auto &entity : materialized.entities) {
    const auto *spline = dynamic_cast<const RS_Spline *>(entity.get());
    REQUIRE(spline);
    expectedSplines.push_back(spline->getData());
  }
  std::vector<RS_SplineData> workerSplines;
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_Layer *outputLayer = graphic.findLayer("0");
  REQUIRE(outputLayer);
  for (const auto &output : generated.ordinary) {
    const auto *data = std::get_if<RS_SplineData>(&output);
    REQUIRE(data);
    RS_Spline spline{nullptr, *data};
    REQUIRE(spline.validate());
    CHECK(spline.getStartpoint().distanceTo(spline.getEndpoint()) < 0.02);
    workerSplines.push_back(spline.getData());
    auto *entity = new RS_Spline(&graphic, *data);
    entity->setLayer(outputLayer);
    graphic.addEntity(entity);
  }
  checkSplineSets(workerSplines, expectedSplines);
  auto nativeCurve = completion.nativeSource(graphic);
  REQUIRE(nativeCurve);
  CHECK(nativeCurve->isConsistent());
  REQUIRE(nativeCurve->sourceDefinition());
  CHECK(nativeCurve->sourceDefinition()->source.kind() ==
        LC_OffsetSourceGeometry::Kind::Polyline);
  RS_SplineData combinedCache;
  REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, combinedCache));
  CHECK(RS_Spline::geometryFingerprint(nativeCurve->getData()) ==
        RS_Spline::geometryFingerprint(combinedCache));

  for (const auto& lane : lc::test::drawingLanes) {
    const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty() && lane.isDwg()) {
      const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
      CHECK(std::count_if(objects.begin(), objects.end(), [](const QJsonValue &object) {
              return object.toObject().value("entity").toString() == "SPLINE";
            }) == 2);
    }
#endif
    for (int pass = 0; pass < 2; ++pass) {
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
      std::vector<RS_SplineData> reopenedSplines;
      for (const RS_Entity *entity : reopened) {
        if (entity->isDeleted())
          continue;
        REQUIRE(entity->rtti() == RS2::EntitySpline);
        const auto *spline = dynamic_cast<const RS_Spline *>(entity);
        REQUIRE(spline);
        reopenedSplines.push_back(spline->getData());
      }
      checkSplineSets(reopenedSplines, expectedSplines);
      if (pass == 0)
        REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
    }
  }
}

TEST_CASE("Worker client persists concave mixed-bulge native offsets",
          "[lc-offsetcurve][worker-client][polyline][mixed-bulge][cache][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-concave-mixed-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    const double rotation = GENERATE(0.0, 0.37);
    const double origin = GENERATE(0.0, 1e9);
    CAPTURE(rotation, origin);

    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 0}, 0.2);
    sourceEntity.addVertex({8, 0}, -0.2);
    sourceEntity.addVertex({8, 6});
    sourceEntity.addVertex({0, 6});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    if (rotation != 0.0)
        sourceEntity.rotate({0, 0}, rotation);
    if (origin != 0.0)
        sourceEntity.move({origin, -origin});
    const auto source = LC_OffsetSourceGeometry::capture(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    constexpr qint64 requestId = 2110;
    const double signedDistance = GENERATE(-.25, .25);
    CAPTURE(rotation, origin, signedDistance);
    const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
    const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
    Receipts receipts;
    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), requestId, 7);
    const auto& generated = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    REQUIRE(generated.ordinary.size() == 1);
    const auto* ordinaryData = std::get_if<RS_SplineData>(&generated.ordinary.front());
    REQUIRE(ordinaryData);

    auto directSource = source->makeEntity();
    REQUIRE(directSource);
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
    REQUIRE(options);
    CHECK(options->mode == (signedDistance > 0.0
                                ? LC_CurveOffsetMode::RegionBoundary
                                : LC_CurveOffsetMode::Direct));
    const auto direct = LC_CurveOffset::buildDirectBranches(
        *directSource,
        LC_CurveOffset::makeSideRequest(signedDistance > 0.0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
    const auto materialized = LC_CurveOffset::materializeBranches(
        *directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* directSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(directSpline);
    const RS_SplineData& directData = directSpline->getData();
    CHECK(ordinaryData->degree == directData.degree);
    CHECK(ordinaryData->knotslist == directData.knotslist);
    CHECK(ordinaryData->weights == directData.weights);
    REQUIRE(ordinaryData->controlPoints.size() == directData.controlPoints.size());
    double maxControlPointDelta = 0.0;
    for (std::size_t i = 0; i < ordinaryData->controlPoints.size(); ++i) {
        maxControlPointDelta = std::max(maxControlPointDelta,
            ordinaryData->controlPoints[i].distanceTo(directData.controlPoints[i]));
    }
    CAPTURE(maxControlPointDelta);
    CHECK(maxControlPointDelta < 0.02);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* layer = graphic.findLayer("0");
    REQUIRE(layer);
    auto* ordinary = new RS_Spline(&graphic, *ordinaryData);
    ordinary->setLayer(layer);
    graphic.addEntity(ordinary);
    auto nativeCurve = completion.nativeSource(graphic);
    REQUIRE(nativeCurve);
    REQUIRE(nativeCurve->isConsistent());
    REQUIRE(nativeCurve->sourceDefinition());
    CHECK(nativeCurve->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    CHECK(nativeCurve->sourceDefinition()->signedDistance == signedDistance);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(nativeCurve->getData());
    nativeCurve->setLayer(layer);
    graphic.addEntity(nativeCurve.release());

    for (const auto& lane : lc::test::drawingLanes) {
        const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        for (int pass = 0; pass < 2; ++pass) {
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            const LC_OffsetCurve* reopenedCurve = nullptr;
            for (const RS_Entity* entity : reopened) {
                if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                    REQUIRE(reopenedCurve == nullptr);
                    reopenedCurve = candidate;
                }
            }
            REQUIRE(reopenedCurve);
            CHECK(reopenedCurve->isConsistent());
            REQUIRE(reopenedCurve->sourceDefinition());
            CHECK(reopenedCurve->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Polyline);
            CHECK(reopenedCurve->sourceDefinition()->signedDistance == signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) == cacheFingerprint);
            if (pass == 0)
                REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
        }
    }
}

TEST_CASE("Worker client generates crossing mixed-bulge polyline regions",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-crossing-mixed-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    const double secondArcBulge = GENERATE(0.01, 0.1, 0.15, 0.25);
    CAPTURE(secondArcBulge);
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("mixed-bulge source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);
    RS_Polyline oracleSource;
    oracleSource.addVertex({20, 10});
    oracleSource.addVertex({20, -10}, -0.5);
    oracleSource.addVertex({-20, 10}, secondArcBulge);
    oracleSource.addVertex({-20, -10});
    oracleSource.setClosed(true);
    oracleSource.endPolyline();

    constexpr double rotation = 0.37;
    struct SourceFrame {
        RS_Vector translation;
        bool reflected;
        bool reversed;
    };
    const std::array<SourceFrame, 7> frames{{
        {{0.0, 0.0}, false, false},
        {{1e6, -2e6}, false, false},
        {{1e9, -2e9}, false, false},
        {{1e12, -2e12}, false, false},
        {{1e6, -2e6}, true, false},
        {{1e6, -2e6}, false, true},
        {{1e9, -2e9}, true, true},
    }};
    std::array<std::vector<RS_SplineData>, 2> originBranches;
    qint64 requestId = secondArcBulge < 0.05 ? 501
                       : secondArcBulge < 0.125 ? 1501
                       : secondArcBulge < 0.2 ? 2501
                                               : 3501;
    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
        const SourceFrame sourceFrame = frames[frame];
        const RS_Vector translation = sourceFrame.translation;
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, -0.5);
        sourceEntity.addVertex({-20, 10}, secondArcBulge);
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (sourceFrame.reflected)
            sourceEntity.mirror({0, 0}, {1, 0});
        if (sourceFrame.reversed)
            sourceEntity.revertDirection();
        if (frame > 0) {
            sourceEntity.rotate({0, 0}, rotation);
            sourceEntity.move(translation);
        }
        INFO("frame=" << frame << " reflected=" << sourceFrame.reflected
                       << " reversed=" << sourceFrame.reversed);
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (std::size_t side = 0; side < 2; ++side, ++requestId) {
            const double signedDistance = side == 0 ? 0.5 : -0.5;
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            auto liveSource = source->makeGenerationEntity();
            REQUIRE(liveSource);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *liveSource);
            if (frame == 3) {
                REQUIRE_FALSE(directOptions);
                const Req::Request refusalRequest{
                    token(requestId), Req::GenerateSource{definition, {}}};
                const auto refusalBytes = Req::encode(refusalRequest);
                REQUIRE(refusalBytes);
                const auto decodedRefusal = Req::decode(*refusalBytes);
                REQUIRE(decodedRefusal);
                Receipts refusalReceipts;
                REQUIRE(owned.get().submit(refusalRequest, Client::Mode::Commit,
                                           refusalReceipts.into(0)));
                rt.until([&] { return refusalReceipts.calls[0] != 0; });
                const auto& refusalCompletion = completed(
                    refusalReceipts.at(0), requestId, 7);
                REQUIRE(std::holds_alternative<Reply::Native>(
                    refusalCompletion.reply().result));
                const auto& refusal = std::get<Reply::Native>(
                    refusalCompletion.reply().result);
                CHECK(refusal.refusal == LC_OffsetCurveRefusal::InvalidInput);
                CHECK(refusal.engineRuns == 0);
                CHECK(refusal.ordinaryStatus == Reply::OrdinaryStatus::None);
                CHECK(refusal.ordinary.empty());
                CHECK_FALSE(refusal.curve);
                CHECK(owner.count() == 0);
                continue;
            }
            REQUIRE(directOptions);
            const double frameComparisonTolerance =
                2.5 * directOptions->tolerance.requestedGeometry;
            const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));
            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), requestId, 7);
            REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            INFO("frame=" << frame << " signedDistance=" << signedDistance << " status="
                           << (result.engineStatus ? static_cast<int>(*result.engineStatus) : -1));
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            CHECK(result.ordinary.size() == (signedDistance > 0.0 ? 2u : 1u));
            CHECK_FALSE(result.curve);
            CHECK_FALSE(completion.nativeSource(attributes));

            auto ordinary = completion.ordinary(attributes);
            REQUIRE(ordinary);
            REQUIRE(ordinary->size() == result.ordinary.size());
            std::vector<RS_SplineData> branches;
            for (const auto& entity : *ordinary) {
                REQUIRE(entity);
                REQUIRE(entity->rtti() == RS2::EntitySpline);
                CHECK(entity->getParent() == &owner);
                CHECK(entity->getLayer(false) == &layer);
                const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                REQUIRE(spline);
                CHECK(spline->validate());
                branches.push_back(spline->getData());
            }
            CHECK(owner.count() == 0);

            for (const RS_SplineData& branch : branches) {
                const RS_Spline branchSpline{nullptr, branch};
                double start = 0.0;
                double end = 0.0;
                REQUIRE(branchSpline.getParameterDomain(start, end));
                constexpr int sourceDistanceSamples = 256;
                for (int sample = 0; sample <= sourceDistanceSamples; ++sample) {
                    const double fraction = static_cast<double>(sample) /
                                            sourceDistanceSamples;
                    RS_Vector point = branchSpline.getPointAt(
                        start + (end - start) * fraction);
                    if (frame > 0)
                        point = (point - translation).rotated(-rotation);
                    if (sourceFrame.reflected)
                        point.y = -point.y;
                    double bestOffsetDistanceError = std::numeric_limits<double>::infinity();
                    for (const RS_Entity* sourceSegment : oracleSource.getEntityList()) {
                        const RS_Vector nearest = sourceSegment->getNearestPointOnEntity(point, true);
                        bestOffsetDistanceError = std::min(
                            bestOffsetDistanceError,
                            std::abs(nearest.distanceTo(point) - std::abs(signedDistance)));
                    }
                    CAPTURE(frame, signedDistance, sample, bestOffsetDistanceError);
                    CHECK(bestOffsetDistanceError <= frameComparisonTolerance);
                }
            }

            RS_Graphic graphic;
            graphic.initForNewDocument();
            RS_Layer* outputLayer = graphic.findLayer("0");
            REQUIRE(outputLayer);
            for (const auto& branch : branches) {
                auto* spline = new RS_Spline(&graphic, branch);
                spline->setLayer(outputLayer);
                graphic.addEntity(spline);
            }

            const auto sampledCurveError = [](const RS_SplineData& expectedData,
                                              const RS_Spline& actualSpline) {
                const RS_Spline expectedSpline{nullptr, expectedData};
                double expectedStart = 0.0;
                double expectedEnd = 0.0;
                double actualStart = 0.0;
                double actualEnd = 0.0;
                REQUIRE(expectedSpline.getParameterDomain(expectedStart, expectedEnd));
                REQUIRE(actualSpline.getParameterDomain(actualStart, actualEnd));
                constexpr int sampleIntervals = 256;
                double maxError = 0.0;
                for (int sample = 0; sample <= sampleIntervals; ++sample) {
                    const double fraction = static_cast<double>(sample) / sampleIntervals;
                    const RS_Vector expectedPoint = expectedSpline.getPointAt(
                        expectedStart + (expectedEnd - expectedStart) * fraction);
                    const RS_Vector actualPoint = actualSpline.getPointAt(
                        actualStart + (actualEnd - actualStart) * fraction);
                    maxError = std::max(maxError, expectedPoint.distanceTo(actualPoint));
                }
                return maxError;
            };

            for (const auto& lane : lc::test::drawingLanes) {
                const auto path = directory.file(
                    std::to_string(requestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                for (int pass = 0; pass < 2; ++pass) {
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<const RS_Spline*> reopenedBranches;
                    for (const RS_Entity* entity : reopened) {
                        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity))
                            reopenedBranches.push_back(spline);
                    }
                    REQUIRE(reopenedBranches.size() == branches.size());
                    for (const RS_Spline* spline : reopenedBranches)
                        REQUIRE(spline->validate());
                    double bestPairingError = std::numeric_limits<double>::infinity();
                    if (branches.size() == 1) {
                        bestPairingError = sampledCurveError(branches[0],
                                                             *reopenedBranches[0]);
                    } else {
                        const double sameOrder = std::max(
                            sampledCurveError(branches[0], *reopenedBranches[0]),
                            sampledCurveError(branches[1], *reopenedBranches[1]));
                        const double swappedOrder = std::max(
                            sampledCurveError(branches[0], *reopenedBranches[1]),
                            sampledCurveError(branches[1], *reopenedBranches[0]));
                        bestPairingError = std::min(sameOrder, swappedOrder);
                    }
                    CAPTURE(frame, signedDistance, lane.extension, pass,
                            bestPairingError);
                    CHECK(bestPairingError <= frameComparisonTolerance);
                    if (pass == 0)
                        REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
                }
            }

            if (frame == 0) {
                originBranches[side] = branches;
            } else {
                REQUIRE(originBranches[side].size() == branches.size());
                const auto maxSampleError = [&](const RS_SplineData& expected,
                                                const RS_SplineData& actual) {
                    RS_Spline expectedEntity{nullptr, expected};
                    RS_Spline actualEntity{nullptr, actual};
                    double expectedStart = 0.0;
                    double expectedEnd = 0.0;
                    double actualStart = 0.0;
                    double actualEnd = 0.0;
                    REQUIRE(expectedEntity.getParameterDomain(expectedStart, expectedEnd));
                    REQUIRE(actualEntity.getParameterDomain(actualStart, actualEnd));
                    constexpr int sampleIntervals = 4096;
                    std::vector<RS_Vector> expectedPoints;
                    std::vector<RS_Vector> actualPoints;
                    expectedPoints.reserve(sampleIntervals + 1);
                    actualPoints.reserve(sampleIntervals + 1);
                    for (int sample = 0; sample <= sampleIntervals; ++sample) {
                        const double fraction = static_cast<double>(sample) / sampleIntervals;
                        expectedPoints.push_back(expectedEntity.getPointAt(
                            expectedStart + (expectedEnd - expectedStart) * fraction));
                        RS_Vector point = actualEntity.getPointAt(
                            actualStart + (actualEnd - actualStart) * fraction);
                        if (frame > 0)
                            point = (point - translation).rotated(-rotation);
                        if (sourceFrame.reflected)
                            point.y = -point.y;
                        actualPoints.push_back(point);
                    }
                    const auto pointSegmentDistance = [](const RS_Vector& point,
                                                         const RS_Vector& start,
                                                         const RS_Vector& end) {
                        const RS_Vector segment = end - start;
                        const double lengthSquared = segment.squared();
                        if (lengthSquared == 0.0)
                            return (point - start).magnitude();
                        const double fraction = std::clamp(
                            (point - start).dotP(segment) / lengthSquared, 0.0, 1.0);
                        return (point - (start + segment * fraction)).magnitude();
                    };
                    const auto directedDistance = [&](const std::vector<RS_Vector>& points,
                                                      const std::vector<RS_Vector>& polyline) {
                        double maximum = 0.0;
                        for (const RS_Vector& point : points) {
                            double nearest = std::numeric_limits<double>::infinity();
                            for (std::size_t segment = 1; segment < polyline.size(); ++segment)
                                nearest = std::min(nearest, pointSegmentDistance(
                                    point, polyline[segment - 1], polyline[segment]));
                            maximum = std::max(maximum, nearest);
                        }
                        return maximum;
                    };
                    return std::max(directedDistance(expectedPoints, actualPoints),
                                    directedDistance(actualPoints, expectedPoints));
                };
                double pairingError = std::numeric_limits<double>::infinity();
                if (branches.size() == 1) {
                    pairingError = maxSampleError(originBranches[side].front(), branches.front());
                } else {
                    const double sameOrder = std::max(
                        maxSampleError(originBranches[side][0], branches[0]),
                        maxSampleError(originBranches[side][1], branches[1]));
                    const double swappedOrder = std::max(
                        maxSampleError(originBranches[side][0], branches[1]),
                        maxSampleError(originBranches[side][1], branches[0]));
                    pairingError = std::min(sameOrder, swappedOrder);
                }
                CHECK(pairingError <= frameComparisonTolerance);
            }

            const auto& firstBranch = std::get<RS_SplineData>(result.ordinary.front());
            const Req::Request validationRequest{
                token(requestId + 10), Req::ValidateSourceCache{firstBranch, definition, {}}};
            CHECK_FALSE(Req::encode(validationRequest));
        }
    }
}

TEST_CASE("Worker client persists major-bulge polyline offsets",
          "[lc-offsetcurve][worker-client][polyline][major-bulge][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-major-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("major-bulge source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 0}, 2.0);
    sourceEntity.addVertex({10, 0}, -0.2);
    sourceEntity.addVertex({10, 10});
    sourceEntity.addVertex({0, 10});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    qint64 requestId = 1801;
    bool matrixHasSpline = false;
    for (const double signedDistance : {0.25, 0.5, -0.25, -0.5}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        const auto encoded = Req::encode(request);
        REQUIRE(encoded);
        const auto decoded = Req::decode(*encoded);
        REQUIRE(decoded);
        CHECK(Req::admitted(*decoded));

        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        REQUIRE_FALSE(result.ordinary.empty());
        CHECK_FALSE(result.curve);

        auto directSource = source->makeGenerationEntity();
        REQUIRE(directSource);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
        REQUIRE(options);
        const auto direct = LC_CurveOffset::buildDirectBranches(
            *directSource,
            LC_CurveOffset::makeSideRequest(
                signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinary.size() == materialized.entities.size());
        auto workerEntities = completion.ordinary(attributes);
        REQUIRE(workerEntities);
        REQUIRE(workerEntities->size() == result.ordinary.size());

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* outputLayer = new RS_Layer("Offset");
        graphic.addLayer(outputLayer);
        struct ExpectedEntity {
            RS2::EntityType type;
            RS_Vector start;
            RS_Vector end;
            std::uint64_t splineFingerprint{};
        };
        std::vector<ExpectedEntity> expected;
        for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
            RS_Entity* actual = workerEntities->at(branch).get();
            RS_Entity* directEntity = materialized.entities[branch].get();
            REQUIRE(actual);
            REQUIRE(directEntity);
            REQUIRE(actual->rtti() == directEntity->rtti());
            ExpectedEntity receipt{actual->rtti(), {}, {}, 0};
            if (actual->rtti() == RS2::EntityLine) {
                const auto* line = dynamic_cast<const RS_Line*>(actual);
                const auto* directLine = dynamic_cast<const RS_Line*>(directEntity);
                REQUIRE(line);
                REQUIRE(directLine);
                receipt.start = line->getStartpoint();
                receipt.end = line->getEndpoint();
                CHECK(receipt.start.distanceTo(directLine->getStartpoint()) == 0.0);
                CHECK(receipt.end.distanceTo(directLine->getEndpoint()) == 0.0);
            } else {
                REQUIRE(actual->rtti() == RS2::EntitySpline);
                matrixHasSpline = true;
                const auto* spline = dynamic_cast<const RS_Spline*>(actual);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directEntity);
                REQUIRE(spline);
                REQUIRE(directSpline);
                REQUIRE(spline->validate());
                receipt.splineFingerprint =
                    RS_Spline::geometryFingerprint(spline->getData());
                CHECK(receipt.splineFingerprint ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
            }
            expected.push_back(receipt);

            std::unique_ptr<RS_Entity> persisted{actual->clone()};
            REQUIRE(persisted);
            persisted->setParent(&graphic);
            persisted->setLayer(outputLayer);
            graphic.addEntity(persisted.release());
        }

        for (const auto& lane : lc::test::drawingLanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.isDwg())
                continue;
#endif
            const auto path = directory.file(
                std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            for (int pass = 0; pass < 2; ++pass) {
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<ExpectedEntity> actualEntities;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted())
                        continue;
                    ExpectedEntity receipt{entity->rtti(), {}, {}, 0};
                    if (entity->rtti() == RS2::EntityLine) {
                        const auto* line = dynamic_cast<const RS_Line*>(entity);
                        REQUIRE(line);
                        receipt.start = line->getStartpoint();
                        receipt.end = line->getEndpoint();
                    } else {
                        REQUIRE(entity->rtti() == RS2::EntitySpline);
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        receipt.splineFingerprint =
                            RS_Spline::geometryFingerprint(spline->getData());
                    }
                    actualEntities.push_back(receipt);
                }
                REQUIRE(actualEntities.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i) {
                    CHECK(actualEntities[i].type == expected[i].type);
                    if (expected[i].type == RS2::EntityLine) {
                        CHECK(actualEntities[i].start.distanceTo(expected[i].start) < 1e-10);
                        CHECK(actualEntities[i].end.distanceTo(expected[i].end) < 1e-10);
                    } else {
                        CHECK(actualEntities[i].splineFingerprint ==
                              expected[i].splineFingerprint);
                    }
                }
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        ++requestId;
    }
    // Region-boundary assembly may encode straight spans as part of a spline.
    // Entity-by-entity parity above verifies the representation that was produced.
    CHECK(matrixHasSpline);
}

TEST_CASE("Worker client persists rounded closed-polyline region offsets",
          "[lc-offsetcurve][worker-client][polyline][curved-boundary][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-rounded-region");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("rounded region source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    constexpr double quarterBulge = 0.4142135623730950488;
    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 1}, quarterBulge);
    sourceEntity.addVertex({1, 0});
    sourceEntity.addVertex({3, 0}, quarterBulge);
    sourceEntity.addVertex({4, 1});
    sourceEntity.addVertex({4, 3}, quarterBulge);
    sourceEntity.addVertex({3, 4});
    sourceEntity.addVertex({1, 4}, quarterBulge);
    sourceEntity.addVertex({0, 3});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    qint64 requestId = 1901;
    for (const double signedDistance : {-0.2, 0.2}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& generated = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());
        const auto workerEntities = completion.ordinary(attributes);
        REQUIRE(workerEntities);

        auto directSource = source->makeGenerationEntity();
        REQUIRE(directSource);
        const auto* polylineData = std::get_if<LC_OffsetPolylineData>(&source->value);
        REQUIRE(polylineData);
        bool hasCircularSegments = false;
        if (const auto* polyline = dynamic_cast<const RS_Polyline*>(directSource.get())) {
            for (const RS_Entity* child : *polyline) {
                hasCircularSegments = hasCircularSegments || dynamic_cast<const RS_Arc*>(child) != nullptr;
            }
        }
        const bool selfIntersectingPolyline = LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *directSource);
        const bool keepWorldFrame = hasCircularSegments && selfIntersectingPolyline;
        const RS_Vector outputTranslation = keepWorldFrame ? RS_Vector{0, 0} : polylineData->startpoint;
        directSource->move({-outputTranslation.x, -outputTranslation.y});
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
        REQUIRE(options);
        const LC_CurveOffsetSide side = options->mode == LC_CurveOffsetMode::RegionBoundary
            ? (selfIntersectingPolyline && signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left)
            : (signedDistance > 0.0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right);
        const auto direct =
            LC_CurveOffset::buildDirectBranches(*directSource, LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), *options,
                                                LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const auto materialized =
            LC_CurveOffset::materializeBranches(*directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        for (const auto& entity : materialized.entities) {
            REQUIRE(entity);
            entity->move(outputTranslation);
        }
        REQUIRE(workerEntities->size() == materialized.entities.size());
        REQUIRE(generated.ordinary.size() == materialized.entities.size());

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        const Req::Request validation{token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}};
        Receipts validationReceipts;
        REQUIRE(owned.get().submit(validation, Client::Mode::Commit, validationReceipts.into(0)));
        rt.until([&] { return validationReceipts.calls[0] != 0; });
        const auto& validationCompletion = completed(validationReceipts.at(0), requestId + 1, 8);
        const auto& validated = std::get<Reply::Native>(validationCompletion.reply().result);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* outputLayer = new RS_Layer("Offset");
        graphic.addLayer(outputLayer);
        struct ExpectedEntity {
            RS2::EntityType type;
            RS_Vector start;
            RS_Vector end;
            std::uint64_t splineFingerprint{};
        };
        std::vector<ExpectedEntity> expected;
        for (std::size_t i = 0; i < workerEntities->size(); ++i) {
            RS_Entity* actual = workerEntities->at(i).get();
            RS_Entity* directEntity = materialized.entities[i].get();
            REQUIRE(actual);
            REQUIRE(directEntity);
            REQUIRE(actual->rtti() == directEntity->rtti());
            CAPTURE(signedDistance, i, actual->getStartpoint(), actual->getEndpoint(), directEntity->getStartpoint(),
                    directEntity->getEndpoint());
            ExpectedEntity record{actual->rtti(), {}, {}, 0};
            if (actual->rtti() == RS2::EntityLine) {
                const auto* line = dynamic_cast<const RS_Line*>(actual);
                const auto* directLine = dynamic_cast<const RS_Line*>(directEntity);
                REQUIRE(line);
                REQUIRE(directLine);
                record.start = line->getStartpoint();
                record.end = line->getEndpoint();
                CHECK(record.start.distanceTo(directLine->getStartpoint()) == 0.0);
                CHECK(record.end.distanceTo(directLine->getEndpoint()) == 0.0);
            }
            else {
                REQUIRE(actual->rtti() == RS2::EntitySpline);
                const auto* spline = dynamic_cast<const RS_Spline*>(actual);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directEntity);
                REQUIRE(spline);
                REQUIRE(directSpline);
                REQUIRE(spline->validate());
                record.splineFingerprint = RS_Spline::geometryFingerprint(spline->getData());
                const auto sampleSpline = [](const RS_Spline& value) {
                    std::vector<RS_Vector> points;
                    double start = 0.0;
                    double end = 0.0;
                    if (!value.getParameterDomain(start, end))
                        return points;
                    constexpr int sampleCount = 1024;
                    points.reserve(sampleCount - 1);
                    for (int sample = 1; sample < sampleCount; ++sample) {
                        LC_CurveJet jet;
                        const double fraction = static_cast<double>(sample) / sampleCount;
                        if (!value.tryEvaluateJet(start + (end - start) * fraction, LC_CurveEvaluationSide::Interior, jet)) {
                            return std::vector<RS_Vector>{};
                        }
                        points.push_back(jet.point);
                    }
                    return points;
                };
                const auto directedPolylineDistance = [](const std::vector<RS_Vector>& from, const std::vector<RS_Vector>& to) {
                    if (from.empty() || to.size() < 2)
                        return RS_MAXDOUBLE;
                    double maximum = 0.0;
                    for (std::size_t i = 0; i < from.size(); i += 4) {
                        double nearest = RS_MAXDOUBLE;
                        for (std::size_t j = 1; j < to.size(); ++j) {
                            const RS_Vector a = to[j - 1];
                            const RS_Vector delta = to[j] - a;
                            const double lengthSquared = delta.x * delta.x + delta.y * delta.y;
                            if (!(lengthSquared > 0.0))
                                continue;
                            const RS_Vector offset = from[i] - a;
                            const double projection = std::clamp((offset.x * delta.x + offset.y * delta.y) / lengthSquared, 0.0, 1.0);
                            nearest = std::min(nearest, from[i].distanceTo(a + delta * projection));
                        }
                        maximum = std::max(maximum, nearest);
                    }
                    return maximum;
                };
                const auto workerSamples = sampleSpline(*spline);
                const auto directSamples = sampleSpline(*directSpline);
                REQUIRE(workerSamples.size() == directSamples.size());
                const double parityTolerance = 2.0 * options->tolerance.requestedGeometry;
                CHECK(directedPolylineDistance(workerSamples, directSamples) <= parityTolerance);
                CHECK(directedPolylineDistance(directSamples, workerSamples) <= parityTolerance);
            }
            expected.push_back(record);

            std::unique_ptr<RS_Entity> persisted{actual->clone()};
            REQUIRE(persisted);
            persisted->setParent(&graphic);
            persisted->setLayer(outputLayer);
            graphic.addEntity(persisted.release());
        }

        for (const auto& lane : lc::test::drawingLanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.isDwg())
                continue;
#endif
            const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            for (int pass = 0; pass < 2; ++pass) {
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<ExpectedEntity> actual;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted())
                        continue;
                    ExpectedEntity record{entity->rtti(), {}, {}, 0};
                    if (entity->rtti() == RS2::EntityLine) {
                        const auto* line = dynamic_cast<const RS_Line*>(entity);
                        REQUIRE(line);
                        record.start = line->getStartpoint();
                        record.end = line->getEndpoint();
                    }
                    else {
                        REQUIRE(entity->rtti() == RS2::EntitySpline);
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        record.splineFingerprint = RS_Spline::geometryFingerprint(spline->getData());
                    }
                    actual.push_back(record);
                }
                REQUIRE(actual.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i) {
                    CHECK(actual[i].type == expected[i].type);
                    if (expected[i].type == RS2::EntityLine) {
                        CHECK(actual[i].start.distanceTo(expected[i].start) < 1e-10);
                        CHECK(actual[i].end.distanceTo(expected[i].end) < 1e-10);
                    }
                    else {
                        CHECK(actual[i].splineFingerprint == expected[i].splineFingerprint);
                    }
                }
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        requestId += 2;
    }
}

TEST_CASE("Worker client validates mixed-frame positive-bulge region outcomes",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge][outcomes]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-positive-bulge-frames");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_Line attributes{nullptr, RS_LineData{{0, 0}, {1, 0}}};

    struct Frame {
        const char* name;
        bool rotate;
        bool translate;
    };
    constexpr std::array<Frame, 4> frames{{
        {"identity", false, false},
        {"rotation-only", true, false},
        {"translation-only", false, true},
        {"combined", true, true},
    }};

    qint64 requestId = 601;
    for (const Frame& frame : frames) {
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, 0.5);
        sourceEntity.addVertex({-20, 10});
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (frame.rotate) {
            sourceEntity.rotate({0, 0}, M_PI / 7.0);
        }
        if (frame.translate) {
            sourceEntity.move({123.25, -2000000.5});
        }
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const double signedDistance : {0.5, -0.5}) {
            const qint64 currentRequestId = requestId++;
            CAPTURE(frame.name, signedDistance);
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const auto& sourceData = std::get<LC_OffsetPolylineData>(source->value);
            auto recentered = source->makeGenerationEntity();
            REQUIRE(recentered);
            recentered->move({-sourceData.startpoint.x, -sourceData.startpoint.y});
            CHECK(LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *recentered));
            const Req::Request request{token(currentRequestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));

            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), currentRequestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            auto directSource = source->makeGenerationEntity();
            REQUIRE(directSource);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
            REQUIRE(directOptions);
            const auto direct = LC_CurveOffset::buildDirectBranches(
                *directSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                    std::abs(signedDistance)),
                *directOptions, LC_CurveOffset::makeDirectSourceBudget());
            const auto directMaterialized = direct.status == LC_CurveOffsetStatus::Ok
                ? LC_CurveOffset::materializeBranches(*directSource, direct, *directOptions,
                                                       LC_CurveOffset::makeDirectSourceBudget())
                : LC_CurveOffsetMaterializationResult{};
            const LC_CurveOffsetStatus expectedStatus = LC_CurveOffsetStatus::Ok;
            CHECK(direct.status == expectedStatus);
            if (direct.status == LC_CurveOffsetStatus::Ok)
                CHECK(directMaterialized.status == expectedStatus);
            const bool expectedSuccess = expectedStatus == LC_CurveOffsetStatus::Ok;
            CHECK(result.engineStatus == expectedStatus);
            CHECK_FALSE(completion.nativeSource(attributes));
            if (!expectedSuccess) {
                CHECK(result.ordinary.empty());
                CHECK_FALSE(result.curve);
                continue;
            }

            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == direct.branches.size());
            REQUIRE(directMaterialized.entities.size() == result.ordinary.size());
            for (const auto& ordinary : result.ordinary) {
                const auto* spline = std::get_if<RS_SplineData>(&ordinary);
                REQUIRE(spline);
                RS_Spline materialized{nullptr, *spline};
                CHECK(materialized.validate());
            }
            for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
                const auto* spline = std::get_if<RS_SplineData>(&result.ordinary[branch]);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directMaterialized.entities[branch].get());
                REQUIRE(spline);
                REQUIRE(directSpline);
                CHECK(RS_Spline::geometryFingerprint(*spline) ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
            }

            if (expectedSuccess) {
                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                std::vector<std::uint64_t> expected;
                for (const auto& ordinary : result.ordinary) {
                    const auto* data = std::get_if<RS_SplineData>(&ordinary);
                    REQUIRE(data);
                    auto* spline = new RS_Spline(&graphic, *data);
                    spline->setLayer(layer);
                    graphic.addEntity(spline);
                    expected.push_back(RS_Spline::geometryFingerprint(*data));
                }
                for (const auto& lane : lc::test::drawingLanes) {
                    CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                    if (lane.isDwg())
                        continue;
#endif
                    const auto path = directory.file(
                        std::to_string(currentRequestId) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<std::uint64_t> actual;
                    for (RS_Entity* entity : reopened) {
                        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline)
                            continue;
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        actual.push_back(RS_Spline::geometryFingerprint(spline->getData()));
                    }
                    CHECK(actual == expected);
                }
            }
        }
    }
}

TEST_CASE("Worker client validates mixed-frame negative-bulge region outcomes",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge][negative][outcomes]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-negative-bulge-frames");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_Line attributes{nullptr, RS_LineData{{0, 0}, {1, 0}}};

    struct Frame {
        const char* name;
        bool rotate;
        bool translate;
    };
    constexpr std::array<Frame, 4> frames{{
        {"identity", false, false},
        {"rotation-only", true, false},
        {"translation-only", false, true},
        {"combined", true, true},
    }};

    qint64 requestId = 701;
    std::size_t successfulCells = 0;
    std::size_t refusedCells = 0;
    for (const Frame& frame : frames) {
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, -0.5);
        sourceEntity.addVertex({-20, 10});
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (frame.rotate) sourceEntity.rotate({0, 0}, M_PI / 7.0);
        if (frame.translate) sourceEntity.move({123.25, -2000000.5});
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const double signedDistance : {0.5, -0.5}) {
            const qint64 currentRequestId = requestId++;
            CAPTURE(frame.name, signedDistance);
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const Req::Request request{token(currentRequestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));

            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), currentRequestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            auto directSource = source->makeGenerationEntity();
            REQUIRE(directSource);
            const bool classifiedCrossing =
                LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *directSource);
            CHECK(classifiedCrossing);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
            REQUIRE(directOptions);
            const auto direct = LC_CurveOffset::buildDirectBranches(
                *directSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                    std::abs(signedDistance)),
                *directOptions, LC_CurveOffset::makeDirectSourceBudget());
            LC_CurveOffsetMaterializationResult directMaterialized;
            LC_CurveOffsetStatus directFinalStatus = direct.status;
            if (direct.status == LC_CurveOffsetStatus::Ok) {
                directMaterialized = LC_CurveOffset::materializeBranches(
                    *directSource, direct, *directOptions, LC_CurveOffset::makeDirectSourceBudget());
                directFinalStatus = directMaterialized.status;
            }

            CAPTURE(static_cast<int>(result.refusal), result.engineRuns,
                    result.engineStatus ? static_cast<int>(*result.engineStatus) : -1,
                    static_cast<int>(result.ordinaryStatus),
                    static_cast<int>(direct.status), static_cast<int>(directFinalStatus), classifiedCrossing);
            CHECK(result.engineStatus == directFinalStatus);
            CHECK_FALSE(completion.nativeSource(attributes));
            if (directFinalStatus != LC_CurveOffsetStatus::Ok) {
                ++refusedCells;
                CHECK(result.ordinary.empty());
                CHECK_FALSE(result.curve);
                continue;
            }

            ++successfulCells;
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == direct.branches.size());
            REQUIRE(directMaterialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(directMaterialized.entities.size() == result.ordinary.size());

            RS_Graphic graphic;
            graphic.initForNewDocument();
            auto* layer = new RS_Layer("Offset");
            graphic.addLayer(layer);
            std::vector<std::uint64_t> expected;
            for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
                const auto* spline = std::get_if<RS_SplineData>(&result.ordinary[branch]);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(
                    directMaterialized.entities[branch].get());
                REQUIRE(spline);
                REQUIRE(directSpline);
                RS_Spline materialized{nullptr, *spline};
                CHECK(materialized.validate());
                CHECK(RS_Spline::geometryFingerprint(*spline) ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
                auto* entity = new RS_Spline(&graphic, *spline);
                entity->setLayer(layer);
                graphic.addEntity(entity);
                expected.push_back(RS_Spline::geometryFingerprint(*spline));
            }

            for (const auto& lane : lc::test::drawingLanes) {
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.isDwg())
                    continue;
#endif
                const auto path = directory.file(
                    std::to_string(currentRequestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<std::uint64_t> actual;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline)
                        continue;
                    const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                    REQUIRE(spline);
                    actual.push_back(RS_Spline::geometryFingerprint(spline->getData()));
                }
                CHECK(actual == expected);
            }
        }
    }
    CHECK(successfulCells == frames.size() * 2);
    CHECK(refusedCells == 0);
}
