/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Polyline, bulge and OCS import geometry, and which imported polylines may be offset sources.

#include "lc_offsetcurve_hostilefile_fixture.h"

TEST_CASE("bulged LWPOLYLINE import preserves signed arc geometry for offset source capture",
          "[lc-offsetcurve][import-session][typed-source][polyline][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-bulged-polyline-source-import");
    const std::array<double, 4> bulges{
        std::tan(M_PI / 16.0), -std::tan(M_PI / 8.0), 1.0, -1.5};
    DRW_LWPolyline raw;
    raw.vertexnum = 6;
    raw.addVertex(DRW_Vertex2D(0, 0, bulges[0]));
    raw.addVertex(DRW_Vertex2D(2, 0, bulges[1]));
    raw.addVertex(DRW_Vertex2D(4, 0, bulges[2]));
    raw.addVertex(DRW_Vertex2D(6, 0, bulges[3]));
    raw.addVertex(DRW_Vertex2D(8, 0, 0));
    raw.addVertex(DRW_Vertex2D(10, 0, 0));

    RS_Polyline expected;
    expected.addVertex({0, 0}, bulges[0]);
    expected.addVertex({2, 0}, bulges[1]);
    expected.addVertex({4, 0}, bulges[2]);
    expected.addVertex({6, 0}, bulges[3]);
    expected.addVertex({8, 0});
    expected.addVertex({10, 0});
    const auto expectedSource = LC_OffsetSourceGeometry::capture(expected);
    REQUIRE(expectedSource);

    struct Format {
        Lane lane;
        bool dwg;
        DRW::Version version;
        const char* suffix;
    };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
        const auto [lane, dwg, version, suffix] = format;
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto path = directory.file(std::string("signed-bulges-") + suffix);
#ifdef DWGSUPPORT
        if (dwg) f::dwgPolylineFile(path, raw, version);
        else f::binaryDxfPolyline(path, raw, version);
#else
        f::binaryDxfPolyline(path, raw, version);
#endif
        auto outcome = stagedImport(path, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        auto* imported = dynamic_cast<RS_Polyline*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        const auto actualSource = LC_OffsetSourceGeometry::capture(*imported);
        REQUIRE(actualSource);
        const auto& expectedData = std::get<LC_OffsetPolylineData>(expectedSource->value);
        const auto& actualData = std::get<LC_OffsetPolylineData>(actualSource->value);
        REQUIRE(actualData.segments.size() == expectedData.segments.size());
        CHECK(actualData.closed == expectedData.closed);
        CHECK(actualData.startpoint.x == Catch::Approx(expectedData.startpoint.x).margin(1e-12));
        CHECK(actualData.startpoint.y == Catch::Approx(expectedData.startpoint.y).margin(1e-12));
        CHECK(actualData.endpoint.x == Catch::Approx(expectedData.endpoint.x).margin(1e-12));
        CHECK(actualData.endpoint.y == Catch::Approx(expectedData.endpoint.y).margin(1e-12));
        for (std::size_t i = 0; i < expectedData.segments.size(); ++i) {
            CAPTURE(dwg, version, i);
            REQUIRE(actualData.segments[i].index() == expectedData.segments[i].index());
            if (const auto* expectedArc = std::get_if<RS_ArcData>(&expectedData.segments[i])) {
                const auto& actualArc = std::get<RS_ArcData>(actualData.segments[i]);
                CHECK(actualArc.center.x == Catch::Approx(expectedArc->center.x).margin(1e-12));
                CHECK(actualArc.center.y == Catch::Approx(expectedArc->center.y).margin(1e-12));
                CHECK(actualArc.radius == Catch::Approx(expectedArc->radius).margin(1e-12));
                CHECK(actualArc.angle1 == Catch::Approx(expectedArc->angle1).margin(1e-12));
                CHECK(actualArc.angle2 == Catch::Approx(expectedArc->angle2).margin(1e-12));
                CHECK(actualArc.reversed == expectedArc->reversed);
            }
        }
    }
}

