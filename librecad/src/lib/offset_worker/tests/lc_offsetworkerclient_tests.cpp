/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The offset worker client: deadlines, completions, the job queue, cancellation and ordered preparation.

#include "lc_offsetworkerclient_fixture.h"

TEST_CASE("Worker client suite timeout override remains bounded", Tags) {
    CHECK(boundedSuiteTimeout(0, false) == SuiteTimeoutMs);
    CHECK(boundedSuiteTimeout(-1, true) == SuiteTimeoutMs);
    CHECK(boundedSuiteTimeout(300000, true) == 300000);
    CHECK(boundedSuiteTimeout(1000000, true) == 1000000);
    CHECK(boundedSuiteTimeout(3000000, true) == MaxSuiteTimeoutMs);
}

TEST_CASE("Worker client deadlines use a monotonic inclusive boundary", Tags) {
    for (const auto limit : {Client::Deadlines::startup, Client::Deadlines::preview, Client::Deadlines::commit,
                            Client::Deadlines::terminate, Client::Deadlines::reap}) {
        CAPTURE(limit);
        REQUIRE(limit > 0);
        CHECK_FALSE(Client::Deadlines::expired(0, limit));
        CHECK_FALSE(Client::Deadlines::expired(limit - 1, limit));
        CHECK(Client::Deadlines::expired(limit, limit));
        CHECK(Client::Deadlines::expired(limit + 1, limit));
        CHECK(Client::Deadlines::expired(std::numeric_limits<qint64>::max(), limit));
    }
    CHECK(Client::Deadlines::expired(0, 0));
}

TEST_CASE("Worker client real completions materialize exact caches with caller-owned attributes", Tags) {
    auto& rt = runtime();
    Receipts receipts, rejected;
    RS_EntityContainer parent;
    RS_Layer layer(QStringLiteral("client-local-layer"));
    RS_Line attributes(&parent, {17, 19}, {23, 29});
    attributes.setLayer(&layer);
    attributes.setPen(RS_Pen{RS_Color{17, 31, 47}, RS2::Width11, RS2::DashLine});
    attributes.setFlag(RS2::FlagTransparent);
    attributes.setVisible(false);
    attributes.setUserDefVar("client-local", "not transported to child");
    OwnedClient owned(rt);
    auto& client = owned.get();
    for (std::size_t slot = 0; slot < 2; ++slot) {
        const auto request = slot == 0 ? generate(10) : validate(11);
        REQUIRE(client.submit(request, Client::Mode::Commit, receipts.into(slot)));
        CHECK(client.busy());
        CHECK(receipts.calls[slot] == 0);
        // Attribute choice remains in the parent and is read only at materialization.
        attributes.setPen(RS_Pen{RS_Color{53, 71, int(89 + slot)}, RS2::Width11, RS2::DashLine});
        rt.until([&] { return receipts.calls[slot] != 0; });
        CHECK_FALSE(client.busy());
        const auto& completion = completed(receipts.at(slot), request.token.requestId, slot);
        nativeOutput(completion, attributes);
        if (slot == 1) exactCache(std::get<Req::ValidateCache>(request.operation).cache,
                                  std::get<Reply::Native>(completion.reply().result).curve->cache);
    }
    for (const qint64 id : {qint64{-1}, qint64{0}, qint64{10}, qint64{11}})
        CHECK_FALSE(client.submit(generate(id), Client::Mode::Preview, rejected.into(0)));
    CHECK_FALSE(client.submit(generate(12), Client::Mode::Preview, Client::Callback{}));
    CHECK_FALSE(client.submit(generate(12), static_cast<Client::Mode>(2), rejected.into(0)));
    REQUIRE(client.submit(generate(12), Client::Mode::Preview, receipts.into(2)));
    rt.until([&] { return receipts.calls[2] != 0; });
    completed(receipts.at(2), 12, 0);
    rt.settle();
    CHECK(rejected.calls[0] == 0);
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[1] == 1);
    CHECK(receipts.calls[2] == 1);
}

TEST_CASE("Worker client reports exact known work for a real geometric refusal", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto request = validate(1);
    std::get<Req::ValidateCache>(request.operation).cache.degree = 2;
    REQUIRE(owned.get().submit(request, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 1);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    const auto& value = std::get<Reply::Native>(completion.reply().result);
    CHECK(value.refusal == LC_OffsetCurveRefusal::CheckFailed);
    REQUIRE(value.checkReason);
    CHECK(*value.checkReason == LC_OffsetCheckResult::Reason::Layout);
    CHECK(value.engineRuns == 0);
    CHECK_FALSE(value.engineStatus);
    CHECK_FALSE(value.curve);
    const RS_Line attributes(nullptr, {0, 0}, {1, 0});
    CHECK_FALSE(completion.native(attributes));
}

TEST_CASE("Worker rejects a sub-tolerance short arc without publishing partial geometry",
          "[lc-offsetcurve][worker-client][arc][refusal]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    constexpr double seam = 1e-8;
    const LC_OffsetSourceGeometry source{
        RS_ArcData{{3.0, -4.0}, 4.0, 2.0 * M_PI - seam, seam, false}};
    const LC_OffsetSourceDefinition definition{source, .25, 1e-4, false};
    const Req::Request request{token(71), Req::GenerateSource{definition, {}}};

    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 71, 7);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::UndefinedTangent);
    CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::None);
    CHECK(result.ordinary.empty());
    CHECK_FALSE(result.curve);
    const RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    CHECK_FALSE(completion.native(attributes));
}

TEST_CASE("Worker client generates the 100-to-1 elliptic arc above its cusp radius", "[lc-offsetcurve][worker-client][ellipse][cusp]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    const double angle = M_PI / 6.0;
    const LC_OffsetSourceGeometry source{
        RS_EllipseData{{100.0, -100.0}, {100.0 * std::cos(angle), 100.0 * std::sin(angle)}, 1e-2, -0.2, 0.2, false}};
    const LC_OffsetSourceDefinition definition{source, 1.1e-2, 1e-4, false};
    REQUIRE(owned.get().submit({token(106), Req::GenerateSource{definition, {}}}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 106, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.sampleUnits, result.attemptedOutputUsage.cubicPieces, result.attemptedOutputUsage.deepEntities);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
}

TEST_CASE("Worker client preserves a high-origin ellipse source while moving its cache",
          "[lc-offsetcurve][worker-client][ellipse][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin ellipse")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    constexpr double angle = 37.0 * M_PI / 180.0;
    const RS_Vector major{1e5 * std::cos(angle), 1e5 * std::sin(angle)};
    const LC_OffsetSourceGeometry source{
        RS_EllipseData{{1e12, -2e12}, major, 0.25, 0.0, 0.0, false}};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(107), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 107, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<RS_EllipseData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    const RS_Vector translation{2.0, 3.0};
    editable->move(translation);
    REQUIRE(editable->sourceDefinition());
    const auto* moved = std::get_if<RS_EllipseData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(moved);
    CHECK(moved->center.x == 1e12 + translation.x);
    CHECK(moved->center.y == -2e12 + translation.y);
    CHECK(moved->majorP == major);
    CHECK(moved->ratio == 0.25);
    CHECK(moved->angle1 == 0.0);
    CHECK(moved->angle2 == 0.0);
    CHECK_FALSE(editable->sourceDefinition()->cacheReversed);
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) != cacheFingerprint);

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    const auto persistedFingerprint = RS_Spline::geometryFingerprint(editable->getData());
    lc::test::OutputDirectory directory("offset-high-origin-ellipse");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const PersistenceLane& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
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
        const auto* reopenedEllipse = std::get_if<RS_EllipseData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedEllipse);
        CHECK(reopenedEllipse->center.x == moved->center.x);
        CHECK(reopenedEllipse->center.y == moved->center.y);
        CHECK(reopenedEllipse->ratio == moved->ratio);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              persistedFingerprint);
    }

    auto sourceEntity = source.makeEntity();
    REQUIRE(sourceEntity);
    RS_OffsetData offset;
    offset.distance = 2500.0;
    const RS_Vector outward = major.normalized();
    offset.coord = RS_Vector{1e12, -2e12} + major + outward * 5000.0;
    offset.sideFallback = offset.coord;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {sourceEntity.get()}, false, {}};
    LC_DocumentModificationBatch batch;
    CHECK_FALSE(prepared.advance(batch));
    const auto produceRequest = prepared.request(token(108));
    REQUIRE(produceRequest);
    Receipts producedReceipts;
    REQUIRE(owned.get().submit(*produceRequest, Client::Mode::Commit,
                               producedReceipts.into(0)));
    rt.until([&] { return producedReceipts.calls[0] != 0; });
    const auto& producedCompletion = completed(producedReceipts.at(0), 108, 5);
    const auto* produced = std::get_if<Reply::Produced>(
        &producedCompletion.reply().result);
    REQUIRE(produced);
    CAPTURE(produced->source.status, produced->source.engineStatus,
            produced->source.detail, produced->outputs.size());
    REQUIRE(produced->source.status == LC_OffsetSourceStatus::Succeeded);
    REQUIRE(prepared.accept(producedCompletion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().complete());
    REQUIRE_FALSE(batch.entitiesToAdd.empty());
    prepared.release();
    qDeleteAll(batch.entitiesToAdd);
}