TEST_CASE("closed major-minor bulge imports generate and validate typed offset caches",
          "[lc-offsetcurve][import-session][typed-source][polyline][major-bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-imported-major-minor-bulge-worker");
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    DRW_LWPolyline raw;
    raw.flags = 1;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0, 0, 2.0));
    raw.addVertex(DRW_Vertex2D(10, 0, -0.2));
    raw.addVertex(DRW_Vertex2D(10, 10, 0));
    raw.addVertex(DRW_Vertex2D(0, 10, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    LC_OffsetWorkerClient worker;
    qint64 requestId = 1;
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
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData line{1, false};
        line.controlPoints = {segment.start, segment.end};
        line.knotslist = {0, 0, 1, 1};
        line.weights = {1, 1};
        return line;
    };

    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        CAPTURE(format.dwg, format.version);
        const auto path = directory.file(std::string("imported-source-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        const auto imported = stagedImport(path, format.lane);
        REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(imported.graphic);
        const auto* polyline = dynamic_cast<const RS_Polyline*>(f::sole(*imported.graphic));
        REQUIRE(polyline);
        const auto source = LC_OffsetSourceGeometry::capture(*polyline);
        REQUIRE(source);
        REQUIRE(source->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        const auto& data = std::get<LC_OffsetPolylineData>(source->value);
        REQUIRE(data.closed);
        REQUIRE(data.segments.size() == 4);
        const auto* positiveMajor = std::get_if<RS_ArcData>(&data.segments[0]);
        const auto* negativeMinor = std::get_if<RS_ArcData>(&data.segments[1]);
        REQUIRE(positiveMajor);
        REQUIRE(negativeMinor);
        CHECK(positiveMajor->reversed == false);
        CHECK(negativeMinor->reversed == true);
        CHECK(std::holds_alternative<RS_LineData>(data.segments[2]));
        CHECK(std::holds_alternative<RS_LineData>(data.segments[3]));

        for (const double signedDistance : {-0.25, 0.25}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const auto generationCompletion = runWorker({
                {requestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
            const auto& generationReply = generationCompletion->reply();
            REQUIRE(generationReply.failure == result::Failure::None);
            REQUIRE(generationReply.operation == 7);
            REQUIRE(std::holds_alternative<result::Native>(generationReply.result));
            const auto& generated = std::get<result::Native>(generationReply.result);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            for (const auto& item : generated.ordinary) {
                auto cache = asSpline(item);
                const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                const auto validationCompletion = runWorker({
                    {requestId++, 1, 1, 1}, req::ValidateSourceCache{cache, definition, {}}});
                const auto& validationReply = validationCompletion->reply();
                REQUIRE(validationReply.failure == result::Failure::None);
                REQUIRE(validationReply.operation == 8);
                REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                const auto& validation = std::get<result::Native>(validationReply.result);
                if (generated.ordinary.size() == 1) {
                    CHECK(validation.refusal == LC_OffsetCurveRefusal::None);
                    CHECK(validation.changed);
                } else {
                    CHECK(validation.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                    CHECK_FALSE(validation.changed);
                    CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                }
            }
        }
    }
}

TEST_CASE("imported duplicate LWPOLYLINE vertices remain ordinary and are not offset sources",
          "[lc-offsetcurve][import-session][typed-source][polyline][malformed]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-duplicate-polyline-source-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));
    raw.addVertex(DRW_Vertex2D(4, 1, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("duplicate-vertices-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif

        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<const RS_Polyline*> polylines;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        const RS_Polyline& imported = *polylines.front();
        const auto vertices = imported.getVertexes();
        REQUIRE(vertices.size() == 4);
        CHECK(vertices[1] == vertices[2]);
        REQUIRE(imported.size() == 3);
        CHECK(imported.entityAt(1)->getStartpoint() == imported.entityAt(1)->getEndpoint());
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(imported));
    }
}

TEST_CASE("imported non-consecutive repeated LWPOLYLINE vertices are not offset sources",
          "[lc-offsetcurve][import-session][typed-source][polyline][malformed][topology]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-nonconsecutive-repeat-polyline-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 5;
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 2, 0));
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(0, 2, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("repeated-vertex-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif

        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<const RS_Polyline*> polylines;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        const RS_Polyline& imported = *polylines.front();
        const auto vertices = imported.getVertexes();
        REQUIRE(vertices.size() == 5);
        CHECK(vertices[0] == vertices[3]);
        CHECK(imported.size() == 4);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(imported));
    }
}

TEST_CASE("imported self-crossing LWPOLYLINE remains ordinary but is not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-crossing-polyline-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 2, 0));
    raw.addVertex(DRW_Vertex2D(0, 2, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("crossing-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<const RS_Polyline*> polylines;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        CHECK(polylines.front()->size() == 3);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*polylines.front()));
    }
}

TEST_CASE("imported closed self-crossing LWPOLYLINE is not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][closed]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-closed-crossing-polyline-import");
    DRW_LWPolyline raw;
    raw.flags = 1;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 2, 0));
    raw.addVertex(DRW_Vertex2D(0, 2, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("closed-crossing-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        CHECK(imported->isClosed());
        CHECK(imported->size() == 4);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported adjacent bulge arc and line crossing is not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-crossing-bulge-polyline-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 3;
    raw.addVertex(DRW_Vertex2D(1, 0, 1));
    raw.addVertex(DRW_Vertex2D(-1, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("arc-line-crossing-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 2);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityArc);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityLine);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported adjacent bulge arcs crossing twice are not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-crossing-bulge-arcs-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 3;
    raw.addVertex(DRW_Vertex2D(1, 0, std::tan(-5.0 * M_PI / 12.0)));
    raw.addVertex(DRW_Vertex2D(0.5, std::sqrt(3.0) / 2.0,
                                std::tan(M_PI / 3.0)));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("arc-arc-crossing-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 2);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityArc);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityArc);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported overlapping coincident bulge arcs are not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-overlapping-coincident-bulge-arcs-import");
    DRW_LWPolyline raw;
    raw.vertexnum = 3;
    raw.addVertex(DRW_Vertex2D(1, 0, std::tan(M_PI / 6.0)));
    raw.addVertex(DRW_Vertex2D(-0.5, std::sqrt(3.0) / 2.0,
                                std::tan(5.0 * M_PI / 12.0)));
    raw.addVertex(DRW_Vertex2D(0.5, std::sqrt(3.0) / 2.0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("overlapping-arcs-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 2);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityArc);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityArc);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported near-concentric bulge arcs crossing twice are not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-near-concentric-bulge-arcs-import");
    constexpr double centerShift = 1.0e-8;
    const double joinAngle = 3.0 * M_PI / 2.0 - std::atan(centerShift);
    const double radius = std::hypot(centerShift, 1.0);
    DRW_LWPolyline raw;
    raw.vertexnum = 3;
    raw.addVertex(DRW_Vertex2D(1, 0, std::tan(3.0 * M_PI / 8.0)));
    raw.addVertex(DRW_Vertex2D(0, -1, -std::tan(joinAngle / 4.0)));
    raw.addVertex(DRW_Vertex2D(centerShift + radius, 0, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("near-concentric-arcs-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 2);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityArc);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityArc);
        const auto* firstArc = dynamic_cast<const RS_Arc*>(imported->entityAt(0));
        const auto* secondArc = dynamic_cast<const RS_Arc*>(imported->entityAt(1));
        REQUIRE(firstArc);
        REQUIRE(secondArc);
        CHECK(firstArc->isPointOnEntity({0, 1}, 1.0e-9));
        CHECK(secondArc->isPointOnEntity({0, 1}, 1.0e-9));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported near-tangent line and arc crossing is not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-near-tangent-line-arc-import");
    constexpr double radialOffset = 1.0e-10;
    constexpr double lineHalfLength = 1.0e-6;
    const double y = 1.0 - radialOffset;
    const double x = std::sqrt(1.0 - y * y);
    const double joinAngle = std::atan2(y, x);
    const double arcStart = joinAngle - 1.0e-6;
    const double arcEnd = joinAngle + 1.0e-3;
    const double arcStartX = std::cos(arcStart);
    const double arcStartY = std::sin(arcStart);
    const double arcEndX = std::cos(arcEnd);
    const double arcEndY = std::sin(arcEnd);
    DRW_LWPolyline raw;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(x - lineHalfLength, y, 0.0));
    raw.addVertex(DRW_Vertex2D(x + lineHalfLength, y, 0.0));
    raw.addVertex(DRW_Vertex2D(arcStartX, arcStartY,
                               std::tan((arcEnd - arcStart) / 4.0)));
    raw.addVertex(DRW_Vertex2D(arcEndX, arcEndY, 0.0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("near-tangent-line-arc-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 3);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityLine);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityLine);
        CHECK(imported->entityAt(2)->rtti() == RS2::EntityArc);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported near-parallel line crossing is not an offset source",
          "[lc-offsetcurve][import-session][typed-source][polyline][topology]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-near-parallel-line-crossing-import");
    constexpr double offset = 1.0e-10;
    DRW_LWPolyline raw;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex2D(3.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex2D(2.0, offset, 0.0));
    raw.addVertex(DRW_Vertex2D(1.0, -offset, 0.0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("near-parallel-lines-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
        else f::binaryDxfPolyline(path, raw, format.version);
#else
        f::binaryDxfPolyline(path, raw, format.version);
#endif
        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const RS_Polyline* imported = nullptr;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity)) {
                REQUIRE(imported == nullptr);
                imported = polyline;
            }
        }
        REQUIRE(imported);
        REQUIRE(imported->size() == 3);
        CHECK(imported->entityAt(0)->rtti() == RS2::EntityLine);
        CHECK(imported->entityAt(1)->rtti() == RS2::EntityLine);
        CHECK(imported->entityAt(2)->rtti() == RS2::EntityLine);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*imported));
    }
}

TEST_CASE("imported repeated and near-coincident polyline vertices are refused as offset sources",
          "[lc-offsetcurve][import-session][typed-source][polyline][malformed][topology]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-polyline-repeated-vertex-topology-import");
    struct Shape { DRW_LWPolyline polyline; bool closed; const char* name; };
    std::array<Shape, 4> shapes{};
    shapes[0].closed = false;
    shapes[0].name = "open-return";
    shapes[0].polyline.vertexnum = 3;
    shapes[0].polyline.addVertex(DRW_Vertex2D(0, 0, 0));
    shapes[0].polyline.addVertex(DRW_Vertex2D(2, 0, 0));
    shapes[0].polyline.addVertex(DRW_Vertex2D(0, 0, 0));
    shapes[1].closed = true;
    shapes[1].name = "closed-interior-repeat";
    shapes[1].polyline.flags = 1;
    shapes[1].polyline.vertexnum = 5;
    shapes[1].polyline.addVertex(DRW_Vertex2D(0, 0, 0));
    shapes[1].polyline.addVertex(DRW_Vertex2D(2, 0, 0));
    shapes[1].polyline.addVertex(DRW_Vertex2D(2, 2, 0));
    shapes[1].polyline.addVertex(DRW_Vertex2D(0, 0, 0));
    shapes[1].polyline.addVertex(DRW_Vertex2D(0, 2, 0));
    shapes[2].closed = false;
    shapes[2].name = "near-coincident-nonconsecutive";
    shapes[2].polyline.vertexnum = 5;
    shapes[2].polyline.addVertex(DRW_Vertex2D(0, 0, 0));
    shapes[2].polyline.addVertex(DRW_Vertex2D(2, 0, 0));
    shapes[2].polyline.addVertex(DRW_Vertex2D(2, 2, 0));
    shapes[2].polyline.addVertex(DRW_Vertex2D(1.0e-15, 1.0e-15, 0));
    shapes[2].polyline.addVertex(DRW_Vertex2D(0, 2, 0));
    shapes[3].closed = false;
    shapes[3].name = "near-coincident-exponent-boundary";
    shapes[3].polyline.vertexnum = 5;
    shapes[3].polyline.addVertex(DRW_Vertex2D(2, 2, 0));
    shapes[3].polyline.addVertex(DRW_Vertex2D(4, 2, 0));
    shapes[3].polyline.addVertex(DRW_Vertex2D(4, 4, 0));
    shapes[3].polyline.addVertex(DRW_Vertex2D(std::nextafter(2.0, 0.0), 2, 0));
    shapes[3].polyline.addVertex(DRW_Vertex2D(2, 4, 0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& shape : shapes) {
        for (const auto& format : formats) {
#ifndef DWGSUPPORT
            if (format.dwg) continue;
#endif
            const auto path = directory.file(std::string(shape.name) + "-" + format.suffix);
#ifdef DWGSUPPORT
            if (format.dwg) f::dwgPolylineFile(path, shape.polyline, format.version);
            else f::binaryDxfPolyline(path, shape.polyline, format.version);
#else
            f::binaryDxfPolyline(path, shape.polyline, format.version);
#endif

            auto outcome = stagedImport(path, format.lane);
            REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(outcome.graphic);
            std::vector<const RS_Polyline*> polylines;
            for (const RS_Entity* entity : *outcome.graphic) {
                if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                    polylines.push_back(polyline);
            }
            REQUIRE(polylines.size() == 1);
            const RS_Polyline& imported = *polylines.front();
            CHECK(imported.isClosed() == shape.closed);
            const auto vertices = imported.getVertexes();
            CHECK(vertices.size() == shape.polyline.vertlist.size() + (shape.closed ? 1U : 0U));
            if (shape.name == std::string("near-coincident-nonconsecutive"))
                CHECK(vertices[0].distanceTo(vertices[3]) < 1.0e-14);
            if (shape.name == std::string("near-coincident-exponent-boundary"))
                CHECK(vertices[0].distanceTo(vertices[3]) < 1.0e-14);
            CHECK_FALSE(LC_OffsetSourceGeometry::capture(imported));
        }
    }
}

TEST_CASE("legacy 2D POLYLINE import preserves signed bulge source geometry",
          "[lc-offsetcurve][import-session][typed-source][polyline][legacy]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-legacy-polyline-source-import");
    const double positiveBulge = std::tan(M_PI / 16.0);
    const double negativeBulge = -std::tan(M_PI / 8.0);
    DRW_Polyline raw;
    raw.addVertex(DRW_Vertex(0, 0, 0, positiveBulge));
    raw.addVertex(DRW_Vertex(2, 0, 0, negativeBulge));
    raw.addVertex(DRW_Vertex(4, 0, 0, 0));
    raw.addVertex(DRW_Vertex(6, 1, 0, 0));

    RS_Polyline expected;
    expected.addVertex({0, 0}, positiveBulge);
    expected.addVertex({2, 0}, negativeBulge);
    expected.addVertex({4, 0});
    expected.addVertex({6, 1});
    const auto expectedSource = LC_OffsetSourceGeometry::capture(expected);
    REQUIRE(expectedSource);
    const auto& expectedData = std::get<LC_OffsetPolylineData>(expectedSource->value);

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 4> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("legacy-polyline-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwg2dPolylineFile(path, raw, format.version);
        else f::binaryDxf2dPolyline(path, raw, format.version);
#else
        f::binaryDxf2dPolyline(path, raw, format.version);
#endif

        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<const RS_Polyline*> polylines;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        const auto actualSource = LC_OffsetSourceGeometry::capture(*polylines.front());
        REQUIRE(actualSource);
        REQUIRE(actualSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        const auto& actualData = std::get<LC_OffsetPolylineData>(actualSource->value);
        CHECK(actualData.closed == expectedData.closed);
        CHECK(actualData.startpoint.distanceTo(expectedData.startpoint) < 1.0e-12);
        CHECK(actualData.endpoint.distanceTo(expectedData.endpoint) < 1.0e-12);
        REQUIRE(actualData.segments.size() == expectedData.segments.size());
        for (std::size_t i = 0; i < expectedData.segments.size(); ++i) {
            REQUIRE(actualData.segments[i].index() == expectedData.segments[i].index());
            if (std::holds_alternative<RS_LineData>(expectedData.segments[i])) {
                const auto& actual = std::get<RS_LineData>(actualData.segments[i]);
                const auto& wanted = std::get<RS_LineData>(expectedData.segments[i]);
                CHECK(actual.startpoint.distanceTo(wanted.startpoint) < 1.0e-12);
                CHECK(actual.endpoint.distanceTo(wanted.endpoint) < 1.0e-12);
            } else {
                const auto& actual = std::get<RS_ArcData>(actualData.segments[i]);
                const auto& wanted = std::get<RS_ArcData>(expectedData.segments[i]);
                CHECK(actual.center.distanceTo(wanted.center) < 1.0e-12);
                CHECK(actual.radius == Catch::Approx(wanted.radius).margin(1.0e-12));
                CHECK(actual.angle1 == Catch::Approx(wanted.angle1).margin(1.0e-12));
                CHECK(actual.angle2 == Catch::Approx(wanted.angle2).margin(1.0e-12));
                CHECK(actual.reversed == wanted.reversed);
            }
        }
    }
}

TEST_CASE("legacy 3D POLYLINE projections remain visible but are not offset sources",
          "[lc-offsetcurve][import-session][typed-source][polyline][legacy][3d]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-legacy-3d-polyline-provenance");
    DRW_Polyline raw;
    raw.flags = 8;
    raw.addVertex(DRW_Vertex(0, 0, 5, 0));
    raw.addVertex(DRW_Vertex(2, 0, 7, 0));
    raw.addVertex(DRW_Vertex(3, 2, 9, 0));
    raw.extData.push_back(std::make_shared<DRW_Variant>(1001, "LibreCad"));
    raw.extData.push_back(
        std::make_shared<DRW_Variant>(1000, "input-before-projection"));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 4> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    std::unique_ptr<RS_Graphic> roundTripSource;
    const auto hasProjectionMarker = [](const RS_Polyline& polyline) {
        return std::any_of(polyline.getDrwExtData().begin(),
                           polyline.getDrwExtData().end(), [](const auto& value) {
            return value && value->code() == 1001 &&
                   value->type() == DRW_Variant::STRING &&
                   std::string{value->c_str()} == "LibreCAD_POLYLINE_3D";
        });
    };
    const auto hasInputXData = [](const RS_Polyline& polyline) {
        const auto& values = polyline.getDrwExtData();
        bool app = false;
        bool payload = false;
        for (const auto& value : values) {
            if (!value || value->type() != DRW_Variant::STRING) continue;
            if (value->code() == 1001 && std::string{value->c_str()} == "LibreCad")
                app = true;
            if (value->code() == 1000 &&
                std::string{value->c_str()} == "input-before-projection")
                payload = true;
        }
        return app && payload;
    };

    for (const auto& input : formats) {
#ifndef DWGSUPPORT
        if (input.dwg) continue;
#endif
        const auto path = directory.file(std::string("legacy-3d-") + input.suffix);
#ifdef DWGSUPPORT
        if (input.dwg) f::dwg2dPolylineFile(path, raw, input.version);
        else f::binaryDxf2dPolyline(path, raw, input.version);
#else
        f::binaryDxf2dPolyline(path, raw, input.version);
#endif
        auto outcome = stagedImport(path, input.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<RS_Polyline*> polylines;
        for (RS_Entity* entity : *outcome.graphic) {
            if (auto* polyline = dynamic_cast<RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        CHECK(polylines.front()->getVertexes().size() == 3);
        CHECK(polylines.front()->getVertexes()[0].z == 0.0);
        CHECK(hasProjectionMarker(*polylines.front()));
        CHECK(hasInputXData(*polylines.front()));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*polylines.front()));
        if (input.lane == Lane::Binary18)
            roundTripSource = std::move(outcome.graphic);
    }

    REQUIRE(roundTripSource);
    const auto dxf = directory.file("roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(*roundTripSource, dxf, RS2::FormatDXFRW2018));
    const auto appRecords = lc::test::dxfRecords(dxf, "APPID");
    CHECK(std::any_of(appRecords.begin(), appRecords.end(), [](const auto& record) {
        return record.own(2) == std::vector<std::string>{"LibreCAD_POLYLINE_3D"};
    }));
    const auto dxfRecords = lc::test::dxfRecords(dxf);
    CHECK(std::any_of(dxfRecords.begin(), dxfRecords.end(), [](const auto& record) {
        const auto markers = record.own(1001);
        return std::find(markers.begin(), markers.end(),
                         "LibreCAD_POLYLINE_3D") != markers.end();
    }));

    RS_Graphic reopenedDxf;
    REQUIRE(lc::test::importDrawing(reopenedDxf, dxf, RS2::FormatDXFRW2018));
    std::size_t visibleDxfPolylines = 0;
    for (RS_Entity* entity : reopenedDxf) {
        if (auto* polyline = dynamic_cast<RS_Polyline*>(entity)) {
            ++visibleDxfPolylines;
            CHECK(hasProjectionMarker(*polyline));
            CHECK_FALSE(LC_OffsetSourceGeometry::capture(*polyline));
        }
    }
    CHECK(visibleDxfPolylines == 1);

#ifdef DWGSUPPORT
    const RS_Polyline* importedProjection = nullptr;
    for (const RS_Entity* entity : *roundTripSource) {
        if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
            importedProjection = polyline;
    }
    REQUIRE(importedProjection);
    REQUIRE(hasProjectionMarker(*importedProjection));
    RS_Graphic cleanDwg;
    cleanDwg.initForNewDocument();
    cleanDwg.addEntity(new RS_Line(&cleanDwg, RS_LineData({0.0, 0.0}, {1.0, 1.0})));
    auto dwgPolyline = std::make_unique<RS_Polyline>(
        &cleanDwg, RS_PolylineData{RS_Vector{}, RS_Vector{}, false});
    dwgPolyline->addVertex({0.0, 0.0});
    dwgPolyline->addVertex({2.0, 0.0});
    dwgPolyline->setDrwExtData(importedProjection->getDrwExtData());
    cleanDwg.addEntity(dwgPolyline.release());
    const auto dwg = directory.file("roundtrip.dwg");
    RS_FilterDXFRW dwgWriter;
    const bool dwgExported = dwgWriter.fileExport(
        cleanDwg, lc::test::toQString(dwg), RS2::FormatDWG2018);
    INFO(dwgWriter.dwgExportAdmissionReport().toStdString());
    INFO(dwgWriter.exportReport().toStdString());
    REQUIRE(dwgExported);
    RS_Graphic reopenedDwg;
    REQUIRE(lc::test::importDrawing(reopenedDwg, dwg, RS2::FormatDWG2018));
    CHECK(reopenedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
        "LibreCAD_POLYLINE_3D") != nullptr);
    std::size_t visibleDwgPolylines = 0;
    for (RS_Entity* entity : reopenedDwg) {
        if (auto* polyline = dynamic_cast<RS_Polyline*>(entity)) {
            ++visibleDwgPolylines;
            CHECK(hasProjectionMarker(*polyline));
            CHECK_FALSE(LC_OffsetSourceGeometry::capture(*polyline));
        }
    }
    CHECK(visibleDwgPolylines == 1);
#endif
}

TEST_CASE("non-axial LWPOLYLINEs remain visible as marked XY projections",
          "[lc-offsetcurve][import-session][typed-source][polyline][ocs]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-non-axial-lwpolyline-projection");
    DRW_LWPolyline raw;
    raw.vertexnum = 3;
    raw.extPoint = {0.6, 0.0, 0.8};
    raw.elevation = 3.0;
    raw.addVertex(DRW_Vertex2D(0.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex2D(2.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex2D(2.0, 2.0, 0.0));

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    std::unique_ptr<RS_Graphic> sourceDrawing;
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto input = directory.file(format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwgPolylineFile(input, raw, format.version);
        else f::binaryDxfPolyline(input, raw, format.version);
#else
        f::binaryDxfPolyline(input, raw, format.version);
#endif
        auto outcome = stagedImport(input, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        auto* projected = dynamic_cast<RS_Polyline*>(f::sole(*outcome.graphic));
        REQUIRE(projected);
        const auto points = projected->getVertexes();
        REQUIRE(points.size() == 3);
        CHECK(points[0].x == Catch::Approx(1.8));
        CHECK(points[0].y == Catch::Approx(0.0));
        CHECK(points[1].x == Catch::Approx(1.8));
        CHECK(points[1].y == Catch::Approx(2.0));
        CHECK(points[2].x == Catch::Approx(0.2));
        CHECK(points[2].y == Catch::Approx(2.0));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projected));

        const auto& ext = projected->getDrwExtData();
        const auto app = std::find_if(ext.begin(), ext.end(), [](const auto& value) {
            return value && value->code() == 1001 &&
                   value->type() == DRW_Variant::STRING &&
                   std::string{value->c_str()} == "LibreCAD_POLYLINE_OCS";
        });
        REQUIRE(app != ext.end());
        const auto normal = std::find_if(std::next(app), ext.end(), [](const auto& value) {
            return value && value->code() == 1010 &&
                   value->type() == DRW_Variant::COORD;
        });
        REQUIRE(normal != ext.end());
        REQUIRE((*normal)->coord() != nullptr);
        CHECK((*normal)->coord()->x == Catch::Approx(0.6));
        CHECK((*normal)->coord()->y == Catch::Approx(0.0));
        CHECK((*normal)->coord()->z == Catch::Approx(0.8));
        if (!format.dwg) sourceDrawing = std::move(outcome.graphic);
    }

    REQUIRE(sourceDrawing);
    const auto *straightSource =
        dynamic_cast<const RS_Polyline *>(f::sole(*sourceDrawing));
    REQUIRE(straightSource);
    const auto straightPoints = straightSource->getVertexes();
    REQUIRE(straightPoints.size() == 3);

    DRW_LWPolyline bulged = raw;
    bulged.vertlist.front()->bulge = std::tan(M_PI / 8.0);
    bulged.extData.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("FixtureSourceData")));
    bulged.extData.push_back(std::make_shared<DRW_Variant>(
        1000, std::string("preserve-this-xdata")));
    const auto unsupportedArc = directory.file("non-axial-bulge.dxf");
    f::binaryDxfPolyline(unsupportedArc, bulged, DRW::AC1032);
    const auto unsupportedOutcome = stagedImport(unsupportedArc, Lane::Binary18);
    REQUIRE(unsupportedOutcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(unsupportedOutcome.graphic);
    REQUIRE(std::distance(unsupportedOutcome.graphic->begin(),
                          unsupportedOutcome.graphic->end()) == 2);
    const RS_Ellipse *projectedArc = nullptr;
    const RS_Line *projectedLine = nullptr;
    for (const RS_Entity *entity : *unsupportedOutcome.graphic) {
      if (const auto *ellipse = dynamic_cast<const RS_Ellipse *>(entity))
        projectedArc = ellipse;
      if (const auto *line = dynamic_cast<const RS_Line *>(entity))
        projectedLine = line;
    }
    REQUIRE(projectedArc);
    REQUIRE(projectedLine);
    CHECK(std::isfinite(projectedArc->getCenter().x));
    CHECK(std::isfinite(projectedArc->getCenter().y));
    CHECK(projectedArc->getMajorRadius() == Catch::Approx(std::sqrt(2.0)));
    CHECK(projectedArc->getRatio() == Catch::Approx(0.8));
    const auto samePoint = [](const RS_Vector &lhs, const RS_Vector &rhs) {
      return std::hypot(lhs.x - rhs.x, lhs.y - rhs.y) < 1e-8;
    };
    CHECK(samePoint(projectedArc->getStartpoint(), RS_Vector{1.8, 0.0}));
    CHECK(samePoint(projectedArc->getEndpoint(), RS_Vector{1.8, 2.0}));
    CHECK(samePoint(projectedLine->getStartpoint(), RS_Vector{1.8, 2.0}));
    CHECK(samePoint(projectedLine->getEndpoint(), RS_Vector{0.2, 2.0}));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projectedArc));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projectedLine));
    const auto hasFragmentXData = [](const RS_Entity &entity) {
      const auto &ext = entity.getDrwExtData();
      const auto app = std::find_if(ext.begin(), ext.end(), [](const auto &value) {
        return value && value->code() == 1001 &&
               value->type() == DRW_Variant::STRING &&
               std::string{value->c_str()} == "FixtureSourceData";
      });
      return app != ext.end() && std::next(app) != ext.end() &&
             (*std::next(app))->code() == 1000 &&
             (*std::next(app))->type() == DRW_Variant::STRING &&
             std::string{(*std::next(app))->c_str()} == "preserve-this-xdata";
    };
    const auto hasProjectionApp = [](const RS_Entity &entity,
                                     const std::string &appName) {
      const auto &ext = entity.getDrwExtData();
      return std::any_of(ext.begin(), ext.end(), [&appName](const auto &value) {
        return value && value->code() == 1001 &&
               value->type() == DRW_Variant::STRING &&
               std::string{value->c_str()} == appName;
      });
    };
    CHECK(hasFragmentXData(*projectedArc));
    CHECK(hasFragmentXData(*projectedLine));

    const auto bulgedDwgInput = directory.file("bulged-input.dwg");
    f::dwgPolylineFile(bulgedDwgInput, bulged, DRW::AC1032);
    auto importedBulgedDwg = stagedImport(bulgedDwgInput, Lane::Eed18);
    REQUIRE(importedBulgedDwg.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(importedBulgedDwg.graphic);
    REQUIRE(std::distance(importedBulgedDwg.graphic->begin(),
                          importedBulgedDwg.graphic->end()) == 2);
    for (const RS_Entity *entity : *importedBulgedDwg.graphic) {
      CHECK(hasFragmentXData(*entity));
      CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
    }
    const auto checkDwgOriginProjection = [&](const RS_Graphic &drawing) {
      REQUIRE(std::distance(drawing.begin(), drawing.end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : drawing) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(ellipse->getMajorRadius() == Catch::Approx(std::sqrt(2.0)));
      CHECK(ellipse->getRatio() == Catch::Approx(0.8));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getStartpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getEndpoint(), RS_Vector{0.2, 2.0}));
    };

    struct BulgedFormat {
      Lane lane;
      bool dwg;
      DRW::Version version;
      const char *suffix;
    };
    const std::array<BulgedFormat, 5> bulgedFormats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    for (const auto &format : bulgedFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      const auto path = directory.file(std::string("bulged-") + format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, bulged, format.version);
      else
        f::binaryDxfPolyline(path, bulged, format.version);
#else
      f::binaryDxfPolyline(path, bulged, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(), imported.graphic->end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(ellipse->getMajorRadius() == Catch::Approx(std::sqrt(2.0)));
      CHECK(ellipse->getRatio() == Catch::Approx(0.8));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getStartpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getEndpoint(), RS_Vector{0.2, 2.0}));
    }

    const std::array<std::pair<const char *, double>, 2> ocsBulgeVariants{{
        {"negative-minor", -std::tan(M_PI / 8.0)},
        {"positive-major", 2.0}}};
    for (const auto &[variantName, bulge] : ocsBulgeVariants) {
      for (const auto &format : bulgedFormats) {
#ifndef DWGSUPPORT
        if (format.dwg)
          continue;
#endif
        DRW_LWPolyline fixture = bulged;
        fixture.vertlist.front()->bulge = bulge;
        const auto path = directory.file(std::string("ocs-") + variantName +
                                         "-" + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg)
          f::dwgPolylineFile(path, fixture, format.version);
        else
          f::binaryDxfPolyline(path, fixture, format.version);
#else
        f::binaryDxfPolyline(path, fixture, format.version);
#endif
        const auto imported = stagedImport(path, format.lane);
        INFO(variantName << " " << format.suffix);
        REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(imported.graphic);
        REQUIRE(std::distance(imported.graphic->begin(),
                              imported.graphic->end()) == 2);
        const RS_Ellipse *ellipse = nullptr;
        const RS_Line *line = nullptr;
        for (const RS_Entity *entity : *imported.graphic) {
          CHECK(hasFragmentXData(*entity));
          CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
          CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
          if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
            ellipse = candidate;
            CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
          }
          if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
            line = candidate;
        }
        REQUIRE(ellipse);
        REQUIRE(line);
        CHECK(ellipse->getAngleLength() ==
              Catch::Approx(std::abs(4.0 * std::atan(bulge))));
        CHECK(std::isfinite(ellipse->getMajorRadius()));
        CHECK(ellipse->getMajorRadius() > 0.0);
        CHECK(ellipse->getRatio() == Catch::Approx(0.8));
        CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
        CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
        CHECK(samePoint(line->getStartpoint(), RS_Vector{1.8, 2.0}));
        CHECK(samePoint(line->getEndpoint(), RS_Vector{0.2, 2.0}));
      }
    }

    const auto projectedDxf = directory.file("bulged-roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(*unsupportedOutcome.graphic, projectedDxf,
                                    RS2::FormatDXFRW2018));
    const auto projectedAppIds = lc::test::dxfRecords(projectedDxf, "APPID");
    CHECK(std::any_of(projectedAppIds.begin(), projectedAppIds.end(),
                      [](const auto &record) {
      const auto names = record.own(2);
      return names.size() == 1 && names.front() == "LibreCAD_POLYLINE_OCS";
    }));
    RS_Graphic reopenedBulged;
    REQUIRE(lc::test::importDrawing(reopenedBulged, projectedDxf,
                                    RS2::FormatDXFRW2018));
    REQUIRE(std::distance(reopenedBulged.begin(), reopenedBulged.end()) == 2);
    for (const RS_Entity *entity : reopenedBulged)
      CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
    for (const RS_Entity *entity : reopenedBulged)
      CHECK(hasFragmentXData(*entity));
#ifdef DWGSUPPORT
    const auto projectedDwg = directory.file("bulged-roundtrip.dwg");
    RS_FilterDXFRW projectedWriter;
    REQUIRE(projectedWriter.fileExport(*unsupportedOutcome.graphic,
                                       lc::test::toQString(projectedDwg),
                                       RS2::FormatDWG2018));
    RS_Graphic reopenedBulgedDwg;
    REQUIRE(lc::test::importDrawing(reopenedBulgedDwg, projectedDwg,
                                    RS2::FormatDWG2018));
    REQUIRE(std::distance(reopenedBulgedDwg.begin(),
                          reopenedBulgedDwg.end()) == 2);
    for (const RS_Entity *entity : reopenedBulgedDwg)
      CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
    for (const RS_Entity *entity : reopenedBulgedDwg)
      CHECK(hasFragmentXData(*entity));
    CHECK(reopenedBulgedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_POLYLINE_OCS") != nullptr);

    const auto fromDwgDxf = directory.file("bulged-from-dwg.dxf");
    REQUIRE(lc::test::exportDrawing(*importedBulgedDwg.graphic, fromDwgDxf,
                                    RS2::FormatDXFRW2018));
    RS_Graphic reopenedFromDwgDxf;
    REQUIRE(lc::test::importDrawing(reopenedFromDwgDxf, fromDwgDxf,
                                    RS2::FormatDXFRW2018));
    checkDwgOriginProjection(reopenedFromDwgDxf);

    const auto fromDwgDwg = directory.file("bulged-from-dwg.dwg");
    RS_FilterDXFRW fromDwgWriter;
    REQUIRE(fromDwgWriter.fileExport(*importedBulgedDwg.graphic,
                                     lc::test::toQString(fromDwgDwg),
                                     RS2::FormatDWG2018));
    RS_Graphic reopenedFromDwgDwg;
    REQUIRE(lc::test::importDrawing(reopenedFromDwgDwg, fromDwgDwg,
                                    RS2::FormatDWG2018));
    checkDwgOriginProjection(reopenedFromDwgDwg);
    CHECK(reopenedFromDwgDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_POLYLINE_OCS") != nullptr);
    CHECK(reopenedFromDwgDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_CONIC_OCS") != nullptr);
#endif

    const auto checkBulgeVariant = [&](double bulge, bool closed,
                                       const char *name) {
      DRW_LWPolyline variant = raw;
      variant.flags = closed ? 1 : 0;
      variant.vertlist.front()->bulge = bulge;
      const auto path = directory.file(name);
      f::binaryDxfPolyline(path, variant, DRW::AC1032);
      auto imported = stagedImport(path, Lane::Binary18);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == (closed ? 3 : 2));
      const RS_Ellipse *ellipse = nullptr;
      std::size_t lineCount = 0;
      for (const RS_Entity *entity : *imported.graphic) {
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity))
          ellipse = candidate;
        if (dynamic_cast<const RS_Line *>(entity)) ++lineCount;
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
      }
      REQUIRE(ellipse);
      CHECK(lineCount == (closed ? 2 : 1));
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(std::abs(4.0 * std::atan(bulge))));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
    };
    checkBulgeVariant(-std::tan(M_PI / 8.0), false, "negative-bulge.dxf");
    checkBulgeVariant(2.0, true, "closed-major-bulge.dxf");

    for (const auto &format : bulgedFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline reflectedBulge = bulged;
      reflectedBulge.extPoint = {0.6, 0.0, -0.8};
      reflectedBulge.vertlist.front()->bulge = std::tan(M_PI / 8.0);
      const auto path = directory.file(std::string("reflected-bulge-") +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, reflectedBulge, format.version);
      else
        f::binaryDxfPolyline(path, reflectedBulge, format.version);
#else
      f::binaryDxfPolyline(path, reflectedBulge, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 2);
      const RS_Ellipse *reflectedEllipse = nullptr;
      const RS_Line *reflectedLine = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *ellipse = dynamic_cast<const RS_Ellipse *>(entity)) {
          reflectedEllipse = ellipse;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *line = dynamic_cast<const RS_Line *>(entity))
          reflectedLine = line;
      }
      REQUIRE(reflectedEllipse);
      REQUIRE(reflectedLine);
      CHECK(reflectedEllipse->isReversed());
      CHECK(reflectedEllipse->getAngleLength() == Catch::Approx(M_PI / 2.0));
      CHECK(std::isfinite(reflectedEllipse->getCenter().x));
      CHECK(std::isfinite(reflectedEllipse->getCenter().y));
      CHECK(std::hypot(reflectedEllipse->getEndpoint().x -
                       reflectedLine->getStartpoint().x,
                       reflectedEllipse->getEndpoint().y -
                       reflectedLine->getStartpoint().y) < 1e-8);
    }

    struct BulgeFormat {
      Lane lane;
      bool dwg;
      DRW::Version version;
      const char *suffix;
    };
    const std::array<BulgeFormat, 5> bulgeFormats{{
        {Lane::Binary14, false, DRW::AC1014, "bulge-r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "bulge-r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "bulge-r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "bulge-r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "bulge-r2018.dwg"}}};
    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg) continue;
#endif
      DRW_LWPolyline fixture = raw;
      fixture.vertlist.front()->bulge = std::tan(M_PI / 8.0);
      const auto path = directory.file(format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg) f::dwgPolylineFile(path, fixture, format.version);
      else f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      auto imported = stagedImport(path, format.lane);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity))
          ellipse = candidate;
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getStartpoint(), RS_Vector{1.8, 2.0}));
      CHECK(samePoint(line->getEndpoint(), RS_Vector{0.2, 2.0}));
    }

    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline fixture = bulged;
      fixture.flags = 1;
      fixture.vertlist.front()->bulge = 2.0;
      const auto path = directory.file(std::string("closed-major-") +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, fixture, format.version);
      else
        f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 3);
      const RS_Ellipse *ellipse = nullptr;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          lines.push_back(candidate);
      }
      REQUIRE(ellipse);
      REQUIRE(lines.size() == 2);
      CHECK(ellipse->getAngleLength() == Catch::Approx(4.0 * std::atan(2.0)));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
      const std::array<std::pair<RS_Vector, RS_Vector>, 2> expectedLines{{
          {{1.8, 2.0}, {0.2, 2.0}},
          {{0.2, 2.0}, {1.8, 0.0}}}};
      for (const auto &expected : expectedLines) {
        CHECK(std::any_of(lines.begin(), lines.end(), [&](const RS_Line *line) {
          return samePoint(line->getStartpoint(), expected.first) &&
                 samePoint(line->getEndpoint(), expected.second);
        }));
      }
    }

    const std::array<std::pair<const char *, double>, 2> closedNegativeBulges{{
        {"negative-minor", -std::tan(M_PI / 8.0)},
        {"negative-major", -2.0}}};
    for (const auto &variant : closedNegativeBulges) {
    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline fixture = bulged;
      fixture.flags = 1;
      const double bulge = variant.second;
      fixture.vertlist.front()->bulge = bulge;
      const auto path = directory.file(std::string("closed-") + variant.first +
                                       "-" +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, fixture, format.version);
      else
        f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 3);
      const RS_Ellipse *ellipse = nullptr;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          lines.push_back(candidate);
      }
      REQUIRE(ellipse);
      REQUIRE(lines.size() == 2);
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(std::abs(4.0 * std::atan(bulge))));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{1.8, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 2.0}));
      const std::array<std::pair<RS_Vector, RS_Vector>, 2> expectedLines{{
          {{1.8, 2.0}, {0.2, 2.0}},
          {{0.2, 2.0}, {1.8, 0.0}}}};
      for (const auto &expected : expectedLines) {
        CHECK(std::any_of(lines.begin(), lines.end(), [&](const RS_Line *line) {
          return samePoint(line->getStartpoint(), expected.first) &&
                 samePoint(line->getEndpoint(), expected.second);
        }));
      }
    }
    }

    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline fixture = bulged;
      fixture.extPoint = {0.6, 0.0, -0.8};
      fixture.flags = 1;
      fixture.vertlist.front()->bulge = 2.0;
      const auto path = directory.file(std::string("closed-reflected-major-") +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, fixture, format.version);
      else
        f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 3);
      const RS_Ellipse *ellipse = nullptr;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          lines.push_back(candidate);
      }
      REQUIRE(ellipse);
      REQUIRE(lines.size() == 2);
      CHECK(ellipse->isReversed());
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(4.0 * std::atan(2.0)));
      CHECK(std::isfinite(ellipse->getCenter().x));
      CHECK(std::isfinite(ellipse->getCenter().y));
      const auto isClosedConnection = [&](const RS_Line *first,
                                          const RS_Line *second) {
        const auto matchesEllipseEnds = [&](const RS_Vector &left,
                                            const RS_Vector &right) {
          return (samePoint(left, ellipse->getStartpoint()) &&
                  samePoint(right, ellipse->getEndpoint())) ||
                 (samePoint(right, ellipse->getStartpoint()) &&
                  samePoint(left, ellipse->getEndpoint()));
        };
        return (samePoint(first->getStartpoint(), second->getStartpoint()) &&
                matchesEllipseEnds(first->getEndpoint(), second->getEndpoint())) ||
               (samePoint(first->getStartpoint(), second->getEndpoint()) &&
                matchesEllipseEnds(first->getEndpoint(), second->getStartpoint())) ||
               (samePoint(first->getEndpoint(), second->getStartpoint()) &&
                matchesEllipseEnds(first->getStartpoint(), second->getEndpoint())) ||
               (samePoint(first->getEndpoint(), second->getEndpoint()) &&
                matchesEllipseEnds(first->getStartpoint(), second->getStartpoint()));
      };
      CHECK(isClosedConnection(lines[0], lines[1]));
    }

    const std::array<std::pair<const char *, double>, 2>
        reflectedClosedNegativeBulges{{
            {"negative-minor", -std::tan(M_PI / 8.0)},
            {"negative-major", -2.0}}};
    for (const auto &variant : reflectedClosedNegativeBulges) {
    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline fixture = bulged;
      fixture.extPoint = {0.6, 0.0, -0.8};
      fixture.flags = 1;
      const double bulge = variant.second;
      fixture.vertlist.front()->bulge = bulge;
      const auto path = directory.file(
          std::string("closed-reflected-") + variant.first + "-" +
          format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, fixture, format.version);
      else
        f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(variant.first << " " << format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 3);
      const RS_Ellipse *ellipse = nullptr;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          lines.push_back(candidate);
      }
      REQUIRE(ellipse);
      REQUIRE(lines.size() == 2);
      CHECK_FALSE(ellipse->isReversed());
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(std::abs(4.0 * std::atan(bulge))));
      CHECK(std::isfinite(ellipse->getCenter().x));
      CHECK(std::isfinite(ellipse->getCenter().y));
      const auto matchesEllipseEnds = [&](const RS_Vector &left,
                                          const RS_Vector &right) {
        return (samePoint(left, ellipse->getStartpoint()) &&
                samePoint(right, ellipse->getEndpoint())) ||
               (samePoint(right, ellipse->getStartpoint()) &&
                samePoint(left, ellipse->getEndpoint()));
      };
      const auto connected = [&](const RS_Line *first, const RS_Line *second) {
        return (samePoint(first->getStartpoint(), second->getStartpoint()) &&
                matchesEllipseEnds(first->getEndpoint(), second->getEndpoint())) ||
               (samePoint(first->getStartpoint(), second->getEndpoint()) &&
                matchesEllipseEnds(first->getEndpoint(), second->getStartpoint())) ||
               (samePoint(first->getEndpoint(), second->getStartpoint()) &&
                matchesEllipseEnds(first->getStartpoint(), second->getEndpoint())) ||
               (samePoint(first->getEndpoint(), second->getEndpoint()) &&
                matchesEllipseEnds(first->getStartpoint(), second->getStartpoint()));
      };
      CHECK(connected(lines[0], lines[1]));
    }
    }

    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_LWPolyline fixture = raw;
      fixture.extPoint = {0.6, 0.0, -0.8};
      fixture.flags = 1;
      fixture.vertlist[0]->bulge = std::tan(M_PI / 8.0);
      fixture.vertlist[1]->bulge = -2.0;
      fixture.extData.push_back(std::make_shared<DRW_Variant>(
          1001, std::string("FixtureSourceData")));
      fixture.extData.push_back(std::make_shared<DRW_Variant>(
          1000, std::string("preserve-this-xdata")));
      const auto path = directory.file(
          std::string("closed-mixed-bulges-") + format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwgPolylineFile(path, fixture, format.version);
      else
        f::binaryDxfPolyline(path, fixture, format.version);
#else
      f::binaryDxfPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 3);

      std::vector<std::pair<RS_Vector, RS_Vector>> fragments;
      std::vector<const RS_Ellipse *> ellipses;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFragmentXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *ellipse = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipses.push_back(ellipse);
          fragments.emplace_back(ellipse->getStartpoint(), ellipse->getEndpoint());
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        } else if (const auto *line = dynamic_cast<const RS_Line *>(entity)) {
          lines.push_back(line);
          fragments.emplace_back(line->getStartpoint(), line->getEndpoint());
        }
      }
      REQUIRE(ellipses.size() == 2);
      REQUIRE(lines.size() == 1);
      REQUIRE(fragments.size() == 3);
      std::array<double, 2> expectedSweeps{
          std::abs(4.0 * std::atan(fixture.vertlist[0]->bulge)),
          std::abs(4.0 * std::atan(fixture.vertlist[1]->bulge))};
      std::array<double, 2> actualSweeps{
          ellipses[0]->getAngleLength(), ellipses[1]->getAngleLength()};
      std::sort(expectedSweeps.begin(), expectedSweeps.end());
      std::sort(actualSweeps.begin(), actualSweeps.end());
      CHECK(actualSweeps[0] == Catch::Approx(expectedSweeps[0]));
      CHECK(actualSweeps[1] == Catch::Approx(expectedSweeps[1]));
      for (const auto *ellipse : ellipses) {
        CHECK(std::isfinite(ellipse->getCenter().x));
        CHECK(std::isfinite(ellipse->getCenter().y));
      }
      CHECK(std::count_if(ellipses.begin(), ellipses.end(),
                          [](const RS_Ellipse *ellipse) {
                            return ellipse->isReversed();
                          }) == 1);

      // A closed source chain must project to a cycle: each fragment endpoint
      // has exactly one matching endpoint on another fragment.
      for (std::size_t i = 0; i < fragments.size(); ++i) {
        for (const auto &endpoint : {fragments[i].first, fragments[i].second}) {
          std::size_t peers = 0;
          for (std::size_t j = 0; j < fragments.size(); ++j) {
            if (i == j) continue;
            peers += samePoint(endpoint, fragments[j].first) ? 1 : 0;
            peers += samePoint(endpoint, fragments[j].second) ? 1 : 0;
          }
          CHECK(peers == 1);
        }
      }
    }

    DRW_LWPolyline rankDeficient = raw;
    rankDeficient.extPoint = {1.0, 0.0, 0.0};
    rankDeficient.vertlist.front()->bulge = std::tan(M_PI / 8.0);
    const auto rankDeficientPath = directory.file("rank-deficient-bulge.dxf");
    f::binaryDxfPolyline(rankDeficientPath, rankDeficient, DRW::AC1032);
    const auto rankDeficientImport =
        stagedImport(rankDeficientPath, Lane::Binary18);
    REQUIRE(rankDeficientImport.status ==
            LC_OffsetImportSession::Status::Complete);
    REQUIRE(rankDeficientImport.graphic);
    CHECK(rankDeficientImport.graphic->begin() ==
          rankDeficientImport.graphic->end());

    DRW_LWPolyline zeroNormalBulge = raw;
    zeroNormalBulge.extPoint = {0.0, 0.0, 0.0};
    zeroNormalBulge.vertlist.front()->bulge = std::tan(M_PI / 8.0);
    const auto zeroNormalBulgePath = directory.file("zero-normal-bulge.dxf");
    f::binaryDxfPolyline(zeroNormalBulgePath, zeroNormalBulge, DRW::AC1032);
    const auto zeroNormalBulgeImport =
        stagedImport(zeroNormalBulgePath, Lane::Binary18);
    REQUIRE(zeroNormalBulgeImport.status ==
            LC_OffsetImportSession::Status::Complete);
    REQUIRE(zeroNormalBulgeImport.graphic);
    CHECK(zeroNormalBulgeImport.graphic->begin() ==
          zeroNormalBulgeImport.graphic->end());

    REQUIRE(sourceDrawing);
    const auto dxf = directory.file("roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(*sourceDrawing, dxf, RS2::FormatDXFRW2018));
    const auto appids = lc::test::dxfRecords(dxf, "APPID");
    CHECK(std::any_of(appids.begin(), appids.end(), [](const auto& record) {
        return record.own(2) == std::vector<std::string>{"LibreCAD_POLYLINE_OCS"};
    }));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, dxf, RS2::FormatDXFRW2018));
    const auto* reopenedPolyline =
        dynamic_cast<const RS_Polyline*>(f::sole(reopened));
    REQUIRE(reopenedPolyline);
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedPolyline));

#ifdef DWGSUPPORT
    const auto dwg = directory.file("roundtrip.dwg");
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(*sourceDrawing, lc::test::toQString(dwg),
                              RS2::FormatDWG2018));
    RS_Graphic reopenedDwg;
    REQUIRE(lc::test::importDrawing(reopenedDwg, dwg, RS2::FormatDWG2018));
    CHECK(reopenedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_POLYLINE_OCS") != nullptr);
    const auto* reopenedDwgPolyline =
        dynamic_cast<const RS_Polyline*>(f::sole(reopenedDwg));
    REQUIRE(reopenedDwgPolyline);
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedDwgPolyline));
#endif
}

TEST_CASE("non-axial legacy 2D POLYLINEs project straight segments safely",
          "[lc-offsetcurve][import-session][typed-source][polyline][ocs][legacy]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-non-axial-legacy-polyline");
    DRW_Polyline raw;
    raw.basePoint = {0.0, 0.0, 3.0};
    raw.extPoint = {0.6, 0.0, 0.8};
    raw.addVertex(DRW_Vertex(0.0, 0.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex(2.0, 0.0, 0.0, 0.0));
    raw.addVertex(DRW_Vertex(2.0, 2.0, 0.0, 0.0));
    raw.extData.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("FixtureSourceData")));
    raw.extData.push_back(std::make_shared<DRW_Variant>(
        1000, std::string("preserve-this-xdata")));

    const auto hasFixtureXData = [](const RS_Entity& entity) {
        const auto& ext = entity.getDrwExtData();
        const auto app = std::find_if(ext.begin(), ext.end(), [](const auto& value) {
            return value && value->code() == 1001 &&
                   value->type() == DRW_Variant::STRING &&
                   std::string{value->c_str()} == "FixtureSourceData";
        });
        return app != ext.end() && std::next(app) != ext.end() &&
               (*std::next(app))->code() == 1000 &&
               (*std::next(app))->type() == DRW_Variant::STRING &&
               std::string{(*std::next(app))->c_str()} == "preserve-this-xdata";
    };

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};

    std::unique_ptr<RS_Graphic> sourceDrawing;
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto input = directory.file(format.suffix);
        DRW_Polyline formatPolyline = raw;
        for (auto& vertex : formatPolyline.vertlist) {
            vertex = std::make_shared<DRW_Vertex>(*vertex);
        }