TEST_CASE("Worker client preserves a high-origin polynomial spline source through persistence",
          "[lc-offsetcurve][worker-client][spline][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin spline")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    RS_SplineData data{2, false};
    data.controlPoints = {center, center + RS_Vector{1e5, 1e5},
                          center + RS_Vector{2e5, 0}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights = {1, 1, 1};
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(109), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 109, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<RS_SplineData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->degree == data.degree);
    CHECK(preserved->controlPoints == data.controlPoints);
    CHECK(preserved->knotslist == data.knotslist);
    CHECK(preserved->weights == data.weights);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-spline");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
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
        const auto* reopenedSpline = std::get_if<RS_SplineData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedSpline);
        CHECK(reopenedSpline->degree == data.degree);
        REQUIRE(reopenedSpline->controlPoints.size() == data.controlPoints.size());
        for (std::size_t i = 0; i < data.controlPoints.size(); ++i)
            CHECK(reopenedSpline->controlPoints[i].distanceTo(data.controlPoints[i]) <= 1e-3);
        CHECK(reopenedSpline->knotslist == data.knotslist);
        CHECK(reopenedSpline->weights == data.weights);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker preserves current mixed fit source across a high-origin frame",
          "[lc-offsetcurve][worker-client][spline][mixed-fit][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer parent;
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    constexpr double origin = 1048576.0; // 2^20: sub-unit features remain representable
    const RS_Vector shift{origin, -origin};

    RS_SplineData worldData{2, false};
    worldData.controlPoints = {shift, shift + RS_Vector{2, 1}, shift + RS_Vector{4, 0}};
    worldData.knotslist = {0, 0, 0, 1, 1, 1};
    worldData.weights = {1, 1, 1};
    worldData.fitPoints = {shift, shift + RS_Vector{2, 0.5}, shift + RS_Vector{4, 0}};
    worldData.fitTolerance = 1e-7;
    worldData.fitTangentsConstrained = true;
    worldData.fitStartTangent = {4, 2};
    worldData.fitEndTangent = {4, -2};
    RS_Spline world{nullptr, worldData};
    REQUIRE(world.validate());
    REQUIRE(world.hasCurrentFitDefinition());
    REQUIRE(world.fitTangentsMatchCurve());

    // Derive the local input from the stored world doubles so the comparison
    // does not assume that adding a large origin preserved fractional bits.
    RS_Spline local{nullptr, world.getData()};
    local.move({-shift.x, -shift.y});
    REQUIRE(local.hasCurrentFitDefinition());
    REQUIRE(local.fitTangentsMatchCurve());
    const auto worldSource = LC_OffsetSourceGeometry::captureForGeneration(world);
    const auto localSource = LC_OffsetSourceGeometry::captureForGeneration(local);
    REQUIRE(worldSource);
    REQUIRE(localSource);
    REQUIRE(lc::test::ensureSettings());
    lc::test::OutputDirectory directory("offset-high-origin-mixed-fit");
    qint64 requestId = 98000;

    for (const double distance : {0.125, -0.125}) {
        CAPTURE(distance);
        const LC_OffsetSourceDefinition worldDefinition{*worldSource, distance, 1e-4, false};
        const LC_OffsetSourceDefinition localDefinition{*localSource, distance, 1e-4, false};
        const auto generate = [&](const LC_OffsetSourceDefinition& definition) {
            Receipts receipts;
            const qint64 id = requestId++;
            REQUIRE(owned.get().submit({token(id), Req::GenerateSource{definition, {}}},
                                      Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& completion = completed(receipts.at(0), id, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == 1);
            auto native = completion.nativeSource(attributes);
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            return native;
        };
        auto worldOffset = generate(worldDefinition);
        auto localOffset = generate(localDefinition);
        REQUIRE(worldOffset->isConsistent());
        REQUIRE(localOffset->isConsistent());

        // B(t) = (4t, 2t(1-t)); use its analytic normal independently of
        // worker generation. Nearest searches use the display approximation,
        // so the allowance also includes its tessellation error.
        for (int i = 0; i <= 20; ++i) {
            const double t = static_cast<double>(i) / 20.0;
            const double dx = 4.0, dy = 2.0 - 4.0 * t;
            const double norm = std::hypot(dx, dy);
            const RS_Vector expected{4.0 * t - distance * dy / norm,
                                     2.0 * t * (1.0 - t) + distance * dx / norm};
            const auto localNearest = localOffset->getNearestPointOnEntity(expected, true);
            const auto worldNearest = worldOffset->getNearestPointOnEntity(expected + shift, true);
            REQUIRE(localNearest.valid);
            REQUIRE(worldNearest.valid);
            CHECK(localNearest.distanceTo(expected) < 0.01);
            CHECK(worldNearest.distanceTo(expected + shift) < 0.01);
            CHECK((worldNearest - shift).distanceTo(localNearest) < 0.01);
        }

        RS_Graphic graphic;
        graphic.initForNewDocument();
        RS_Layer* layer = graphic.findLayer("0");
        REQUIRE(layer);
        auto persisted = std::unique_ptr<RS_Entity>{worldOffset->clone()};
        REQUIRE(persisted);
        persisted->setParent(&graphic);
        persisted->setLayer(layer);
        graphic.addEntity(persisted.release());
        const auto path = directory.file(distance > 0 ? "positive.dxf" : "negative.dxf");
        REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, RS2::FormatDXFRW));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened)
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        REQUIRE(reopenedCurve);
        REQUIRE(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        const auto* saved = std::get_if<RS_SplineData>(&reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(saved);
        CHECK(saved->controlPoints == worldData.controlPoints);
        CHECK(saved->fitPoints == worldData.fitPoints);
        CHECK(saved->knotslist == worldData.knotslist);
        CHECK(saved->weights == worldData.weights);
        CHECK(saved->fitTolerance == worldData.fitTolerance);
        CHECK(saved->fitTangentsConstrained);
        CHECK(saved->fitStartTangent == worldData.fitStartTangent);
        CHECK(saved->fitEndTangent == worldData.fitEndTangent);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == distance);
        for (int i = 0; i <= 20; ++i) {
            const double t = static_cast<double>(i) / 20.0;
            const double dy = 2.0 - 4.0 * t;
            const double norm = std::hypot(4.0, dy);
            const RS_Vector expected = shift + RS_Vector{
                4.0 * t - distance * dy / norm,
                2.0 * t * (1.0 - t) + distance * 4.0 / norm};
            const auto nearest = reopenedCurve->getNearestPointOnEntity(expected, true);
            REQUIRE(nearest.valid);
            CHECK(nearest.distanceTo(expected) < 0.01);
        }
    }
}