#ifdef DWGSUPPORT
        if (format.dwg) f::dwg2dPolylineFile(input, formatPolyline, format.version);
        else f::binaryDxf2dPolyline(input, formatPolyline, format.version);
#else
        f::binaryDxf2dPolyline(input, formatPolyline, format.version);
#endif
        auto outcome = stagedImport(input, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        auto* projected = dynamic_cast<RS_Polyline*>(f::sole(*outcome.graphic));
        REQUIRE(projected);
        const auto points = projected->getVertexes();
        REQUIRE(points.size() == 3);
        CHECK(points[0].x == Catch::Approx(1.8));
        CHECK(points[0].y == Catch::Approx(0.0));
        CHECK(points[1].x == Catch::Approx(1.8));
        CHECK(points[1].y == Catch::Approx(2.0));
        CHECK(points[2].x == Catch::Approx(0.2));
        CHECK(points[2].y == Catch::Approx(2.0));
        const auto& ext = projected->getDrwExtData();
        const auto app = std::find_if(ext.begin(), ext.end(), [](const auto& value) {
            return value && value->code() == 1001 &&
                   value->type() == DRW_Variant::STRING &&
                   std::string{value->c_str()} == "LibreCAD_POLYLINE_OCS";
        });
        REQUIRE(app != ext.end());
        const auto normal = std::find_if(
            std::next(app), ext.end(), [](const auto& value) {
                return value && value->code() == 1010 &&
                       value->type() == DRW_Variant::COORD;
            });
        REQUIRE(normal != ext.end());
        REQUIRE((*normal)->coord() != nullptr);
        CHECK((*normal)->coord()->x == Catch::Approx(0.6));
        CHECK((*normal)->coord()->y == Catch::Approx(0.0));
        CHECK((*normal)->coord()->z == Catch::Approx(0.8));
        const auto elevation = std::find_if(
            std::next(normal), ext.end(), [](const auto& value) {
                return value && value->code() == 1040;
            });
        REQUIRE(elevation != ext.end());
        CHECK((*elevation)->content.d == Catch::Approx(3.0));
        CHECK(hasFixtureXData(*projected));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projected));
        if (!format.dwg) sourceDrawing = std::move(outcome.graphic);
    }

    REQUIRE(sourceDrawing);
    const auto *straightSource =
        dynamic_cast<const RS_Polyline *>(f::sole(*sourceDrawing));
    REQUIRE(straightSource);
    const auto straightPoints = straightSource->getVertexes();
    REQUIRE(straightPoints.size() == 3);

    DRW_Polyline bulged = raw;
    for (auto& vertex : bulged.vertlist) {
        vertex = std::make_shared<DRW_Vertex>(*vertex);
    }
    bulged.vertlist.front()->bulge = std::tan(M_PI / 8.0);
    const auto unsupportedArc = directory.file("non-axial-bulge.dxf");
    f::binaryDxf2dPolyline(unsupportedArc, bulged, DRW::AC1032);
    const auto unsupportedOutcome = stagedImport(unsupportedArc, Lane::Binary18);
    REQUIRE(unsupportedOutcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(unsupportedOutcome.graphic);
    REQUIRE(std::distance(unsupportedOutcome.graphic->begin(),
                          unsupportedOutcome.graphic->end()) == 2);
    const RS_Ellipse *projectedArc = nullptr;
    const RS_Line *projectedLine = nullptr;
    for (const RS_Entity *entity : *unsupportedOutcome.graphic) {
      if (const auto *ellipse = dynamic_cast<const RS_Ellipse *>(entity))
        projectedArc = ellipse;
      if (const auto *line = dynamic_cast<const RS_Line *>(entity))
        projectedLine = line;
    }
    REQUIRE(projectedArc);
    REQUIRE(projectedLine);
    CHECK(std::isfinite(projectedArc->getCenter().x));
    CHECK(std::isfinite(projectedArc->getCenter().y));
    CHECK(projectedArc->getMajorRadius() == Catch::Approx(std::sqrt(2.0)));
    CHECK(projectedArc->getRatio() == Catch::Approx(0.8));
    const auto samePoint = [](const RS_Vector &lhs, const RS_Vector &rhs) {
      return std::hypot(lhs.x - rhs.x, lhs.y - rhs.y) < 1e-8;
    };
    CHECK(samePoint(projectedArc->getStartpoint(), straightPoints[0]));
    CHECK(samePoint(projectedArc->getEndpoint(), straightPoints[1]));
    CHECK(samePoint(projectedLine->getStartpoint(), straightPoints[1]));
    CHECK(samePoint(projectedLine->getEndpoint(), straightPoints[2]));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projectedArc));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*projectedLine));
    CHECK(hasFixtureXData(*projectedArc));
    CHECK(hasFixtureXData(*projectedLine));

    const auto hasProjectionApp = [](const RS_Entity &entity,
                                     const std::string &appName) {
      const auto &ext = entity.getDrwExtData();
      return std::any_of(ext.begin(), ext.end(), [&appName](const auto &value) {
        return value && value->code() == 1001 &&
               value->type() == DRW_Variant::STRING &&
               std::string{value->c_str()} == appName;
      });
    };
    const auto checkBulgedOcsFormat = [&](double bulge, const char *variant) {
    for (const auto &format : formats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_Polyline fixture = bulged;
      for (auto &vertex : fixture.vertlist)
        vertex = std::make_shared<DRW_Vertex>(*vertex);
      fixture.vertlist.front()->bulge = bulge;
      const auto path = directory.file(std::string("bulged-") + format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwg2dPolylineFile(path, fixture, format.version);
      else
        f::binaryDxf2dPolyline(path, fixture, format.version);
#else
      f::binaryDxf2dPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(variant << " " << format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFixtureXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(std::abs(4.0 * std::atan(bulge))));
      CHECK(std::isfinite(ellipse->getMajorRadius()));
      CHECK(ellipse->getMajorRadius() > 0.0);
      CHECK(ellipse->getRatio() == Catch::Approx(0.8));
      CHECK(samePoint(ellipse->getStartpoint(), straightPoints[0]));
      CHECK(samePoint(ellipse->getEndpoint(), straightPoints[1]));
      CHECK(samePoint(line->getStartpoint(), straightPoints[1]));
      CHECK(samePoint(line->getEndpoint(), straightPoints[2]));
    }
    };
    checkBulgedOcsFormat(std::tan(M_PI / 8.0), "positive-minor");
    checkBulgedOcsFormat(-std::tan(M_PI / 8.0), "negative-minor");
    checkBulgedOcsFormat(2.0, "positive-major");

    DRW_Polyline closedBulged;
    closedBulged.basePoint = raw.basePoint;
    closedBulged.extPoint = raw.extPoint;
    closedBulged.flags = 1;
    closedBulged.addVertex(DRW_Vertex(0.0, 0.0, 0.0, 0.0));
    closedBulged.addVertex(DRW_Vertex(2.0, 0.0, 0.0, 0.0));
    closedBulged.addVertex(DRW_Vertex(2.0, 2.0, 0.0, 0.0));
    closedBulged.addVertex(
        DRW_Vertex(0.0, 2.0, 0.0, std::tan(M_PI / 16.0)));
    closedBulged.extData.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("FixtureSourceData")));
    closedBulged.extData.push_back(std::make_shared<DRW_Variant>(
        1000, std::string("preserve-this-xdata")));
    for (const auto &format : formats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_Polyline fixture = closedBulged;
      for (auto &vertex : fixture.vertlist)
        vertex = std::make_shared<DRW_Vertex>(*vertex);
      const auto path = directory.file(std::string("closed-bulged-") +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwg2dPolylineFile(path, fixture, format.version);
      else
        f::binaryDxf2dPolyline(path, fixture, format.version);
#else
      f::binaryDxf2dPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 4);
      const RS_Ellipse *ellipse = nullptr;
      std::vector<const RS_Line *> lines;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFixtureXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          lines.push_back(candidate);
      }
      REQUIRE(ellipse);
      REQUIRE(lines.size() == 3);
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(M_PI / 4.0));
      CHECK(samePoint(ellipse->getStartpoint(), RS_Vector{0.2, 0.0}));
      CHECK(samePoint(ellipse->getEndpoint(), RS_Vector{1.8, 0.0}));
      const std::array<std::pair<RS_Vector, RS_Vector>, 3> expectedLines{{
          {{1.8, 0.0}, {1.8, 2.0}},
          {{1.8, 2.0}, {0.2, 2.0}},
          {{0.2, 2.0}, {0.2, 0.0}}}};
      for (const auto &expected : expectedLines) {
        CHECK(std::any_of(lines.begin(), lines.end(), [&](const RS_Line *line) {
          return samePoint(line->getStartpoint(), expected.first) &&
                 samePoint(line->getEndpoint(), expected.second);
        }));
      }
    }

    for (const auto &format : formats) {
#ifndef DWGSUPPORT
      if (format.dwg)
        continue;
#endif
      DRW_Polyline fixture = bulged;
      fixture.extPoint = {0.6, 0.0, -0.8};
      for (auto &vertex : fixture.vertlist)
        vertex = std::make_shared<DRW_Vertex>(*vertex);
      const auto path = directory.file(std::string("reflected-bulged-") +
                                       format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg)
        f::dwg2dPolylineFile(path, fixture, format.version);
      else
        f::binaryDxf2dPolyline(path, fixture, format.version);
#else
      f::binaryDxf2dPolyline(path, fixture, format.version);
#endif
      const auto imported = stagedImport(path, format.lane);
      INFO(format.suffix);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        CHECK(hasFixtureXData(*entity));
        CHECK(hasProjectionApp(*entity, "LibreCAD_POLYLINE_OCS"));
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity)) {
          ellipse = candidate;
          CHECK(hasProjectionApp(*entity, "LibreCAD_CONIC_OCS"));
        }
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(ellipse->isReversed());
      CHECK(ellipse->getAngleLength() == Catch::Approx(M_PI / 2.0));
      CHECK(std::isfinite(ellipse->getCenter().x));
      CHECK(std::isfinite(ellipse->getCenter().y));
      CHECK(std::hypot(ellipse->getEndpoint().x - line->getStartpoint().x,
                       ellipse->getEndpoint().y - line->getStartpoint().y) <
            1e-8);
    }

    const auto projectedDxf = directory.file("bulged-roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(*unsupportedOutcome.graphic, projectedDxf,
                                    RS2::FormatDXFRW2018));
    const auto projectedAppIds = lc::test::dxfRecords(projectedDxf, "APPID");
    CHECK(std::any_of(projectedAppIds.begin(), projectedAppIds.end(),
                      [](const auto &record) {
      const auto names = record.own(2);
      return names.size() == 1 && names.front() == "LibreCAD_POLYLINE_OCS";
    }));
    RS_Graphic reopenedBulged;
    REQUIRE(lc::test::importDrawing(reopenedBulged, projectedDxf,
                                    RS2::FormatDXFRW2018));
    REQUIRE(std::distance(reopenedBulged.begin(), reopenedBulged.end()) == 2);
    for (const RS_Entity *entity : reopenedBulged)
      CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
    for (const RS_Entity *entity : reopenedBulged)
      CHECK(hasFixtureXData(*entity));