TEST_CASE("Worker round trip characterizes stale and current mixed fit bindings",
          "[lc-offsetcurve][worker-client][spline][mixed-fit][fit-binding][characterization]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer parent;
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {2,1}, {4,0}};
    data.knotslist = {0,0,0,1,1,1};
    data.weights = {1,1,1};
    data.fitPoints = {{0,0}, {2,.5}, {4,0}};
    data.fitTolerance = 1e-7;
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {4,2}; data.fitEndTangent = {4,-2};
    RS_Spline stale{nullptr, data};
    REQUIRE(stale.hasCurrentFitDefinition());
    stale.getData().fitTolerance = 2e-7; // Direct edit invalidates its binding.
    REQUIRE_FALSE(stale.hasCurrentFitDefinition());
    RS_Spline current{nullptr, stale.getData()};
    REQUIRE(current.hasCurrentFitDefinition());
    REQUIRE(current.fitTangentsMatchCurve());
    const auto staleSource = LC_OffsetSourceGeometry::captureForGeneration(stale);
    const auto currentSource = LC_OffsetSourceGeometry::captureForGeneration(current);
    REQUIRE(staleSource); REQUIRE(currentSource);
    const auto staleWire = Req::Values::encodeSourceGeometry(*staleSource);
    REQUIRE(staleWire);
    REQUIRE(staleWire == Req::Values::encodeSourceGeometry(*currentSource));

    std::unique_ptr<LC_OffsetCurve> saved;
    std::optional<std::uint64_t> fingerprint;
    for (int i=0; i<2; ++i) {
        const auto& source = i==0 ? *staleSource : *currentSource;
        const LC_OffsetSourceDefinition definition{source, .125, 1e-4, false};
        const qint64 id=99000+i;
        Receipts receipts;
        REQUIRE(owned.get().submit({token(id), Req::GenerateSource{definition, {}}},
                                   Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), id, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        auto native = completion.nativeSource(attributes);
        REQUIRE(native); REQUIRE(native->sourceDefinition());
        CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
              Req::Values::encodeSourceDefinition(definition));
        const auto actual = RS_Spline::geometryFingerprint(native->getData());
        if (fingerprint) CHECK(actual == *fingerprint); else fingerprint = actual;
        // The source is B(t)=(4t,2t(1-t)); compare its analytic left offset
        // independently of the transported spline and worker cache.
        for (int sample=0; sample<=10; ++sample) {
            const double t=static_cast<double>(sample)/10.;
            const double dy=2.-4.*t, norm=std::hypot(4.,dy);
            const RS_Vector expected{4.*t-.125*dy/norm, 2.*t*(1.-t)+.5/norm};
            const auto nearest=native->getNearestPointOnEntity(expected,true);
            REQUIRE(nearest.valid);
            CHECK(nearest.distanceTo(expected)<.01);
        }
        auto restored = native->sourceDefinition()->source.makeGenerationEntity();
        const auto* spline = dynamic_cast<const RS_Spline*>(restored.get());
        REQUIRE(spline);
        // Current wire values cannot encode the original entity binding state.
        CHECK(spline->hasCurrentFitDefinition());
        CHECK(spline->getData().fitTolerance == stale.getData().fitTolerance);
        if (i==0) saved = std::move(native);
    }
    CHECK_FALSE(stale.hasCurrentFitDefinition());
    CHECK(current.hasCurrentFitDefinition());
    REQUIRE(saved);
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic; graphic.initForNewDocument();
    saved->setParent(&graphic); saved->setLayer(graphic.getActiveLayer());
    graphic.addEntity(saved.release());
    lc::test::OutputDirectory directory("offset-stale-fit-worker-characterization");
    const auto path = directory.file("roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
    RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, path, RS2::FormatDXFRW));
    const LC_OffsetCurve* curve=nullptr;
    for (const auto* entity : reopened) if (const auto* candidate=dynamic_cast<const LC_OffsetCurve*>(entity)) {
        REQUIRE(curve == nullptr); curve=candidate;
    }
    REQUIRE(curve); REQUIRE(curve->sourceDefinition());
    auto restored = curve->sourceDefinition()->source.makeGenerationEntity();
    const auto* spline=dynamic_cast<const RS_Spline*>(restored.get());
    REQUIRE(spline); CHECK(spline->hasCurrentFitDefinition());
    CHECK(spline->getData().fitTolerance == stale.getData().fitTolerance);
    CHECK(spline->getData().fitPoints == stale.getData().fitPoints);
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == *fingerprint);
}

TEST_CASE("Worker client preserves high-origin spline-points source type through persistence",
          "[lc-offsetcurve][worker-client][spline-points][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin spline-points")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    LC_SplinePointsData data{false, false};
    data.splinePoints = {center, center + RS_Vector{1e5, 1e5},
                         center + RS_Vector{2e5, 1e5},
                         center + RS_Vector{3e5, 0}};
    data.fitTolerance = 1e-3;
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(110), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 110, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<LC_SplinePointsData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->splinePoints == data.splinePoints);
    CHECK(preserved->fitTolerance == data.fitTolerance);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-spline-points");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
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
              LC_OffsetSourceGeometry::Kind::SplinePoints);
        const auto* reopenedPoints = std::get_if<LC_SplinePointsData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedPoints);
        REQUIRE(reopenedPoints->splinePoints.size() == data.splinePoints.size());
        for (std::size_t i = 0; i < data.splinePoints.size(); ++i)
            CHECK(reopenedPoints->splinePoints[i].distanceTo(data.splinePoints[i]) <= 1e-3);
        CHECK(reopenedPoints->fitTolerance == data.fitTolerance);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker client preserves a high-origin polyline source through persistence",
          "[lc-offsetcurve][worker-client][polyline][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin polyline")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    const RS_Vector corner = center + RS_Vector{1e5, 0};
    const RS_Vector end = corner + RS_Vector{1e5, 0};
    const LC_OffsetPolylineData data{center, end, false,
        {RS_LineData{center, corner}, RS_LineData{corner, end}}};
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(111), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 111, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<LC_OffsetPolylineData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->startpoint == data.startpoint);
    CHECK(preserved->endpoint == data.endpoint);
    CHECK(preserved->segments.size() == data.segments.size());
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-polyline");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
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
        const auto* reopenedPolyline = std::get_if<LC_OffsetPolylineData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedPolyline);
        CHECK(reopenedPolyline->startpoint.distanceTo(data.startpoint) <= 1e-3);
        CHECK(reopenedPolyline->endpoint.distanceTo(data.endpoint) <= 1e-3);
        REQUIRE(reopenedPolyline->segments.size() == data.segments.size());
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker client preserves ordinary branches for a high-origin polyline corner",
          "[lc-offsetcurve][worker-client][polyline][origin][branches]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin polyline corner")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    const RS_Vector corner = center + RS_Vector{1e5, 0};
    const RS_Vector end = corner + RS_Vector{0, 1e5};
    const LC_OffsetPolylineData data{center, end, false,
        {RS_LineData{center, corner}, RS_LineData{corner, end}}};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(112), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 112, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 2);

    auto ordinary = completion.ordinary(attributes);
    REQUIRE(ordinary);
    REQUIRE(ordinary->size() == 2);
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::vector<const RS_Entity*> expected;
    for (auto& entity : *ordinary) {
        REQUIRE(entity);
        CHECK(entity->rtti() != RS2::EntityOffsetCurve);
        entity->setParent(&graphic);
        entity->setLayer(outputLayer);
        expected.push_back(entity.get());
        graphic.addEntity(entity.get());
        entity.release();
    }

    const auto sameGeometry = [](const RS_Entity& a, const RS_Entity& b) {
        if (a.rtti() != b.rtti()) return false;
        if (const auto* x = dynamic_cast<const RS_Spline*>(&a)) {
            const auto* y = dynamic_cast<const RS_Spline*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            if (xd.degree != yd.degree || xd.controlPoints.size() != yd.controlPoints.size() ||
                xd.knotslist != yd.knotslist || xd.weights != yd.weights)
                return false;
            for (std::size_t i = 0; i < xd.controlPoints.size(); ++i)
                if (xd.controlPoints[i].distanceTo(yd.controlPoints[i]) > 1e-3)
                    return false;
            return true;
        }
        if (const auto* x = dynamic_cast<const RS_Line*>(&a)) {
            const auto* y = dynamic_cast<const RS_Line*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            const bool same = xd.startpoint.distanceTo(yd.startpoint) <= 1e-3 &&
                              xd.endpoint.distanceTo(yd.endpoint) <= 1e-3;
            const bool reversed = xd.startpoint.distanceTo(yd.endpoint) <= 1e-3 &&
                                  xd.endpoint.distanceTo(yd.startpoint) <= 1e-3;
            return same || reversed;
        }
        return false;
    };

    lc::test::OutputDirectory directory("offset-high-origin-polyline-corner");
    const std::array<std::pair<RS2::FormatType, const char*>, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& [format, extension] : lanes) {
        const auto path = directory.file(extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        std::vector<const RS_Entity*> actual;
        for (const RS_Entity* entity : reopened) {
            if (entity->isDeleted()) continue;
            CHECK(entity->rtti() != RS2::EntityOffsetCurve);
            actual.push_back(entity);
        }
        REQUIRE(actual.size() == expected.size());
        std::vector<bool> matched(actual.size(), false);
        for (const RS_Entity* source : expected) {
            bool found = false;
            for (std::size_t i = 0; i < actual.size(); ++i) {
                if (matched[i] || !sameGeometry(*source, *actual[i])) continue;
                matched[i] = true;
                found = true;
                break;
            }
            CAPTURE(format, source->rtti());
            CHECK(found);
        }
    }
}