#ifdef DWGSUPPORT
    const auto projectedDwg = directory.file("bulged-roundtrip.dwg");
    RS_FilterDXFRW projectedWriter;
    REQUIRE(projectedWriter.fileExport(*unsupportedOutcome.graphic,
                                       lc::test::toQString(projectedDwg),
                                       RS2::FormatDWG2018));
    RS_Graphic reopenedBulgedDwg;
    REQUIRE(lc::test::importDrawing(reopenedBulgedDwg, projectedDwg,
                                    RS2::FormatDWG2018));
    REQUIRE(std::distance(reopenedBulgedDwg.begin(),
                          reopenedBulgedDwg.end()) == 2);
    for (const RS_Entity *entity : reopenedBulgedDwg)
      CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
    for (const RS_Entity *entity : reopenedBulgedDwg)
      CHECK(hasFixtureXData(*entity));
    CHECK(reopenedBulgedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_POLYLINE_OCS") != nullptr);
#endif

    const auto checkBulgeVariant = [&](double bulge, bool closed,
                                       const char *name) {
      DRW_Polyline variant = raw;
      for (auto &vertex : variant.vertlist)
        vertex = std::make_shared<DRW_Vertex>(*vertex);
      variant.flags = closed ? 1 : 0;
      variant.vertlist.front()->bulge = bulge;
      const auto path = directory.file(name);
      f::binaryDxf2dPolyline(path, variant, DRW::AC1032);
      auto imported = stagedImport(path, Lane::Binary18);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == (closed ? 3 : 2));
      const RS_Ellipse *ellipse = nullptr;
      std::size_t lineCount = 0;
      for (const RS_Entity *entity : *imported.graphic) {
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity))
          ellipse = candidate;
        if (dynamic_cast<const RS_Line *>(entity)) ++lineCount;
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
      }
      REQUIRE(ellipse);
      CHECK(lineCount == (closed ? 2 : 1));
      CHECK(ellipse->getAngleLength() ==
            Catch::Approx(std::abs(4.0 * std::atan(bulge))));
      CHECK(samePoint(ellipse->getStartpoint(), straightPoints[0]));
      CHECK(samePoint(ellipse->getEndpoint(), straightPoints[1]));
    };
    checkBulgeVariant(-std::tan(M_PI / 8.0), false, "negative-bulge.dxf");
    checkBulgeVariant(2.0, true, "closed-major-bulge.dxf");

    struct BulgeFormat {
      Lane lane;
      bool dwg;
      DRW::Version version;
      const char *suffix;
    };
    const std::array<BulgeFormat, 5> bulgeFormats{{
        {Lane::Binary14, false, DRW::AC1014, "bulge-r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "bulge-r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "bulge-r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "bulge-r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "bulge-r2018.dwg"}}};
    for (const auto &format : bulgeFormats) {
#ifndef DWGSUPPORT
      if (format.dwg) continue;
#endif
      DRW_Polyline fixture = raw;
      for (auto &vertex : fixture.vertlist)
        vertex = std::make_shared<DRW_Vertex>(*vertex);
      fixture.vertlist.front()->bulge = std::tan(M_PI / 8.0);
      fixture.extData.clear();
      const auto path = directory.file(format.suffix);
#ifdef DWGSUPPORT
      if (format.dwg) f::dwg2dPolylineFile(path, fixture, format.version);
      else f::binaryDxf2dPolyline(path, fixture, format.version);
#else
      f::binaryDxf2dPolyline(path, fixture, format.version);
#endif
      auto imported = stagedImport(path, format.lane);
      REQUIRE(imported.status == LC_OffsetImportSession::Status::Complete);
      REQUIRE(imported.graphic);
      REQUIRE(std::distance(imported.graphic->begin(),
                            imported.graphic->end()) == 2);
      const RS_Ellipse *ellipse = nullptr;
      const RS_Line *line = nullptr;
      for (const RS_Entity *entity : *imported.graphic) {
        if (const auto *candidate = dynamic_cast<const RS_Ellipse *>(entity))
          ellipse = candidate;
        if (const auto *candidate = dynamic_cast<const RS_Line *>(entity))
          line = candidate;
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*entity));
      }
      REQUIRE(ellipse);
      REQUIRE(line);
      CHECK(samePoint(ellipse->getStartpoint(), straightPoints[0]));
      CHECK(samePoint(ellipse->getEndpoint(), straightPoints[1]));
      CHECK(samePoint(line->getStartpoint(), straightPoints[1]));
      CHECK(samePoint(line->getEndpoint(), straightPoints[2]));
    }

    DRW_Polyline rankDeficientBulge = raw;
    for (auto &vertex : rankDeficientBulge.vertlist)
      vertex = std::make_shared<DRW_Vertex>(*vertex);
    rankDeficientBulge.extPoint = {1.0, 0.0, 0.0};
    rankDeficientBulge.vertlist.front()->bulge = std::tan(M_PI / 8.0);
    const auto rankDeficientBulgePath =
        directory.file("rank-deficient-bulge.dxf");
    f::binaryDxf2dPolyline(rankDeficientBulgePath, rankDeficientBulge,
                           DRW::AC1032);
    const auto rankDeficientBulgeImport =
        stagedImport(rankDeficientBulgePath, Lane::Binary18);
    REQUIRE(rankDeficientBulgeImport.status ==
            LC_OffsetImportSession::Status::Complete);
    REQUIRE(rankDeficientBulgeImport.graphic);
    CHECK(rankDeficientBulgeImport.graphic->begin() ==
          rankDeficientBulgeImport.graphic->end());

    DRW_Polyline zeroNormal = raw;
    zeroNormal.extPoint = {0.0, 0.0, 0.0};
    const auto zeroNormalFile = directory.file("zero-normal.dxf");
    f::binaryDxf2dPolyline(zeroNormalFile, zeroNormal, DRW::AC1032);
    const auto zeroNormalOutcome = stagedImport(zeroNormalFile, Lane::Binary18);
    REQUIRE(zeroNormalOutcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(zeroNormalOutcome.graphic);
    CHECK(std::none_of(
        zeroNormalOutcome.graphic->begin(), zeroNormalOutcome.graphic->end(),
        [](const RS_Entity* entity) {
            return dynamic_cast<const RS_Polyline*>(entity) != nullptr;
        }));

    REQUIRE(sourceDrawing);
    const auto dxf = directory.file("roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(*sourceDrawing, dxf, RS2::FormatDXFRW2018));
    const auto appids = lc::test::dxfRecords(dxf, "APPID");
    CHECK(std::any_of(appids.begin(), appids.end(), [](const auto& record) {
        return record.own(2) == std::vector<std::string>{"LibreCAD_POLYLINE_OCS"};
    }));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, dxf, RS2::FormatDXFRW2018));
    const auto* reopenedPolyline = dynamic_cast<const RS_Polyline*>(f::sole(reopened));
    REQUIRE(reopenedPolyline);
    CHECK(hasFixtureXData(*reopenedPolyline));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedPolyline));

#ifdef DWGSUPPORT
    const auto dwg = directory.file("roundtrip.dwg");
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(*sourceDrawing, lc::test::toQString(dwg),
                              RS2::FormatDWG2018));
    RS_Graphic reopenedDwg;
    REQUIRE(lc::test::importDrawing(reopenedDwg, dwg, RS2::FormatDWG2018));
    CHECK(reopenedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
              "LibreCAD_POLYLINE_OCS") != nullptr);
    const auto* reopenedDwgPolyline =
        dynamic_cast<const RS_Polyline*>(f::sole(reopenedDwg));
    REQUIRE(reopenedDwgPolyline);
    CHECK(hasFixtureXData(*reopenedDwgPolyline));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedDwgPolyline));
#endif
}

TEST_CASE("non-axial CIRCLE ARC and ELLIPSE import as marked XY conics",
          "[lc-offsetcurve][import-session][typed-source][conic][ocs]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-non-axial-conic-projection");
    const DRW_Coord normal{0.6, 0.0, 0.8};
    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 5> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary2000, false, DRW::AC1015, "r2000.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}}};
    const std::array<f::ConicKind, 3> kinds{
        f::ConicKind::Circle, f::ConicKind::Arc, f::ConicKind::Ellipse};

    for (const auto kind : kinds) {
        std::unique_ptr<RS_Graphic> roundTripSource;
        for (const auto& format : formats) {
#ifndef DWGSUPPORT
            if (format.dwg) continue;
#endif
            const auto input = directory.file(
                std::string(format.suffix) + "-" + std::to_string(static_cast<int>(kind)));
#ifdef DWGSUPPORT
            if (format.dwg) f::dwgConicFile(input, kind, normal, format.version);
            else f::binaryDxfConic(input, kind, normal, format.version);
#else
            f::binaryDxfConic(input, kind, normal, format.version);
#endif
            auto outcome = stagedImport(input, format.lane);
            REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
            REQUIRE(outcome.graphic);
            auto* ellipse = dynamic_cast<RS_Ellipse*>(f::sole(*outcome.graphic));
            REQUIRE(ellipse);
            CHECK_FALSE(LC_OffsetSourceGeometry::capture(*ellipse));
            const auto& data = ellipse->getData();
            const auto& ext = ellipse->getDrwExtData();
            const auto marker = std::find_if(ext.begin(), ext.end(), [](const auto& value) {
                return value && value->code() == 1001 &&
                       value->type() == DRW_Variant::STRING &&
                       std::string{value->c_str()} == "LibreCAD_CONIC_OCS";
            });
            REQUIRE(marker != ext.end());
            const auto markerKind = std::find_if(std::next(marker), ext.end(), [](const auto& value) {
                return value && value->code() == 1070;
            });
            REQUIRE(markerKind != ext.end());
            CHECK((*markerKind)->i_val() == static_cast<int>(kind));
            const auto markerNormal = std::find_if(std::next(markerKind), ext.end(), [](const auto& value) {
                return value && value->code() == 1010 &&
                       value->type() == DRW_Variant::COORD;
            });
            REQUIRE(markerNormal != ext.end());
            REQUIRE((*markerNormal)->coord() != nullptr);
            CHECK((*markerNormal)->coord()->x == Catch::Approx(normal.x));
            CHECK((*markerNormal)->coord()->y == Catch::Approx(normal.y));
            CHECK((*markerNormal)->coord()->z == Catch::Approx(normal.z));
            CHECK(data.center.x == Catch::Approx(0.2).margin(1e-10));
            CHECK(data.center.y == Catch::Approx(1.0).margin(1e-10));
            CHECK(data.majorP.x == Catch::Approx(0.0).margin(1e-10));
            CHECK(data.majorP.y == Catch::Approx(5.0).margin(1e-10));
            const double expectedRatio = kind == f::ConicKind::Ellipse ? 0.4 : 0.8;
            CHECK(data.ratio == Catch::Approx(expectedRatio).margin(1e-10));
            if (kind != f::ConicKind::Circle) {
                CHECK(ellipse->isEllipticArc());
                CHECK(ellipse->getStartpoint().x == Catch::Approx(0.2).margin(1e-9));
                CHECK(ellipse->getStartpoint().y == Catch::Approx(6.0).margin(1e-9));
                const double expectedEndX = kind == f::ConicKind::Arc ? -3.8 : -1.8;
                CHECK(ellipse->getEndpoint().x == Catch::Approx(expectedEndX).margin(1e-9));
                CHECK(ellipse->getEndpoint().y == Catch::Approx(1.0).margin(1e-9));
            }
            if (!format.dwg) roundTripSource = std::move(outcome.graphic);
        }

        REQUIRE(roundTripSource);
        const auto dxf = directory.file("roundtrip-" +
            std::to_string(static_cast<int>(kind)) + ".dxf");
        REQUIRE(lc::test::exportDrawing(*roundTripSource, dxf, RS2::FormatDXFRW2018));
        const auto appids = lc::test::dxfRecords(dxf, "APPID");
        CHECK(std::any_of(appids.begin(), appids.end(), [](const auto& record) {
            return record.own(2) == std::vector<std::string>{"LibreCAD_CONIC_OCS"};
        }));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, dxf, RS2::FormatDXFRW2018));
        auto* reopenedEllipse = dynamic_cast<RS_Ellipse*>(f::sole(reopened));
        REQUIRE(reopenedEllipse);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedEllipse));