TEST_CASE("Worker ordinary completions materialize exact plain output with fresh identities", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt};
    RS_EntityContainer owner; RS_Layer layer{QStringLiteral("ordinary local")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 1}}};
    attributes.setLayer(&layer); attributes.setSourceHandle(91); attributes.setXDictHandle(92);
    attributes.setReactorHandles({93}); attributes.setOwnerLineage(94);
    attributes.setUserDefVar(QStringLiteral("ordinary-local"), QStringLiteral("kept"));
    const LC_OffsetCurveXData::XData foreign{
        std::make_shared<DRW_Variant>(1001, std::string("ORDINARY_FOREIGN")),
        std::make_shared<DRW_Variant>(1000, std::string("keep exactly"))};
    const auto stale = LC_OffsetCurveXData::forExport(foreign, LC_OffsetCurveXData::Definition{definition(), 0, {}});
    REQUIRE(stale); attributes.setDrwExtData(*stale);
    for (int mode = 0; mode < 5; ++mode) {
        auto input = generate(mode + 1); auto& op = std::get<Req::Generate>(input.operation);
        if (mode == 0) { op.definition.basis.center = {1e7, 0}; op.limits.outputBudget.maxDeepEntities = 31; }
        if (mode == 1 || mode == 4) op.limits.checkLimits.maxVertices = 1;
        if (mode == 2 || mode == 3) {
            const auto pi = std::acos(-1.0);
            op.definition.basis = mode == 2 ? RS_EllipseData{{0, 0}, {5, 0}, 1} :
                RS_EllipseData{{0, 0}, {100, 0}, .05, pi / 12, 7 * pi / 4, false};
            op.definition.distance = mode == 2 ? 5 : 4;
            op.definition.towardCentre = true; op.definition.relTolerance = mode == 2 ? 1e-4 : 1e-5;
        }
        if (mode == 4) op.throughPoint = RS_Vector{50, 50};
        Receipts receipts; REQUIRE(owned.get().submit(input, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.outcomes[0].has_value(); });
        const auto& receipt = completed(receipts.at(0), mode + 1, 0);
        const auto& result = std::get<Reply::Native>(receipt.reply().result);
        CHECK(result.engineRuns == 1); CHECK_FALSE(result.changed); CHECK_FALSE(receipt.native(attributes));
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        auto output = receipt.ordinary(attributes);
        if (mode == 4) { CHECK_FALSE(output); continue; }
        REQUIRE(output); REQUIRE(output->size() == result.ordinary.size());
        CHECK(output->empty() == (mode == 2));
        for (std::size_t i = 0; i < output->size(); ++i) {
            const auto& entity = *(*output)[i];
            CHECK(entity.rtti() != RS2::EntityOffsetCurve); CHECK(entity.getParent() == &owner);
            CHECK(entity.getLayer(false) == &layer); CHECK(entity.getPen(false) == attributes.getPen(false));
            CHECK(entity.getUserDefVar("ordinary-local") == QStringLiteral("kept"));
            const auto tags = LC_OffsetCurveXData::parseAndStrip(entity.getDrwExtData());
            CHECK(tags.knownCandidates == 0); REQUIRE(tags.remaining);
            REQUIRE(tags.remaining->size() == foreign.size() + 1);
            CHECK((*tags.remaining)[0] == foreign[0]); CHECK((*tags.remaining)[1] == foreign[1]);
            CHECK((*tags.remaining)[2]->code() == 1001);
            CHECK(*(*tags.remaining)[2]->content.s == LC_OffsetCurveXData::AppId);
            CHECK(entity.sourceHandle() == 0); CHECK(entity.xDictHandle() == 0);
            CHECK(entity.reactorHandles().empty()); CHECK(entity.ownerLineage() == 0);
            CHECK(entity.lineage() != attributes.lineage()); CHECK(entity.getId() != attributes.getId());
            const auto& raw = result.ordinary[i];
            if (const auto* line = std::get_if<Req::Segment>(&raw)) {
                REQUIRE(entity.rtti() == RS2::EntityLine);
                CHECK(exact(entity.getStartpoint(), line->start)); CHECK(exact(entity.getEndpoint(), line->end));
            } else {
                REQUIRE(entity.rtti() == RS2::EntitySpline);
                exactCache(static_cast<const RS_Spline&>(entity).getData(), std::get<RS_SplineData>(raw));
            }
        }
        CHECK(owner.count() == 0); CHECK(attributes.sourceHandle() == 91);
        CHECK(LC_OffsetCurveXData::parseAndStrip(attributes.getDrwExtData()).knownCandidates == 1);
    }
}