#ifdef DWGSUPPORT
        const auto dwg = directory.file("roundtrip-" +
            std::to_string(static_cast<int>(kind)) + ".dwg");
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(*roundTripSource, lc::test::toQString(dwg),
                                  RS2::FormatDWG2018));
        RS_Graphic reopenedDwg;
        REQUIRE(lc::test::importDrawing(reopenedDwg, dwg, RS2::FormatDWG2018));
        CHECK(reopenedDwg.dwgAdvancedMetadata().findAppIdTableEntryByName(
                  "LibreCAD_CONIC_OCS") != nullptr);
        auto* reopenedDwgEllipse = dynamic_cast<RS_Ellipse*>(f::sole(reopenedDwg));
        REQUIRE(reopenedDwgEllipse);
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reopenedDwgEllipse));
#endif
    }

    const auto reflectedArc = directory.file("reflected-normal-arc.dxf");
    f::binaryDxfConic(reflectedArc, f::ConicKind::Arc,
                      DRW_Coord{0.6, 0.0, -0.8}, DRW::AC1032);
    const auto reflectedOutcome = stagedImport(reflectedArc, Lane::Binary18);
    REQUIRE(reflectedOutcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(reflectedOutcome.graphic);
    const auto* reflected = dynamic_cast<const RS_Ellipse*>(f::sole(*reflectedOutcome.graphic));
    REQUIRE(reflected);
    CHECK(reflected->isReversed());
    CHECK(reflected->getStartpoint().x == Catch::Approx(3.4).margin(1e-9));
    CHECK(reflected->getStartpoint().y == Catch::Approx(6.0).margin(1e-9));
    CHECK(reflected->getEndpoint().x == Catch::Approx(7.4).margin(1e-9));
    CHECK(reflected->getEndpoint().y == Catch::Approx(1.0).margin(1e-9));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*reflected));

    const auto degenerate = directory.file("degenerate-xy-circle.dxf");
    f::binaryDxfConic(degenerate, f::ConicKind::Circle,
                      DRW_Coord{1.0, 0.0, 0.0}, DRW::AC1032);
    const auto degenerateOutcome = stagedImport(degenerate, Lane::Binary18);
    REQUIRE(degenerateOutcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(degenerateOutcome.graphic);
    CHECK(std::none_of(degenerateOutcome.graphic->begin(),
                       degenerateOutcome.graphic->end(), [](const RS_Entity* entity) {
        return dynamic_cast<const RS_Ellipse*>(entity) != nullptr;
    }));
}