TEST_CASE("Modify Area previews and commits closed typed sources through the real helper",
          "[lc-offsetcurve][worker-client][produce][area][closed]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    using Kind = LC_OffsetSourceGeometry::Kind;
    const auto mode = GENERATE(Client::Mode::Preview, Client::Mode::Commit);
    const bool preview = mode == Client::Mode::Preview;
    const auto limits = preview ? LC_OffsetBatchLimits::preview() : LC_OffsetBatchLimits{};
    const auto kind = GENERATE(Kind::Circle, Kind::Ellipse, Kind::Spline, Kind::SplinePoints);
    const auto weight = kind == Kind::Spline ? GENERATE(1., .875) : 1.;
    CAPTURE(kind, preview, weight);
    std::unique_ptr<RS_Entity> source;
    if (kind == Kind::Circle) source = std::make_unique<RS_Circle>(nullptr, RS_CircleData{{0, 0}, 2});
    else if (kind == Kind::Ellipse)
        source = std::make_unique<RS_Ellipse>(nullptr, RS_EllipseData{{0, 0}, {8, 0}, .5, 0, 0, true});
    else {
        std::vector<RS_Vector> ring;
        for (int i = 0; i < 8; ++i) ring.emplace_back(10. * std::cos(M_PI_4 * i), 10. * std::sin(M_PI_4 * i));
        if (kind == Kind::Spline) {
            RS_Spline spline{nullptr, RS_SplineData{3, false}};
            for (const auto& p : ring) spline.addControlPoint(p);
            spline.setClosed(true);
            auto data = spline.getData();
            data.weights.at(4) = weight;
            source = std::make_unique<RS_Spline>(nullptr, data);
        } else {
            LC_SplinePointsData data{true, false};
            data.splinePoints = ring;
            data.fitTolerance = 1e-5;
            source = std::make_unique<LC_SplinePoints>(nullptr, data);
        }
    }
    const auto before = LC_OffsetSourceGeometry::captureForGeneration(*source);
    REQUIRE(before);
    for (int id : {1, 2}) {
        CAPTURE(id);
        RS_OffsetData data;
        data.mode = LC_OffsetMode::Area;
        data.asOffsetCurve = true;
        data.distance = kind == Kind::Circle ? 1. : .25;
        data.coord = id == 1 ? RS_Vector{0, 0} : RS_Vector{20, 0};
        LC_DocumentModificationBatch direct;
        const auto expected = RS_Modification::offsetWithOutcome(data, {source.get()}, false, {}, direct);
        REQUIRE(direct.entitiesToAdd.size() == 1);
        std::unique_ptr<RS_Entity> reference{direct.entitiesToAdd.front()};
        LC_OffsetBatchPreparation staged{data, {source.get()}, preview, limits};
        LC_DocumentModificationBatch batch;
        LC_OffsetPreviewCache cache;
        REQUIRE_FALSE(staged.advance(batch, &cache));
        const auto input = staged.request(token(id), &cache);
        REQUIRE(input);
        const auto* op = std::get_if<Req::Produce>(&input->operation);
        REQUIRE(op);
        CHECK_FALSE(op->asOffsetCurve);
        CHECK(op->preview == preview);
        CHECK(op->limits.maxSamples == limits.maxSamples);
        CHECK(op->limits.maxIntersectionPairs == limits.maxIntersectionPairs);
        REQUIRE(op->mode == LC_OffsetMode::Area);
        const auto& typed = std::get<LC_OffsetSourceGeometry>(op->source);
        CHECK(typed.kind() == kind);
        CHECK(Req::Values::encodeSourceGeometry(typed) == Req::Values::encodeSourceGeometry(*before));
        Receipts receipts;
        REQUIRE(owned.get().submit(*input, mode, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        REQUIRE(staged.accept(completed(receipts.at(0), id, 5)));
        REQUIRE(staged.advance(batch, &cache));
        REQUIRE(batch.entitiesToAdd.size() == 1);
        auto* output = batch.entitiesToAdd.front(); // Owned by staged until publication.
        const auto& row = staged.outcome().sources.front();
        CHECK(row.adoptionAttempts == 0);
        CHECK(row.usage.deepEntities == expected.sources.front().usage.deepEntities);
        if (kind == Kind::Circle) {
            REQUIRE(output->rtti() == RS2::EntityCircle);
            CHECK(output->getRadius() == (id == 1 ? 1. : 3.));
            CHECK(output->getRadius() == reference->getRadius());
        } else {
            CHECK(row.resolvedSide == (id == 1 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right));
            REQUIRE(output->rtti() == RS2::EntitySpline);
            REQUIRE(reference->rtti() == RS2::EntitySpline);
            CHECK(RS_Spline::geometryFingerprint(static_cast<RS_Spline&>(*output).getData()) ==
                  RS_Spline::geometryFingerprint(static_cast<RS_Spline&>(*reference).getData()));
            if (kind == Kind::Spline) {
                // At the leftmost knot the basis weights are 1 : 4w : 1 and the normal is horizontal.
                const double left = -10. * (std::sqrt(2.) + 4. * weight) / (2. + 4. * weight);
                const double expectedX = left + (id == 1 ? data.distance : -data.distance);
                CHECK(std::abs(output->getMin().x - expectedX) < 1e-7);
            }
        }
    }
}

TEST_CASE("Worker Produce completions materialize ordered native copies without publication authority", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_EntityContainer owner; RS_Layer layer{QStringLiteral("produce local")};
    RS_Ellipse attributes{&owner, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    attributes.setLayer(&layer); attributes.setSourceHandle(91); attributes.setXDictHandle(92);
    attributes.setReactorHandles({93}); attributes.setOwnerLineage(94);
    attributes.setUserDefVar(QStringLiteral("produce-local"), QStringLiteral("retained"));
    const LC_OffsetCurveXData::XData foreign{
        std::make_shared<DRW_Variant>(1001, std::string("PRODUCE_FOREIGN")),
        std::make_shared<DRW_Variant>(1000, std::string("keep exactly"))};
    auto stale = LC_OffsetCurveXData::forExport(foreign,
        LC_OffsetCurveXData::Definition{definition(), 0x10, {{1000, QStringLiteral("stale tail")}}});
    REQUIRE(stale); attributes.setDrwExtData(*stale);
    Req::Produce op; op.source = attributes.getData(); op.minimum = attributes.getMin(); op.maximum = attributes.getMax();
    op.context.topLevel = true; op.coordinate = {3, 2}; op.distance = .25;
    op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    CHECK_FALSE(completion.native(attributes)); CHECK_FALSE(completion.ordinary(attributes));
    auto materialized = completion.produced(attributes); REQUIRE(materialized);
    const auto& receipt = std::get<Reply::Produced>(completion.reply().result);
    const auto& outcome = materialized->outcome;
    REQUIRE(outcome.succeeded()); CHECK(outcome.complete()); CHECK_FALSE(outcome.source);
    CHECK_FALSE(outcome.sourceRemoved); CHECK(outcome.createdEntities.empty());
    CHECK(outcome.copyOutputCounts == std::vector<std::size_t>{1, 1});
    CHECK(outcome.cacheEngineRuns == 2); CHECK(outcome.adoptionAttempts == 2);
    CHECK(outcome.adoptionCheckWork.vertices == receipt.source.adoptionCheckWork.vertices);
    CHECK(outcome.adoptionCheckWork.vertices > 0);
    REQUIRE(materialized->entities.size() == 2);
    std::size_t actualDeep = 0;
    for (std::size_t i = 0; i < materialized->entities.size(); ++i) {
        const auto* curve = dynamic_cast<const LC_OffsetCurve*>(materialized->entities[i].get()); REQUIRE(curve);
        CHECK(curve->getParent() == nullptr); CHECK(curve->getLayer(false) == &layer);
        CHECK(curve->getPen(false) == attributes.getPen(false));
        CHECK(curve->getUserDefVar("produce-local") == "retained");
        CHECK(curve->sourceHandle() == 0); CHECK(curve->xDictHandle() == 0);
        CHECK(curve->reactorHandles().empty()); CHECK(curve->ownerLineage() == 0);
        CHECK(curve->lineage() != attributes.lineage()); CHECK(curve->getId() != attributes.getId());
        CHECK(curve->unknownOwnedFlags() == 0); CHECK(curve->unknownOwnedTail().empty());
        auto stripped = LC_OffsetCurveXData::parseAndStrip(curve->getDrwExtData());
        REQUIRE(stripped.remaining); CHECK(stripped.knownCandidates == 0);
        REQUIRE(stripped.remaining->size() >= 2);
        CHECK((*stripped.remaining)[0] == foreign[0]); CHECK((*stripped.remaining)[1] == foreign[1]);
        CHECK(curve->definition().distance == double(i + 1) * op.distance);
        const auto& value = std::get<Reply::Curve>(receipt.outputs[i]);
        exactCache(curve->getData(), value.cache);
        const auto checked = Geo::checkCache(curve->getData(), curve->definition(), curve->checkedWorldTolerance());
        REQUIRE(checked); // Independent test proof, not parent materialization.
        const auto cost = measureOffsetOutput({curve}, makeDefaultOffsetSourceBudget().maxDeepEntities);
        REQUIRE(cost.status == LC_OffsetTreeStatus::Ok); actualDeep += cost.deepEntities;
    }
    CHECK(outcome.usage.deepEntities == actualDeep);
    CHECK(owner.count() == 0);
    CHECK(attributes.sourceHandle() == 91);
    CHECK(LC_OffsetCurveXData::parseAndStrip(attributes.getDrwExtData())
              .knownCandidates == 1);
    auto again = completion.produced(attributes);
    REQUIRE(again);
    CHECK(again->entities[0]->getId() != materialized->entities[0]->getId());
    CHECK(outcome.cacheEngineRuns == receipt.source.cacheEngineRuns);
}

TEST_CASE("Worker Produce plain and preview copies retain only their original "
          "drawing attributes",
          Tags) {
  auto &rt = runtime();
  OwnedClient owned{rt};
  Receipts receipts;
  RS_Layer layer{QStringLiteral("plain produce")};
  RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
  source.setLayer(&layer);
  source.setUserDefVar("not ordinary", "not copied");
  source.setSourceHandle(67);
  for (int mode = 0; mode < 2; ++mode) {
    Req::Produce op;
    op.source = source.getData();
    op.minimum = source.getMin();
    op.maximum = source.getMax();
    op.context.topLevel = true;
    op.coordinate = {3, 2};
    op.distance = .25;
    op.asOffsetCurve = mode == 1;
    op.preview = mode == 1;
    REQUIRE(owned.get().submit({token(mode + 1), op}, Client::Mode::Commit,
                               receipts.into(std::size_t(mode))));
    rt.until([&] { return receipts.calls[std::size_t(mode)] != 0; });
    const auto &completion =
        completed(receipts.at(std::size_t(mode)), mode + 1, 5);
    auto made = completion.produced(source);
    REQUIRE(made);
    REQUIRE(made->outcome.succeeded());
    CHECK(made->outcome.adoptionAttempts == 0);
    REQUIRE(made->entities.size() == 1);
    const auto &entity = *made->entities[0];
    CHECK_FALSE(dynamic_cast<const LC_OffsetCurve *>(&entity));
    CHECK(entity.getParent() == nullptr);
    CHECK(entity.getLayer(false) == &layer);
    CHECK(entity.getPen(false) == source.getPen(false));
    CHECK(entity.getDrwExtData().empty());
    CHECK(entity.getUserDefVar("not ordinary").isEmpty());
    CHECK(entity.sourceHandle() == 0);
    const auto &value =
        std::get<Reply::Produced>(completion.reply().result).outputs[0];
    if (const auto *spline = std::get_if<RS_SplineData>(&value))
      exactCache(static_cast<const RS_Spline &>(entity).getData(), *spline);
    else {
      const auto &line = std::get<Req::Segment>(value);
      CHECK(exact(entity.getStartpoint(), line.start));
      CHECK(exact(entity.getEndpoint(), line.end));
    }
  }
}

TEST_CASE("Worker Produce typed refusals materialize no prefix and cannot create native entities", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    Req::Produce op; op.source = source.getData(); op.context.topLevel = true;
    op.coordinate = {3, 2}; op.distance = 0; op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    auto refused = completion.produced(source); REQUIRE(refused);
    CHECK_FALSE(refused->outcome.succeeded()); CHECK(refused->entities.empty());
    CHECK(refused->outcome.copyOutputCounts.empty()); CHECK(refused->outcome.cacheEngineRuns == 0);
    CHECK(refused->outcome.detail == LC_OffsetFailureDetail::InvalidDistance);
    CHECK_FALSE(completion.native(source)); CHECK_FALSE(completion.ordinary(source));
}

TEST_CASE("Worker Produce refuses highly rational periodic spline atomically at the self-noding cap", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Spline periodic{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15}, RS_Vector{55, -5}, RS_Vector{70, 20}, RS_Vector{50, 45},
                                   RS_Vector{15, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    periodic.setClosed(true);
    auto sourceData = periodic.getData();
    const std::vector<double> independentWeights{1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6};
    sourceData.weights = independentWeights;
    sourceData.weights.insert(sourceData.weights.end(), independentWeights.begin(), independentWeights.begin() + sourceData.degree);
    RS_Spline source{nullptr, sourceData};
    const auto original = Req::Values::encodeSourceGeometry(LC_OffsetSourceGeometry{source.getData()});
    REQUIRE(original);

    LC_CurveJet jet;
    REQUIRE(source.tryEvaluateJet(2.25, LC_CurveEvaluationSide::Interior, jet));
    const RS_Vector tangent = jet.first / jet.first.magnitude();
    RS_OffsetData offset;
    offset.coord = jet.point + RS_Vector{-tangent.y, tangent.x} * .01;
    offset.distance = .005;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
    LC_DocumentModificationBatch batch;
    REQUIRE_FALSE(prepared.advance(batch));
    const auto request = prepared.request(token(1));
    REQUIRE(request);
    REQUIRE(Req::admitted(*request));
    Receipts producedReceipts;
    REQUIRE(owned.get().submit(*request, Client::Mode::Commit, producedReceipts.into(0)));
    rt.until([&] { return producedReceipts.calls[0] != 0; });

    const auto& completion = completed(producedReceipts.at(0), 1, 5);
    const auto& reply = std::get<Reply::Produced>(completion.reply().result);
    CHECK(reply.source.status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(reply.source.engineStatus == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(reply.source.intersectionPairAllowance == LC_CurveOffset::kDefaultMaxIntersectionPairs);
    CHECK(reply.source.sampleUnits > 0);
    CHECK(reply.outputs.empty());
    auto materialized = completion.produced(source);
    REQUIRE(materialized);
    CHECK_FALSE(materialized->outcome.succeeded());
    CHECK(materialized->entities.empty());
    CHECK(materialized->outcome.copyOutputCounts.empty());

    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().source == &source);
    CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK_FALSE(prepared.outcome().sources.front().complete());
    CHECK(Req::Values::encodeSourceGeometry(LC_OffsetSourceGeometry{source.getData()}) == original);
    CHECK(batch.entitiesToAdd.empty());
    CHECK(batch.entitiesToDelete.empty());
}

TEST_CASE("Moved worker completions cannot materialize vacated successful receipts", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_Ellipse attributes{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    Req::Produce op; op.source = attributes.getData(); op.minimum = attributes.getMin(); op.maximum = attributes.getMax();
    op.context.topLevel = true; op.coordinate = {3, 2}; op.distance = .25;
    op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& original = completed(receipts.at(0), 1, 5);
    CHECK(original.isJoined());
    REQUIRE(original.produced(attributes));
    Completion moved{std::move(*receipts.outcomes[0]->completed)};
    CHECK_FALSE(original.isJoined()); CHECK(moved.isJoined());
    const auto stale = original.produced(attributes);
    CHECK_FALSE(stale.has_value());
    if (stale) { CHECK_FALSE(stale->outcome.succeeded()); CHECK_FALSE(stale->outcome.complete()); }
    auto valid = moved.produced(attributes); REQUIRE(valid); REQUIRE(valid->outcome.complete());
    REQUIRE(valid->entities.size() == 2);

    auto ordinary = generate(2); std::get<Req::Generate>(ordinary.operation).limits.checkLimits.maxVertices = 1;
    REQUIRE(owned.get().submit(ordinary, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    const auto& source = completed(receipts.at(1), 2, 0);
    const auto before = source.ordinary(attributes); REQUIRE(before); REQUIRE_FALSE(before->empty());
    Completion transferred{std::move(*receipts.outcomes[1]->completed)};
    CHECK_FALSE(source.isJoined()); CHECK(transferred.isJoined());
    CHECK_FALSE(source.ordinary(attributes));
    CHECK_FALSE(source.native(attributes)); CHECK_FALSE(source.produced(attributes));
    CHECK_FALSE(transferred.produced(attributes));
    const auto retained = transferred.ordinary(attributes); REQUIRE(retained); CHECK(retained->size() == before->size());
    moved = std::move(transferred);
    CHECK(moved.isJoined()); CHECK_FALSE(transferred.isJoined());
    CHECK_FALSE(transferred.ordinary(attributes)); CHECK_FALSE(transferred.produced(attributes));
    REQUIRE(moved.ordinary(attributes));
}

TEST_CASE("Worker membership receipts acknowledge only their unchanged raw native cache", Tags) {
    auto& rt = runtime(); Receipts receipts; OwnedClient owned(rt);
    REQUIRE(owned.get().submit(validate(1), Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& validation = completed(receipts.at(0), 1, 1);
    RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    auto curve = validation.native(attributes); REQUIRE(curve);
    const auto raw = curve->getData();
    Req::Request request{token(2), Req::CheckThrough{raw, curve->definition(), curve->checkedWorldTolerance(),
        raw.controlPoints.front(), {}}};
    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    const auto& membership = completed(receipts.at(1), 2, 4);
    const auto& result = std::get<Reply::Native>(membership.reply().result);
    REQUIRE(result); CHECK_FALSE(result.changed); CHECK_FALSE(result.curve);
    CHECK(result.engineRuns == 0); CHECK_FALSE(result.engineStatus); CHECK_FALSE(result.checkReason);
    CHECK(result.checkWork.vertices == 0); CHECK(result.throughWork.vertices > 0);
    CHECK_FALSE(membership.native(attributes));
    curve->setUserDefVar("membership", "retained");
    const auto applied = membership.apply(*curve);
    REQUIRE(applied); CHECK_FALSE(applied.changed); exactCache(curve->getData(), raw);
    CHECK(curve->getUserDefVar("membership") == "retained");
    CHECK(curve->hasEditableDefinition());
    curve->revertDirection(); REQUIRE(curve->hasEditableDefinition());
    const auto stale = membership.apply(*curve);
    CHECK_FALSE(stale); CHECK(stale.refusal == LC_OffsetCurveRefusal::Inconsistent);
    CHECK_FALSE(stale.changed); CHECK(stale.throughWork.vertices == applied.throughWork.vertices);
}

TEST_CASE("Worker client keeps one active job and replaces its single queued job", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    REQUIRE(client.submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    REQUIRE(client.submit(generate(3), Client::Mode::Preview, receipts.into(2)));
    CHECK(client.busy());
    CHECK(receipts.calls[0] == 0);
    CHECK(receipts.calls[1] == 0);
    CHECK(receipts.calls[2] == 0);
    rt.until([&] { return receipts.calls[0] && receipts.calls[1] && receipts.calls[2]; });
    CHECK_FALSE(client.busy());
    stopped(receipts.at(0), Client::Status::Superseded);
    stopped(receipts.at(1), Client::Status::Superseded);
    const auto& completion = completed(receipts.at(2), 3, 0);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    CHECK(std::get<Reply::Native>(completion.reply().result).refusal == LC_OffsetCurveRefusal::None);
    rt.settle();
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[1] == 1);
    CHECK(receipts.calls[2] == 1);
}

TEST_CASE("Worker client batch completes every request from one helper process", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    CHECK_FALSE(client.submitBatch({}, Client::Mode::Commit, receipts.into(3)));
    CHECK_FALSE(client.submitBatch({generate(2), generate(2)}, Client::Mode::Commit, receipts.into(3)));
    CHECK_FALSE(client.submitBatch(std::vector<Req::Request>(LC_OffsetWorkerWire::MaximumBatchFrames + 1, generate(1)),
        Client::Mode::Commit, receipts.into(3)));
    REQUIRE(client.submitBatch({generate(1), validate(2), generate(3)}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& outcome = receipts.at(0);
    INFO("client status=" << int(outcome.status) << " diagnostics=" << outcome.diagnostics.toStdString());
    REQUIRE(outcome.status == Client::Status::Completed);
    CHECK_FALSE(outcome.completed); CHECK(outcome.exactGeometryWorkKnown); CHECK(outcome.reaped);
    REQUIRE(outcome.batch.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        REQUIRE(outcome.batch[i]);
        CHECK(outcome.batch[i]->request().token.requestId == qint64(i + 1));
        CHECK(outcome.batch[i]->reply().token.requestId == qint64(i + 1));
        CHECK(outcome.batch[i]->reply().operation == (i == 1 ? 1u : 0u));
        CHECK(outcome.batch[i]->reply().failure == Reply::Failure::None);
    }
    // A cancelled batch delivers none of its completions; IDs keep increasing.
    REQUIRE(client.submitBatch({generate(4), generate(5)}, Client::Mode::Commit, receipts.into(1)));
    client.cancel();
    rt.until([&] { return receipts.calls[1] != 0; });
    stopped(receipts.at(1), Client::Status::Cancelled);
    CHECK(receipts.at(1).batch.empty());
    REQUIRE(client.submit(generate(6), Client::Mode::Preview, receipts.into(2)));
    rt.until([&] { return receipts.calls[2] != 0; });
    completed(receipts.at(2), 6, 0);
    CHECK(receipts.at(2).batch.empty());
    rt.settle();
    CHECK(receipts.calls[3] == 0);
}

TEST_CASE("Worker client cancels a real child and recovers without resetting request IDs", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    REQUIRE(client.submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
    client.cancel();
    CHECK(receipts.calls[0] == 0);
    rt.until([&] { return receipts.calls[0] != 0; });
    stopped(receipts.at(0), Client::Status::Cancelled);
    CHECK_FALSE(client.busy());
    CHECK_FALSE(client.submit(generate(1), Client::Mode::Preview, receipts.into(3)));
    client.cancel();
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 0);
    rt.settle();
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[3] == 0);
}

TEST_CASE("Worker client cancellation suppresses an already completed deferred delivery", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    CancelBeforeDelivery filter(client);
    REQUIRE(client.submit(generate(1), Client::Mode::Preview, receipts.into(0)));
    CHECK(receipts.calls[0] == 0);
    rt.until([&] { return receipts.calls[0] != 0; });
    REQUIRE(filter.intercepted);
    // Suppressed delivery discards its work record too: keep the reservation,
    // rather than advertise a precise total that is no longer returned.
    stopped(receipts.at(0), Client::Status::Cancelled);
    CHECK(receipts.at(0).transportWork.payloadBytes > 0);
    client.removeEventFilter(&filter);
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 0);
}

TEST_CASE("Worker client lowered deadlines time out real children and then recover", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    std::size_t slot = 0;
    for (const auto mode : {Client::Mode::Preview, Client::Mode::Commit}) {
        CAPTURE(mode);
        const auto request = heavyValidate(qint64(slot + 1));
        {
            LowerDeadlines lower(client);
            REQUIRE(client.submit(request, mode, receipts.into(slot)));
            rt.until([&] { return receipts.calls[slot] != 0; });
            stopped(receipts.at(slot), Client::Status::TimedOut);
            CHECK(receipts.at(slot).elapsedMilliseconds >= 1);
        }
        // A 1 ms deadline may expire before geometry starts. This does not qualify
        // termination of a hung geometry kernel or justify raising any work cap.
        CHECK_FALSE(client.busy());
        ++slot;
        REQUIRE(client.submit(generate(qint64(slot + 1)), mode, receipts.into(slot)));
        rt.until([&] { return receipts.calls[slot] != 0; });
        completed(receipts.at(slot), qint64(slot + 1), 0);
        ++slot;
    }
}

TEST_CASE("Worker client owner destruction drops active queued and deferred callbacks", Tags) {
    auto& rt = runtime();
    rt.helperAvailable();
    Receipts receipts;
    {
        auto owner = std::make_unique<QObject>();
        auto* client = new Client(owner.get());
        REQUIRE(client->submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
        REQUIRE(client->submit(generate(2), Client::Mode::Preview, receipts.into(1)));
        owner.reset();
    }
    rt.settle();
    CHECK(receipts.calls[0] == 0);
    CHECK(receipts.calls[1] == 0);
    {
        auto owner = std::make_unique<QObject>();
        auto* client = new Client(owner.get());
        DestroyBeforeDelivery filter(*client, owner);
        REQUIRE(client->submit(generate(1), Client::Mode::Preview, receipts.into(2)));
        rt.until([&] { return filter.intercepted; });
        CHECK_FALSE(owner);
        rt.settle();
        CHECK(receipts.calls[2] == 0);
    }
}

TEST_CASE("Joined cached Produce completions update only current caches and revoke moved-from authority",
          "[lc-offsetcurve][worker-client][preview-portable]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    source.setSourceHandle(91);
    source.setUserDefVar("cached-local", "retained");
    LC_OffsetPreviewCache parent;
    Req::CachedProduce op;
    op.produce.source = source.getData();
    op.produce.minimum = source.getMin();
    op.produce.maximum = source.getMax();
    op.produce.context.topLevel = true;
    op.produce.coordinate = {3, 2};
    op.produce.distance = .25;
    op.produce.copies = 2;
    op.produce.preview = true;
    op.produce.asOffsetCurve = true;
    auto snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    op.cache = *snapshot;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& first = completed(receipts.at(0), 1, 6);
    REQUIRE(first.updatePreviewCache(parent, &source));
    CHECK_FALSE(first.updatePreviewCache(parent, &source)); // Its original revision is stale now.
    snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    REQUIRE(snapshot->entries.size() == 2);
    op.cache = *snapshot;
    op.produce.preview = false;
    op.produce.limits.maxSamples = 1;
    op.produce.limits.maxIntersectionPairs = 1;
    REQUIRE(owned.get().submit({token(2), op}, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 6);
    auto& original = *receipts.outcomes[1]->completed;
    Completion moved{std::move(original)};
    CHECK_FALSE(original.updatePreviewCache(parent, &source));
    CHECK_FALSE(original.produced(source));
    auto prepared = moved.produced(source);
    REQUIRE(prepared);
    REQUIRE(prepared->outcome.complete());
    CHECK(prepared->outcome.cacheEngineRuns == 0);
    CHECK(prepared->outcome.sampleUnits == 0);
    CHECK(prepared->outcome.reusedCacheCopies == 2);
    CHECK(prepared->outcome.reusedCopies.size() == 2);
    CHECK(prepared->outcome.adoptionAttempts == 2);
    CHECK(prepared->outcome.adoptionCheckWork.vertices > 0);
    for (const auto& entity : prepared->entities) {
        const auto* curve = dynamic_cast<const LC_OffsetCurve*>(entity.get());
        REQUIRE(curve);
        CHECK(curve->getParent() == nullptr);
        CHECK(curve->sourceHandle() == 0);
        CHECK(curve->getUserDefVar("cached-local") == "retained");
        REQUIRE(Geo::checkCache(curve->getData(), curve->definition(), curve->checkedWorldTolerance()));
    }
    RS_Line other;
    LC_CurveOffsetMaterializationResult refused;
    refused.status = LC_CurveOffsetStatus::SingularOffset;
    parent.keep(&other, LC_CurveOffsetSide::Left, 1, makeDefaultOffsetSourceBudget(), refused);
    CHECK_FALSE(moved.updatePreviewCache(parent, &source));
    CHECK(parent.snapshot(&source)->otherEntries == 1);
    CHECK(source.sourceHandle() == 91);
}

TEST_CASE("Cached Produce carries action-wide eviction across a fresh helper process",
          "[lc-offsetcurve][worker-client][preview-portable]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    LC_OffsetPreviewCache parent;
    const auto budget = makeDefaultOffsetSourceBudget();
    LC_CurveOffsetMaterializationResult refused;
    refused.status = LC_CurveOffsetStatus::SingularOffset;
    parent.keep(&source, LC_CurveOffsetSide::Left, 10, budget, refused);
    std::vector<std::unique_ptr<RS_Line>> otherSources;
    otherSources.reserve(255);
    for (int i = 1; i <= 255; ++i) {
        otherSources.push_back(std::make_unique<RS_Line>(nullptr, RS_Vector{0, double(i)}, RS_Vector{1, double(i)}));
        parent.keep(otherSources.back().get(), LC_CurveOffsetSide::Left, 1, budget, refused);
    }

    auto snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    REQUIRE(snapshot->entries.size() == 1);
    CHECK(snapshot->otherEntries == 255);
    Req::Produce produce;
    produce.source = source.getData();
    produce.minimum = source.getMin();
    produce.maximum = source.getMax();
    produce.context.topLevel = true;
    produce.coordinate = {3, 2};
    produce.distance = .25;
    produce.copies = 1;
    produce.preview = true;
    Req::CachedProduce cached{std::move(produce), *snapshot};
    REQUIRE(owned.get().submit({token(1), std::move(cached)}, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 6);
    REQUIRE(completion.updatePreviewCache(parent, &source));

    const auto after = parent.snapshot(&source);
    REQUIRE(after);
    CHECK(after->cleared);
    CHECK(after->otherEntries == 0);
    REQUIRE(after->entries.size() == 1);
    LC_CurveOffsetMaterializationResult found;
    CHECK_FALSE(parent.find(otherSources.front().get(), LC_CurveOffsetSide::Left, 1, budget, found));
    CHECK(parent.find(&source, after->entries.front().side, after->entries.front().magnitude, budget, found));
    CHECK(found.status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Joined editable offsets retain their source through preview reuse and file reload",
          "[lc-offsetcurve][worker-client][typed-adoption]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    // Beyond the vertex curvature radius Direct has three branches, Trimmed one.
    const bool hyperbola = GENERATE(false, true);
    const auto geometry = hyperbola
        ? LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, 1., -1.5, 1.5, false}}
        : LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-4, 4}, RS_Vector{0, -4}, RS_Vector{4, 4}}}};
    const double distance = hyperbola ? -4. : 2.5;
    auto original = geometry.makeEntity(&graphic);
    REQUIRE(original);
    auto* source = original.get();
    source->setLayer(graphic.getActiveLayer());
    graphic.addEntity(original.release());
    RS_OffsetData data;
    data.coord = hyperbola ? RS_Vector{10, 0} : RS_Vector{0, 5};
    data.distance = std::abs(distance);
    data.keepOriginals = true;
    data.asOffsetCurve = true;
    LC_OffsetPreviewCache cache;
    RS_SplineData saved;
    for (const bool preview : {true, false}) {
        LC_OffsetBatchPreparation staged{data, {source}, preview, {}};
        LC_DocumentModificationBatch batch;
        REQUIRE_FALSE(staged.advance(batch, &cache));
        const int id = preview ? 1 : 2;
        auto request = staged.request(token(id), &cache);
        REQUIRE(request);
        Receipts receipts;
        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        REQUIRE(staged.accept(completed(receipts.at(0), id, 6)));
        REQUIRE(staged.advance(batch, &cache));
        REQUIRE(batch.entitiesToAdd.size() == 1);
        if (preview) {
            CHECK(batch.entitiesToAdd.front()->rtti() == RS2::EntitySpline);
            continue;
        }
        const auto& outcome = staged.outcome().sources.front();
        CHECK(outcome.reusedCacheCopies == 1);
        CHECK(outcome.cacheEngineRuns == 0);
        CHECK(outcome.adoptionAttempts == 1);
        CHECK(outcome.copiesKeptPlain == 0);
        auto* curve = dynamic_cast<LC_OffsetCurve*>(batch.entitiesToAdd.front());
        REQUIRE(curve);
        REQUIRE(curve->hasGeneralizedSourceDefinition());
        CHECK(curve->sourceDefinition()->source.kind() == geometry.kind());
        CHECK(curve->sourceDefinition()->signedDistance == distance);
        CHECK(curve->sourceDefinition()->trimmed);
        if (hyperbola) curve->revertDirection();
        REQUIRE(curve->sourceDefinition()->cacheReversed == hyperbola);
        saved = curve->getData();
        auto direct = *curve->sourceDefinition();
        direct.trimmed = false;
        REQUIRE(client.get().submit({token(3), Req::ValidateSourceCache{saved, direct, {}}},
                                    Client::Mode::Commit, receipts.into(1)));
        rt.until([&] { return receipts.calls[1] != 0; });
        const auto& rejected = completed(receipts.at(1), 3, 8);
        CHECK_FALSE(rejected.nativeValidatedSource(*source));
        staged.release();
        curve->setParent(&graphic);
        graphic.addEntity(curve);
    }
    lc::test::OutputDirectory directory("offset-trimmed-series");
    for (const auto format : {RS2::FormatDXFRW2018, RS2::FormatDWG2018}) {
        CAPTURE(format);
        const auto path = directory.file(format == RS2::FormatDXFRW2018 ? "curve.dxf" : "curve.dwg");
        REQUIRE(lc::test::exportDrawing(graphic, path, format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        int found = 0;
        for (const auto* entity : reopened) {
            const auto* native = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!native) continue;
            ++found;
            REQUIRE(native->hasGeneralizedSourceDefinition());
            exactCache(native->getData(), saved);
            CHECK(native->sourceDefinition()->trimmed);
            CHECK(native->sourceDefinition()->cacheReversed == hyperbola);
            CHECK(native->sourceDefinition()->source.kind() == geometry.kind());
            CHECK(native->sourceDefinition()->signedDistance == distance);
        }
        CHECK(found == 1);
    }
}

TEST_CASE("Ordered mixed offset batches retain numeric prefixes and bind exact helper requests",
          "[lc-offsetcurve][worker-client][ordered-preparation]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    Receipts receipts;
    class CountedLine final : public RS_Line {
    public:
        using RS_Line::RS_Line;
        mutable unsigned calls = 0;
        std::vector<RS_Entity*> createOffset(const RS_Vector& point, const double& distance) const override {
            ++calls; return RS_Line::createOffset(point, distance);
        }
    };
    CountedLine line{nullptr, {0, 0}, {2, 0}}, last{nullptr, {0, 4}, {2, 4}};
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    RS_OffsetData data; data.coord = {3, 2}; data.distance = .25; data.number = 2;
    data.multipleCopies = true; data.keepOriginals = false; data.asOffsetCurve = true;
    LC_OffsetBatchLimits limits;
    LC_OffsetPreviewCache cache;
    LC_OffsetBatchPreparation prepared{data, {&line, &source, &last}, false, limits};
    LC_DocumentModificationBatch batch;
    REQUIRE_FALSE(prepared.advance(batch, &cache)); CHECK(batch.entitiesToAdd.empty());
    CHECK(line.calls == 2); CHECK(last.calls == 0); CHECK(prepared.pendingSource() == &source);
    auto request = prepared.request(token(1), &cache); REQUIRE(request);
    REQUIRE(std::holds_alternative<Req::CachedProduce>(request->operation));
    const auto& op = std::get<Req::CachedProduce>(request->operation).produce;
    CHECK(op.limits.maxDeepEntitiesPerRequest == limits.maxDeepEntitiesPerRequest - 2);
    REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 6);
    auto otherToken = prepared.request(token(2), &cache); REQUIRE(otherToken);
    CHECK_FALSE(prepared.accept(completion));
    request = prepared.request(token(1), &cache); REQUIRE(request);
    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch, &cache)); CHECK_FALSE(prepared.pendingSource());
    REQUIRE(prepared.outcome().sources.size() == 3);
    CHECK(prepared.outcome().sources[0].source == &line);
    CHECK(prepared.outcome().sources[1].source == &source);
    CHECK(prepared.outcome().sources[2].source == &last);
    CHECK(batch.entitiesToAdd.size() == 6); CHECK(batch.entitiesToDelete.size() == 3);
    CHECK(line.calls == 2); CHECK(last.calls == 2);
    const auto outputs = batch.entitiesToAdd;
    REQUIRE(prepared.advance(batch, &cache)); CHECK(batch.entitiesToAdd == outputs);
    CHECK(line.calls == 2); CHECK(last.calls == 2);
    CHECK_FALSE(source.isDeleted()); CHECK_FALSE(line.isDeleted()); CHECK_FALSE(last.isDeleted());
}

TEST_CASE("Typed parabola sources use bounded worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][parabola]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::array<LC_Parabola, 5> sources{{
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{4, -3}, RS_Vector{15, 3}, RS_Vector{19, -5}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{7, -2}, RS_Vector{5, 7.25}, RS_Vector{-5, 0.5}}}},
        LC_Parabola{nullptr, LC_ParabolaData::FromEndPointsTangents(
            {{{0.0, 0.0}, {10.0, 0.0}}}, {{{1.0, 1e-14}, {1.0, -1e-14}}})}
    }};
    const std::array<double, 2> distances{{.5, 2.75}};
    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        LC_Parabola& source = sources[sourceIndex];
        LC_CurveJet midpoint;
        REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Interior, midpoint));
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        REQUIRE(normal.magnitude() > 0.0);
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};
        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            const double distance = distances[distanceIndex];
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(sourceIndex, distance, side);
                const std::size_t requestId = 1 + sourceIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distance; data.number = 1;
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
                      LC_OffsetSourceGeometry::Kind::Parabola);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &source);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                for (const RS_Entity* entity : batch.entitiesToAdd)
                    CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(entity));
                CHECK_FALSE(source.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}