TEST_CASE("closed legacy 2D POLYLINE import preserves its closing bulge",
          "[lc-offsetcurve][import-session][typed-source][polyline][legacy][closed]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-closed-legacy-polyline-import");
    const double closingBulge = std::tan(M_PI / 16.0);
    DRW_Polyline raw;
    raw.flags = 1;
    raw.addVertex(DRW_Vertex(0, 0, 0, 0));
    raw.addVertex(DRW_Vertex(2, 0, 0, 0));
    raw.addVertex(DRW_Vertex(2, 2, 0, 0));
    raw.addVertex(DRW_Vertex(0, 2, 0, closingBulge));

    RS_Polyline expected;
    expected.addVertex({0, 0});
    expected.addVertex({2, 0});
    expected.addVertex({2, 2});
    expected.addVertex({0, 2}, closingBulge);
    expected.setClosed(true, closingBulge);
    const auto expectedSource = LC_OffsetSourceGeometry::capture(expected);
    REQUIRE(expectedSource);
    const auto& expectedData = std::get<LC_OffsetPolylineData>(expectedSource->value);

    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 4> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Eed2000, true, DRW::AC1015, "r2000.dwg"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const auto& format : formats) {
#ifndef DWGSUPPORT
        if (format.dwg) continue;
#endif
        const auto path = directory.file(std::string("closed-legacy-polyline-") + format.suffix);
#ifdef DWGSUPPORT
        if (format.dwg) f::dwg2dPolylineFile(path, raw, format.version);
        else f::binaryDxf2dPolyline(path, raw, format.version);
#else
        f::binaryDxf2dPolyline(path, raw, format.version);
#endif

        auto outcome = stagedImport(path, format.lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        std::vector<const RS_Polyline*> polylines;
        for (const RS_Entity* entity : *outcome.graphic) {
            if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                polylines.push_back(polyline);
        }
        REQUIRE(polylines.size() == 1);
        const auto actualSource = LC_OffsetSourceGeometry::capture(*polylines.front());
        REQUIRE(actualSource);
        const auto& actualData = std::get<LC_OffsetPolylineData>(actualSource->value);
        CHECK(actualData.closed);
        REQUIRE(actualData.segments.size() == expectedData.segments.size());
        CHECK(actualData.startpoint.distanceTo(expectedData.startpoint) < 1.0e-12);
        REQUIRE(std::holds_alternative<RS_ArcData>(actualData.segments.back()));
        const auto& actualClosingArc = std::get<RS_ArcData>(actualData.segments.back());
        const auto& expectedClosingArc = std::get<RS_ArcData>(expectedData.segments.back());
        CHECK(actualClosingArc.center.distanceTo(expectedClosingArc.center) < 1.0e-12);
        CHECK(actualClosingArc.radius == Catch::Approx(expectedClosingArc.radius).margin(1.0e-12));
        CHECK(actualClosingArc.reversed == expectedClosingArc.reversed);
        CHECK(LC_OffsetSourceGeometry{actualData}.isWellFormed());
    }
}

TEST_CASE("polyline bulge conversion follows the minimum valid arc sweep",
          "[lc-offsetcurve][import-session][typed-source][polyline][bulge][boundary]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-polyline-bulge-sweep-boundary");
    struct Format { Lane lane; bool dwg; DRW::Version version; const char* suffix; };
    const std::array<Format, 3> formats{{
        {Lane::Binary14, false, DRW::AC1014, "r14.dxf"},
        {Lane::Binary18, false, DRW::AC1032, "r2018.dxf"},
        {Lane::Eed18, true, DRW::AC1032, "r2018.dwg"}
    }};
    for (const double sweepFactor : {0.5, 2.0}) {
        for (const double sign : {-1.0, 1.0}) {
            const double sweep = RS_TOLERANCE_ANGLE * sweepFactor;
            const double bulge = sign * std::tan(sweep / 4.0);
            for (const auto& format : formats) {
#ifndef DWGSUPPORT
                if (format.dwg) continue;
#endif
                DRW_LWPolyline raw;
                raw.vertexnum = 3;
                raw.addVertex(DRW_Vertex2D(0, 0, bulge));
                raw.addVertex(DRW_Vertex2D(2, 0, 0));
                raw.addVertex(DRW_Vertex2D(4, 1, 0));
                const auto path = directory.file(std::string("sweep-") +
                    std::to_string(sweepFactor) + (sign < 0 ? "-" : "+") + format.suffix);
#ifdef DWGSUPPORT
                if (format.dwg) f::dwgPolylineFile(path, raw, format.version);
                else f::binaryDxfPolyline(path, raw, format.version);
#else
                f::binaryDxfPolyline(path, raw, format.version);
#endif

                auto outcome = stagedImport(path, format.lane);
                REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
                REQUIRE(outcome.graphic);
                std::vector<const RS_Polyline*> polylines;
                for (const RS_Entity* entity : *outcome.graphic) {
                    if (const auto* polyline = dynamic_cast<const RS_Polyline*>(entity))
                        polylines.push_back(polyline);
                }
                REQUIRE(polylines.size() == 1);
                REQUIRE(polylines.front()->size() == 2);
                const bool expectArc = sweepFactor > 1.0;
                CHECK((polylines.front()->entityAt(0)->rtti() == RS2::EntityArc) == expectArc);
                const auto source = LC_OffsetSourceGeometry::capture(*polylines.front());
                CAPTURE(sweepFactor, sign, format.suffix);
                CHECK(source.has_value());
            }
        }
    }
}

TEST_CASE("closed bulged LWPOLYLINE import preserves its closing arc in DXF and DWG",
          "[lc-offsetcurve][import-session][typed-source][polyline][bulge]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-closed-bulged-polyline-import");
    const double bulge = std::tan(M_PI / 16.0);
    DRW_LWPolyline raw;
    raw.flags = 1;
    raw.vertexnum = 4;
    raw.addVertex(DRW_Vertex2D(0, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 0, 0));
    raw.addVertex(DRW_Vertex2D(2, 2, 0));
    raw.addVertex(DRW_Vertex2D(0, 2, bulge));

    RS_Polyline expected;
    expected.addVertex({0, 0});
    expected.addVertex({2, 0});
    expected.addVertex({2, 2});
    expected.addVertex({0, 2}, bulge);
    expected.setClosed(true, bulge);
    const auto expectedSource = LC_OffsetSourceGeometry::capture(expected);
    REQUIRE(expectedSource);
    const auto& expectedData = std::get<LC_OffsetPolylineData>(expectedSource->value);
    REQUIRE(expectedData.closed);
    REQUIRE(expectedData.segments.size() == 4);
    REQUIRE(std::holds_alternative<RS_ArcData>(expectedData.segments.back()));

    for (const auto& [lane, dwg] : std::array<std::pair<Lane, bool>, 2>{{
             {Lane::Binary18, false}, {Lane::Eed18, true}}}) {
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto path = directory.file(dwg ? "closed.dwg" : "closed.dxf");
#ifdef DWGSUPPORT
        if (dwg) f::dwgPolylineFile(path, raw, DRW::AC1032);
        else f::binaryDxfPolyline(path, raw, DRW::AC1032);
#else
        f::binaryDxfPolyline(path, raw, DRW::AC1032);
#endif
        const auto outcome = stagedImport(path, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const auto* imported = dynamic_cast<const RS_Polyline*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        const auto actualSource = LC_OffsetSourceGeometry::capture(*imported);
        REQUIRE(actualSource);
        const auto& actualData = std::get<LC_OffsetPolylineData>(actualSource->value);
        REQUIRE(actualData.closed);
        REQUIRE(actualData.segments.size() == expectedData.segments.size());
        for (std::size_t i = 0; i + 1 < actualData.segments.size(); ++i)
            CHECK(std::holds_alternative<RS_LineData>(actualData.segments[i]));
        REQUIRE(std::holds_alternative<RS_ArcData>(actualData.segments.back()));
        const auto& expectedArc = std::get<RS_ArcData>(expectedData.segments.back());
        const auto& actualArc = std::get<RS_ArcData>(actualData.segments.back());
        CHECK(actualArc.center.x == Catch::Approx(expectedArc.center.x));
        CHECK(actualArc.center.y == Catch::Approx(expectedArc.center.y));
        CHECK(actualArc.radius == Catch::Approx(expectedArc.radius));
        CHECK(actualArc.angle1 == Catch::Approx(expectedArc.angle1));
        CHECK(actualArc.angle2 == Catch::Approx(expectedArc.angle2));
        CHECK(actualArc.reversed == expectedArc.reversed);
    }
}

TEST_CASE("reflected OCS bulge import mirrors coordinates and reverses arc orientation",
          "[lc-offsetcurve][import-session][typed-source][polyline][bulge][ocs]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-reflected-bulged-polyline-import");
    const double bulge = std::tan(M_PI / 16.0);
    DRW_LWPolyline raw;
    raw.vertexnum = 4;
    raw.extPoint.z = -1.0;
    raw.addVertex(DRW_Vertex2D(0, 0, bulge));
    raw.addVertex(DRW_Vertex2D(2, 0, -bulge));
    raw.addVertex(DRW_Vertex2D(4, 0, 0));
    raw.addVertex(DRW_Vertex2D(6, 0, 0));

    RS_Polyline expected;
    expected.addVertex({0, 0}, -bulge);
    expected.addVertex({-2, 0}, bulge);
    expected.addVertex({-4, 0});
    expected.addVertex({-6, 0});
    const auto expectedSource = LC_OffsetSourceGeometry::capture(expected);
    REQUIRE(expectedSource);
    const auto& expectedData = std::get<LC_OffsetPolylineData>(expectedSource->value);

    for (const auto& [lane, dwg] : std::array<std::pair<Lane, bool>, 2>{{
             {Lane::Binary18, false}, {Lane::Eed18, true}}}) {
#ifndef DWGSUPPORT
        if (dwg) continue;
#endif
        const auto path = directory.file(dwg ? "reflected.dwg" : "reflected.dxf");
#ifdef DWGSUPPORT
        if (dwg) f::dwgPolylineFile(path, raw, DRW::AC1032);
        else f::binaryDxfPolyline(path, raw, DRW::AC1032);
#else
        f::binaryDxfPolyline(path, raw, DRW::AC1032);
#endif
        const auto outcome = stagedImport(path, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic);
        const auto* imported = dynamic_cast<const RS_Polyline*>(f::sole(*outcome.graphic));
        REQUIRE(imported);
        const auto actualSource = LC_OffsetSourceGeometry::capture(*imported);
        REQUIRE(actualSource);
        const auto& actualData = std::get<LC_OffsetPolylineData>(actualSource->value);
        REQUIRE(actualData.segments.size() == expectedData.segments.size());
        CHECK(actualData.startpoint.x == Catch::Approx(expectedData.startpoint.x));
        CHECK(actualData.endpoint.x == Catch::Approx(expectedData.endpoint.x));
        for (std::size_t i = 0; i < expectedData.segments.size(); ++i) {
            CAPTURE(dwg, i);
            REQUIRE(actualData.segments[i].index() == expectedData.segments[i].index());
            if (const auto* expectedArc = std::get_if<RS_ArcData>(&expectedData.segments[i])) {
                const auto& actualArc = std::get<RS_ArcData>(actualData.segments[i]);
                CHECK(actualArc.center.x == Catch::Approx(expectedArc->center.x));
                CHECK(actualArc.center.y == Catch::Approx(expectedArc->center.y));
                CHECK(actualArc.radius == Catch::Approx(expectedArc->radius));
                CHECK(actualArc.angle1 == Catch::Approx(expectedArc->angle1));
                CHECK(actualArc.angle2 == Catch::Approx(expectedArc->angle2));
                CHECK(actualArc.reversed == expectedArc->reversed);
            }
        }
    }
}
