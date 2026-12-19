/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Polyline sources: convex routing, erosion, mixed bulges and source validation.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("worker routes only matching simple convex linear erosion through region boundaries",
          "[lc-offsetcurve][worker-kernel][tolerance][polyline][region-boundary]") {
    const LC_OffsetPolylineData square{
        {0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {4, 0}}, RS_LineData{{4, 0}, {4, 4}},
         RS_LineData{{4, 4}, {0, 4}}, RS_LineData{{0, 4}, {0, 0}}}};
    const LC_OffsetSourceDefinition inward{
        LC_OffsetSourceGeometry{square}, 0.25, 1e-4, false};
    auto matchingEntity = inward.source.makeEntity();
    REQUIRE(matchingEntity);
    const auto inwardOptions = LC_OffsetWorkerTolerance::directOptions(inward, *matchingEntity);
    REQUIRE(inwardOptions);
    CHECK(inwardOptions->mode == LC_CurveOffsetMode::RegionBoundary);

    auto outward = inward;
    outward.signedDistance = -0.25;
    const auto outwardOptions = LC_OffsetWorkerTolerance::directOptions(outward, *matchingEntity);
    REQUIRE(outwardOptions);
    CHECK(outwardOptions->mode == LC_CurveOffsetMode::Direct);

    const LC_OffsetPolylineData clockwiseSquare{
        {0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {0, 4}}, RS_LineData{{0, 4}, {4, 4}},
         RS_LineData{{4, 4}, {4, 0}}, RS_LineData{{4, 0}, {0, 0}}}};
    LC_OffsetSourceDefinition clockwise{
        LC_OffsetSourceGeometry{clockwiseSquare}, -0.25, 1e-4, false};
    auto clockwiseEntity = clockwise.source.makeEntity();
    REQUIRE(clockwiseEntity);
    const auto clockwiseInward = LC_OffsetWorkerTolerance::directOptions(clockwise, *clockwiseEntity);
    REQUIRE(clockwiseInward);
    CHECK(clockwiseInward->mode == LC_CurveOffsetMode::RegionBoundary);
    clockwise.signedDistance = 0.25;
    const auto clockwiseOutward = LC_OffsetWorkerTolerance::directOptions(clockwise, *clockwiseEntity);
    REQUIRE(clockwiseOutward);
    CHECK(clockwiseOutward->mode == LC_CurveOffsetMode::Direct);

    const LC_OffsetPolylineData allArcCircle{
        {2, 0}, {2, 0}, true,
        {RS_ArcData{{0, 0}, 2, 0, M_PI / 2.0, false},
         RS_ArcData{{0, 0}, 2, M_PI / 2.0, M_PI, false},
         RS_ArcData{{0, 0}, 2, M_PI, 3.0 * M_PI / 2.0, false},
         RS_ArcData{{0, 0}, 2, 3.0 * M_PI / 2.0, 2.0 * M_PI, false}}};
    const LC_OffsetSourceDefinition allArcInward{
        LC_OffsetSourceGeometry{allArcCircle}, 0.25, 1e-4, false};
    auto allArcEntity = allArcInward.source.makeEntity();
    REQUIRE(allArcEntity);
    const auto allArcInwardOptions =
        LC_OffsetWorkerTolerance::directOptions(allArcInward, *allArcEntity);
    REQUIRE(allArcInwardOptions);
    CHECK(allArcInwardOptions->mode == LC_CurveOffsetMode::RegionBoundary);
    auto allArcOutward = allArcInward;
    allArcOutward.signedDistance = -0.25;
    const auto allArcOutwardOptions =
        LC_OffsetWorkerTolerance::directOptions(allArcOutward, *allArcEntity);
    REQUIRE(allArcOutwardOptions);
    CHECK(allArcOutwardOptions->mode == LC_CurveOffsetMode::Direct);

    auto differentEntity = LC_OffsetSourceGeometry{LC_OffsetPolylineData{
        {10, 10}, {10, 10}, true,
        {RS_LineData{{10, 10}, {15, 10}}, RS_LineData{{15, 10}, {15, 15}},
         RS_LineData{{15, 15}, {10, 15}}, RS_LineData{{10, 15}, {10, 10}}}}}.makeEntity();
    REQUIRE(differentEntity);
    const auto mismatchedOptions = LC_OffsetWorkerTolerance::directOptions(inward, *differentEntity);
    REQUIRE(mismatchedOptions);
    CHECK(mismatchedOptions->mode == LC_CurveOffsetMode::Direct);

    const LC_OffsetPolylineData star{
        {0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {2, 4}}, RS_LineData{{2, 4}, {4, 0}},
         RS_LineData{{4, 0}, {0, 3}}, RS_LineData{{0, 3}, {4, 3}},
         RS_LineData{{4, 3}, {0, 0}}}};
    const LC_OffsetSourceDefinition selfIntersecting{
        LC_OffsetSourceGeometry{star}, 0.25, 1e-4, false};
    RS_Polyline starEntity;
    for (const auto& segment : star.segments)
        starEntity.addVertex(std::get<RS_LineData>(segment).startpoint);
    starEntity.setClosed(true);
    starEntity.endPolyline();
    const auto starOptions = LC_OffsetWorkerTolerance::directOptions(selfIntersecting, starEntity);
    REQUIRE(starOptions);
    CHECK(starOptions->mode == LC_CurveOffsetMode::Direct);
}

TEST_CASE("rounded-rectangle polyline erodes through curved region boundaries",
          "[lc-offsetcurve][worker-kernel][polyline][region-boundary][curved]") {
    const double halfPi = M_PI / 2.0;
    const LC_OffsetPolylineData counterClockwise{
        {1, 0}, {1, 0}, true,
        {RS_LineData{{1, 0}, {9, 0}},
         RS_ArcData{{9, 1}, 1, 3 * halfPi, 2 * M_PI, false},
         RS_LineData{{10, 1}, {10, 9}},
         RS_ArcData{{9, 9}, 1, 0, halfPi, false},
         RS_LineData{{9, 10}, {1, 10}},
         RS_ArcData{{1, 9}, 1, halfPi, M_PI, false},
         RS_LineData{{0, 9}, {0, 1}},
         RS_ArcData{{1, 1}, 1, M_PI, 3 * halfPi, false}}};
    const auto reversed = [](LC_OffsetPolylineData data) {
        std::vector<LC_OffsetPolylineSegment> segments;
        segments.reserve(data.segments.size());
        for (auto it = data.segments.rbegin(); it != data.segments.rend(); ++it) {
            if (const auto* line = std::get_if<RS_LineData>(&*it)) {
                segments.emplace_back(RS_LineData{line->endpoint, line->startpoint});
            } else {
                auto arc = std::get<RS_ArcData>(*it);
                std::swap(arc.angle1, arc.angle2);
                arc.reversed = !arc.reversed;
                segments.emplace_back(arc);
            }
        }
        data.segments = std::move(segments);
        std::swap(data.startpoint, data.endpoint);
        return data;
    };

    for (const auto& [data, signedDistance] :
         {std::pair{counterClockwise, 0.25}, std::pair{reversed(counterClockwise), -0.25}}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceGeometry sourceGeometry{data};
        REQUIRE(sourceGeometry.isWellFormed());
        const LC_OffsetSourceDefinition definition{sourceGeometry, signedDistance, 1e-4, false};
        auto source = sourceGeometry.makeEntity();
        REQUIRE(source);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *source);
        REQUIRE(options);
        CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);

        const auto oppositeSide = LC_OffsetSourceDefinition{
            sourceGeometry, -signedDistance, 1e-4, false};
        const auto oppositeOptions = LC_OffsetWorkerTolerance::directOptions(oppositeSide, *source);
        REQUIRE(oppositeOptions);
        CHECK(oppositeOptions->mode == LC_CurveOffsetMode::Direct);

        const auto geometry = LC_CurveOffset::buildDirectBranches(
            *source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(static_cast<int>(geometry.status), geometry.exactSamples,
                geometry.sourceIntersections, geometry.branches.size());
        REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(geometry.branches.size() == 1);
        CHECK(geometry.branches.front().closed);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *source, geometry, *options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(static_cast<int>(materialized.status), materialized.entities.size());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(materialized.entities.empty());
        CHECK(materialized.entities.back()->getEndpoint() == materialized.entities.front()->getStartpoint());

        const req::Request request{token, req::GenerateSource{definition, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& generated = native(reply, 7);
        CAPTURE(generated.engineStatus, static_cast<int>(generated.ordinaryStatus),
                generated.refusal, generated.ordinary.size());
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const RS_SplineData cache = std::get<RS_SplineData>(generated.ordinary.front());
        const RS_Spline offsetSpline{nullptr, cache};
        double parameterStart = 0.0;
        double parameterEnd = 0.0;
        REQUIRE(offsetSpline.getParameterDomain(parameterStart, parameterEnd));
        double minX = std::numeric_limits<double>::infinity();
        double minY = std::numeric_limits<double>::infinity();
        double maxX = -std::numeric_limits<double>::infinity();
        double maxY = -std::numeric_limits<double>::infinity();
        for (int sample = 0; sample <= 256; ++sample) {
            const double parameter = parameterStart + (parameterEnd - parameterStart) * sample / 256.0;
            const RS_Vector point = offsetSpline.getPointAt(parameter);
            REQUIRE(point.valid);
            minX = std::min(minX, point.x);
            minY = std::min(minY, point.y);
            maxX = std::max(maxX, point.x);
            maxY = std::max(maxY, point.y);
        }
        CAPTURE(minX, minY, maxX, maxY);
        CHECK(std::abs(minX - 0.25) < 0.03);
        CHECK(std::abs(minY - 0.25) < 0.03);
        CHECK(std::abs(maxX - 9.75) < 0.03);
        CHECK(std::abs(maxY - 9.75) < 0.03);
        const req::Request validationRequest{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        const auto validationWire = result::encode(validationReply, validationRequest);
        REQUIRE(validationWire);
        CHECK(result::decode(*validationWire, validationRequest));
    }

    const LC_OffsetPolylineData concave{
        {0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {4, 0}}, RS_LineData{{4, 0}, {4, 4}},
         RS_LineData{{4, 4}, {2, 2}}, RS_LineData{{2, 2}, {0, 4}},
         RS_LineData{{0, 4}, {0, 0}}}};
    const LC_OffsetSourceGeometry concaveSource{concave};
    REQUIRE(concaveSource.isWellFormed());
    auto concaveEntity = concaveSource.makeEntity();
    REQUIRE(concaveEntity);
    const auto concaveOptions = LC_OffsetWorkerTolerance::directOptions(
        LC_OffsetSourceDefinition{concaveSource, 0.25, 1e-4, false}, *concaveEntity);
    REQUIRE(concaveOptions);
    CHECK(concaveOptions->mode == LC_CurveOffsetMode::RegionBoundary);

    LC_OffsetPolylineData mismatched = counterClockwise;
    std::get<RS_ArcData>(mismatched.segments[1]).radius = 1.1;
    const auto counterClockwiseSource = LC_OffsetSourceGeometry{counterClockwise}.makeEntity();
    REQUIRE(counterClockwiseSource);
    const auto mismatchedOptions = LC_OffsetWorkerTolerance::directOptions(
        LC_OffsetSourceDefinition{LC_OffsetSourceGeometry{mismatched}, 0.25, 1e-4, false},
        *counterClockwiseSource);
    REQUIRE(mismatchedOptions);
    CHECK(mismatchedOptions->mode == LC_CurveOffsetMode::Direct);
}

TEST_CASE("worker erodes convex mixed polyline with unequal corner radii",
          "[lc-offsetcurve][worker-kernel][polyline][region-boundary][curved][asymmetric]") {
    const double halfPi = M_PI / 2.0;
    const LC_OffsetPolylineData counterClockwise{
        {1, 0}, {1, 0}, true,
        {RS_LineData{{1, 0}, {12, 0}},
         RS_ArcData{{12, 2}, 2, 3 * halfPi, 2 * M_PI, false},
         RS_LineData{{14, 2}, {14, 8.25}},
         RS_ArcData{{13.25, 8.25}, 0.75, 0, halfPi, false},
         RS_LineData{{13.25, 9}, {1.5, 9}},
         RS_ArcData{{1.5, 7.5}, 1.5, halfPi, M_PI, false},
         RS_LineData{{0, 7.5}, {0, 1}},
         RS_ArcData{{1, 1}, 1, M_PI, 3 * halfPi, false}}};
    const auto reverse = [](LC_OffsetPolylineData data) {
        std::vector<LC_OffsetPolylineSegment> segments;
        segments.reserve(data.segments.size());
        for (auto it = data.segments.rbegin(); it != data.segments.rend(); ++it) {
            if (const auto* line = std::get_if<RS_LineData>(&*it)) {
                segments.emplace_back(RS_LineData{line->endpoint, line->startpoint});
            } else {
                auto arc = std::get<RS_ArcData>(*it);
                std::swap(arc.angle1, arc.angle2);
                arc.reversed = !arc.reversed;
                segments.emplace_back(arc);
            }
        }
        data.segments = std::move(segments);
        std::swap(data.startpoint, data.endpoint);
        return data;
    };

    for (const auto& [data, signedDistance] :
         {std::pair{counterClockwise, 0.25}, std::pair{reverse(counterClockwise), -0.25}}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceGeometry source{data};
        REQUIRE(source.isWellFormed());
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
        auto entity = source.makeEntity();
        REQUIRE(entity);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *entity);
        REQUIRE(options);
        CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);

        auto oppositeDefinition = definition;
        oppositeDefinition.signedDistance = -signedDistance;
        const auto oppositeOptions = LC_OffsetWorkerTolerance::directOptions(oppositeDefinition, *entity);
        REQUIRE(oppositeOptions);
        CHECK(oppositeOptions->mode == LC_CurveOffsetMode::Direct);

        const req::Request request{token, req::GenerateSource{definition, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& generated = native(reply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
        const RS_Spline output{nullptr, cache};
        double first = 0.0;
        double last = 0.0;
        REQUIRE(output.getParameterDomain(first, last));
        double minX = std::numeric_limits<double>::infinity();
        double minY = std::numeric_limits<double>::infinity();
        double maxX = -std::numeric_limits<double>::infinity();
        double maxY = -std::numeric_limits<double>::infinity();
        for (int i = 0; i <= 512; ++i) {
            const RS_Vector point = output.getPointAt(first + (last - first) * i / 512.0);
            REQUIRE(point.valid);
            minX = std::min(minX, point.x);
            minY = std::min(minY, point.y);
            maxX = std::max(maxX, point.x);
            maxY = std::max(maxY, point.y);
        }
        CHECK(std::abs(minX - 0.25) < 0.03);
        CHECK(std::abs(minY - 0.25) < 0.03);
        CHECK(std::abs(maxX - 13.75) < 0.03);
        CHECK(std::abs(maxY - 8.75) < 0.03);

        for (const auto& segment : data.segments) {
            const auto* arc = std::get_if<RS_ArcData>(&segment);
            if (!arc) continue;
            const double orientation = arc->reversed ? -1.0 : 1.0;
            const double expectedRadius = arc->radius - orientation * signedDistance;
            REQUIRE(expectedRadius > 0.0);
            for (const double fraction : {0.25, 0.5, 0.75}) {
                const double angle = arc->angle1 + orientation * arc->getAngleLength() * fraction;
                const RS_Vector expected = arc->center + RS_Vector::polar(expectedRadius, angle);
                double nearest = std::numeric_limits<double>::infinity();
                for (int sample = 0; sample <= 8192; ++sample) {
                    const RS_Vector candidate = output.getPointAt(
                        first + (last - first) * sample / 8192.0);
                    if (!candidate.valid) break;
                    nearest = std::min(nearest, candidate.distanceTo(expected));
                }
                CAPTURE(signedDistance, arc->radius, arc->reversed, fraction, expected, nearest);
                CHECK(nearest < 0.02);
            }
        }

        const req::Request validationRequest{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        const auto wire = result::encode(validationReply, validationRequest);
        REQUIRE(wire);
        CHECK(result::decode(*wire, validationRequest));
    }
}

TEST_CASE("convex polyline orientation survives rotated large-origin reconstruction",
          "[lc-offsetcurve][worker-kernel][polyline][region-boundary][tolerance]") {
    const LC_OffsetPolylineData counterClockwise{
        {1, 0}, {1, 0}, true,
        {RS_LineData{{1, 0}, {12, 0}},
         RS_ArcData{{12, 2}, 2, 3 * M_PI / 2, 2 * M_PI, false},
         RS_LineData{{14, 2}, {14, 8.25}},
         RS_ArcData{{13.25, 8.25}, .75, 0, M_PI / 2, false},
         RS_LineData{{13.25, 9}, {1.5, 9}},
         RS_ArcData{{1.5, 7.5}, 1.5, M_PI / 2, M_PI, false},
         RS_LineData{{0, 7.5}, {0, 1}},
         RS_ArcData{{1, 1}, 1, M_PI, 3 * M_PI / 2, false}}};
    LC_OffsetPolylineData reversed = counterClockwise;
    std::reverse(reversed.segments.begin(), reversed.segments.end());
    for (auto& segment : reversed.segments) {
        if (auto* line = std::get_if<RS_LineData>(&segment)) {
            std::swap(line->startpoint, line->endpoint);
        } else {
            auto& arc = std::get<RS_ArcData>(segment);
            std::swap(arc.angle1, arc.angle2);
            arc.reversed = !arc.reversed;
        }
    }
    std::swap(reversed.startpoint, reversed.endpoint);

    constexpr double angle = .37;
    const double cosine = std::cos(angle), sine = std::sin(angle);
    for (const RS_Vector origin : {RS_Vector{1e6, -1e6}, RS_Vector{1e9, -1e9}}) {
        const auto transform = [&](const RS_Vector point) {
            return origin + RS_Vector{cosine * point.x - sine * point.y,
                                      sine * point.x + cosine * point.y};
        };
        LC_OffsetPolylineData data = reversed;
        data.startpoint = transform(data.startpoint);
        data.endpoint = transform(data.endpoint);
        for (auto& segment : data.segments) {
            if (auto* line = std::get_if<RS_LineData>(&segment)) {
                line->startpoint = transform(line->startpoint);
                line->endpoint = transform(line->endpoint);
            } else {
                auto& arc = std::get<RS_ArcData>(segment);
                arc.center = transform(arc.center);
                arc.angle1 += angle;
                arc.angle2 += angle;
            }
        }

        const LC_OffsetSourceGeometry sourceGeometry{std::move(data)};
        CAPTURE(origin.x, origin.y);
        REQUIRE(sourceGeometry.isWellFormed());
        auto source = sourceGeometry.makeEntity();
        REQUIRE(source);
        const LC_OffsetSourceDefinition inward{sourceGeometry, -.25, 1e-4, false};
        const auto orientation = LC_OffsetWorkerTolerance::simpleClosedPolylineOrientation(
            inward, *source);
        REQUIRE(orientation);
        CHECK(*orientation == -1.0);
        const auto options = LC_OffsetWorkerTolerance::directOptions(inward, *source);
        REQUIRE(options);
        CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);
        const auto originalGeometry = LC_CurveOffset::buildDirectBranches(
            *source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .25),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(originalGeometry.status,
                originalGeometry.intersectionDiagnostics.stage,
                originalGeometry.intersectionDiagnostics.failureSite,
                originalGeometry.intersectionDiagnostics.status,
                originalGeometry.intersectionDiagnostics.hasFailureDomain,
                originalGeometry.intersectionDiagnostics.failureDepth,
                originalGeometry.intersectionDiagnostics.nodeMatchComparisons);
        CHECK((originalGeometry.status == LC_CurveOffsetStatus::Ok ||
               originalGeometry.status == LC_CurveOffsetStatus::AmbiguousTopology));

        auto recentered = sourceGeometry.makeGenerationEntity();
        REQUIRE(recentered);
        const auto* sourceData = std::get_if<LC_OffsetPolylineData>(&sourceGeometry.value);
        REQUIRE(sourceData);
        recentered->move({-sourceData->startpoint.x, -sourceData->startpoint.y});
        const auto recenteredOrientation = LC_OffsetWorkerTolerance::simpleClosedPolylineOrientation(
            inward, *recentered);
        REQUIRE(recenteredOrientation);
        CHECK(*recenteredOrientation == -1.0);
        const auto recenteredOptions = LC_OffsetWorkerTolerance::directOptions(inward, *recentered);
        REQUIRE(recenteredOptions);
        CHECK(recenteredOptions->mode == LC_CurveOffsetMode::RegionBoundary);
        const auto recenteredGeometry = LC_CurveOffset::buildDirectBranches(
            *recentered, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .25),
            *recenteredOptions, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(recenteredGeometry.status,
                recenteredGeometry.intersectionDiagnostics.stage,
                recenteredGeometry.intersectionDiagnostics.failureSite,
                recenteredGeometry.intersectionDiagnostics.status,
                recenteredGeometry.intersectionDiagnostics.hasFailureDomain,
                recenteredGeometry.intersectionDiagnostics.failureDepth,
                recenteredGeometry.intersectionDiagnostics.nodeMatchComparisons);
        CHECK(recenteredGeometry.status == originalGeometry.status);

        auto outward = inward;
        outward.signedDistance = .25;
        const auto outwardOptions = LC_OffsetWorkerTolerance::directOptions(outward, *source);
        REQUIRE(outwardOptions);
        CHECK(outwardOptions->mode == LC_CurveOffsetMode::Direct);

        const req::Request request{token, req::GenerateSource{inward, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& generated = native(reply, 7);
        CAPTURE(generated.refusal, generated.engineStatus,
                generated.checkReason, generated.engineRuns);
        REQUIRE(generated.engineStatus == originalGeometry.status);
        if (originalGeometry.status == LC_CurveOffsetStatus::AmbiguousTopology) {
            CHECK(originalGeometry.branches.empty());
            CHECK(recenteredGeometry.branches.empty());
            CHECK(generated.ordinary.empty());
            CHECK_FALSE(generated.curve);
            CHECK(originalGeometry.intersectionDiagnostics.stage ==
                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::RegionBoundary);
            CHECK(originalGeometry.intersectionDiagnostics.hasFailureDomain);
            continue;
        }
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const RS_Spline output{nullptr, std::get<RS_SplineData>(generated.ordinary.front())};
        const auto* polyline = std::get_if<LC_OffsetPolylineData>(&sourceGeometry.value);
        REQUIRE(polyline);
        double first = 0.0, last = 0.0;
        REQUIRE(output.getParameterDomain(first, last));
        for (const auto& segment : polyline->segments) {
            const auto* arc = std::get_if<RS_ArcData>(&segment);
            if (arc == nullptr) continue;
            const double direction = arc->reversed ? -1.0 : 1.0;
            const double radius = arc->radius - direction * inward.signedDistance;
            REQUIRE(radius > 0.0);
            for (const double fraction : {.25, .5, .75}) {
                const double angleAt = arc->angle1 + direction * arc->getAngleLength() * fraction;
                const RS_Vector expected = arc->center + RS_Vector::polar(radius, angleAt);
                double nearest = std::numeric_limits<double>::infinity();
                for (int sample = 0; sample <= 8192; ++sample) {
                    const RS_Vector candidate = output.getPointAt(first +
                        (last - first) * sample / 8192.0);
                    if (candidate.valid) nearest = std::min(nearest, candidate.distanceTo(expected));
                }
                CAPTURE(origin.x, arc->radius, fraction, nearest);
                CHECK(nearest < .02);
            }
        }
    }
}

TEST_CASE("worker generates and transports self-crossing linear polyline regions",
          "[lc-offsetcurve][worker-kernel][source-generation][polyline][region-boundary]") {
    const RS_Vector origin{100000, -250000};
    const LC_OffsetPolylineData bowTie{
        origin + RS_Vector{20, 10}, origin + RS_Vector{20, 10}, true,
        {RS_LineData{origin + RS_Vector{20, 10}, origin + RS_Vector{20, -10}},
         RS_LineData{origin + RS_Vector{20, -10}, origin + RS_Vector{-20, 10}},
         RS_LineData{origin + RS_Vector{-20, 10}, origin + RS_Vector{-20, -10}},
         RS_LineData{origin + RS_Vector{-20, -10}, origin + RS_Vector{20, 10}}}};
    const LC_OffsetSourceGeometry sourceGeometry{bowTie};
    CHECK_FALSE(sourceGeometry.isWellFormed());
    REQUIRE(sourceGeometry.isWellFormedForGeneration());
    const auto source = sourceGeometry.makeGenerationEntity();
    REQUIRE(source);
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(*source));
    const auto capturedForGeneration = LC_OffsetSourceGeometry::captureForGeneration(*source);
    REQUIRE(capturedForGeneration);
    CHECK_FALSE(capturedForGeneration->isWellFormed());
    CHECK(capturedForGeneration->isWellFormedForGeneration());

    for (const double signedDistance : {0.5, -0.5}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{sourceGeometry, signedDistance, 1e-4, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *source);
        REQUIRE(options);
        CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);

        const req::Request request{token, req::GenerateSource{definition, {}}};
        LC_OffsetWorkerKernel::Trace trace;
        const auto reply = LC_OffsetWorkerKernel::run(request, &trace);
        const auto& generated = native(reply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        CHECK(generated.engineRuns == 1);
        CHECK(trace.nativePrepareEntered);
        CHECK(trace.computationCompleted);
        REQUIRE(generated.ordinary.size() == (signedDistance < 0.0 ? 1u : 2u));
        for (const auto& output : generated.ordinary) {
            const auto* spline = std::get_if<RS_SplineData>(&output);
            REQUIRE(spline);
            REQUIRE_FALSE(spline->controlPoints.empty());
            for (const RS_Vector& point : spline->controlPoints) {
                CHECK(std::isfinite(point.x));
                CHECK(std::isfinite(point.y));
                CHECK(point.x > origin.x - 100.0);
                CHECK(point.x < origin.x + 100.0);
                CHECK(point.y > origin.y - 100.0);
                CHECK(point.y < origin.y + 100.0);
            }
        }

        const auto wire = result::encode(reply, request);
        REQUIRE(wire);
        const auto decoded = result::decode(*wire, request);
        REQUIRE(decoded);
        const auto& transported = native(*decoded, 7);
        CHECK(transported.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK(transported.ordinaryStatus == result::OrdinaryStatus::Complete);
        CHECK(transported.ordinary.size() == generated.ordinary.size());
        CHECK(transported.ordinaryUsage.outputEntities == generated.ordinaryUsage.outputEntities);
    }
}

TEST_CASE("simple closed mixed-bulge offsets promote both source-cache sides",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline][mixed-bulge]") {
    RS_Polyline polyline;
    polyline.addVertex({0, 0}, 0.2);
    polyline.addVertex({8, 0}, -0.2);
    polyline.addVertex({8, 6});
    polyline.addVertex({0, 6});
    polyline.setClosed(true);
    polyline.endPolyline();

    const auto source = LC_OffsetSourceGeometry::capture(polyline);
    REQUIRE(source);
    REQUIRE(source->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    REQUIRE(source->isWellFormed());
    for (const double signedDistance : {-.25, .25}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        const auto sourceEntity = source->makeEntity();
        REQUIRE(sourceEntity);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *sourceEntity);
        REQUIRE(options);
        CHECK(options->mode == (signedDistance > 0.0
                                    ? LC_CurveOffsetMode::RegionBoundary
                                    : LC_CurveOffsetMode::Direct));
        const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
        const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
        const auto& generated = native(generationReply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        RS_SplineData cache;
        if (signedDistance < 0.0) {
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            cache = std::get<RS_SplineData>(generated.ordinary.front());
        } else {
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            cache = std::get<RS_SplineData>(generated.ordinary.front());
        }
        const req::Request validationRequest{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineRuns == 1);
    }
}

TEST_CASE("concave mixed-bulge region routing survives rigid and large-origin frames",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][tolerance]") {
    struct Frame {
        const char* name;
        double angle;
        RS_Vector translation;
        bool reversed;
    };
    const std::array<Frame, 8> frames{{
        {"identity", 0.0, {0, 0}, false},
        {"rotation-only", 0.37, {0, 0}, false},
        {"translation-only", 0.0, {1e6, -1e6}, false},
        {"combined-large-origin", 0.37, {1e9, -1e9}, false},
        {"reversed-identity", 0.0, {0, 0}, true},
        {"reversed-rotation-only", 0.37, {0, 0}, true},
        {"reversed-translation-only", 0.0, {1e6, -1e6}, true},
        {"reversed-combined-large-origin", 0.37, {1e9, -1e9}, true},
    }};

    for (const Frame& frame : frames) {
        CAPTURE(frame.name, frame.angle, frame.translation.x, frame.translation.y,
                frame.reversed);
        RS_Polyline polyline;
        if (frame.reversed) {
            polyline.addVertex({0, 0});
            polyline.addVertex({0, 6});
            polyline.addVertex({8, 6}, 0.2);
            polyline.addVertex({8, 0}, -0.2);
        } else {
            polyline.addVertex({0, 0}, 0.2);
            polyline.addVertex({8, 0}, -0.2);
            polyline.addVertex({8, 6});
            polyline.addVertex({0, 6});
        }
        polyline.setClosed(true);
        polyline.endPolyline();
        if (frame.angle != 0.0)
            polyline.rotate({0, 0}, frame.angle);
        if (frame.translation.squared() != 0.0)
            polyline.move(frame.translation);

        const auto source = LC_OffsetSourceGeometry::capture(polyline);
        REQUIRE(source);
        REQUIRE(source->isWellFormed());
        const double signedDistance = frame.reversed ? -0.25 : 0.25;
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        auto liveSource = source->makeEntity();
        REQUIRE(liveSource);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *liveSource);
        REQUIRE(options);
        CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);

        const req::Request request{token, req::GenerateSource{definition, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& generated = native(reply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        REQUIRE(generated.ordinary.size() == 1);
        const auto* generatedSpline = std::get_if<RS_SplineData>(&generated.ordinary.front());
        REQUIRE(generatedSpline);
        RS_Spline output{nullptr, *generatedSpline};
        REQUIRE(output.validate());

        const auto direct = LC_CurveOffset::buildDirectBranches(
            *liveSource, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *liveSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(materialized.entities.size() == 1);
        const auto* directSpline =
            dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
        REQUIRE(directSpline);
        const RS_SplineData& directData = directSpline->getData();
        CHECK(generatedSpline->degree == directData.degree);
        CHECK(generatedSpline->knotslist == directData.knotslist);
        CHECK(generatedSpline->weights == directData.weights);
        REQUIRE(generatedSpline->controlPoints.size() == directData.controlPoints.size());
        double maxControlPointDelta = 0.0;
        for (std::size_t i = 0; i < generatedSpline->controlPoints.size(); ++i) {
            maxControlPointDelta = std::max(maxControlPointDelta,
                generatedSpline->controlPoints[i].distanceTo(directData.controlPoints[i]));
        }
        CAPTURE(maxControlPointDelta);
        CHECK(maxControlPointDelta < 0.02);

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        const req::Request validationRequest{token,
            req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
    }
}

TEST_CASE("captured mixed-bulge polyline preserves its locus under rotation",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][rotation]") {
    constexpr double angle = 0.37;
    RS_Polyline original;
    original.addVertex({20, 10});
    original.addVertex({20, -10}, -0.5);
    original.addVertex({-20, 10}, 0.1);
    original.addVertex({-20, -10});
    original.setClosed(true);
    original.endPolyline();
    RS_Polyline rotated;
    rotated.addVertex({20, 10});
    rotated.addVertex({20, -10}, -0.5);
    rotated.addVertex({-20, 10}, 0.1);
    rotated.addVertex({-20, -10});
    rotated.setClosed(true);
    rotated.endPolyline();
    rotated.rotate({0, 0}, angle);

    const auto source = LC_OffsetSourceGeometry::captureForGeneration(original);
    const auto transformed = LC_OffsetSourceGeometry::captureForGeneration(rotated);
    REQUIRE(source);
    REQUIRE(transformed);
    const auto* sourcePolyline = std::get_if<LC_OffsetPolylineData>(&source->value);
    const auto* transformedPolyline = std::get_if<LC_OffsetPolylineData>(&transformed->value);
    REQUIRE(sourcePolyline);
    REQUIRE(transformedPolyline);
    REQUIRE(sourcePolyline->segments.size() == transformedPolyline->segments.size());
    const double angularTolerance = 128.0 * std::numeric_limits<double>::epsilon();
    for (std::size_t i = 0; i < sourcePolyline->segments.size(); ++i) {
        CAPTURE(i);
        if (const auto* line = std::get_if<RS_LineData>(&sourcePolyline->segments[i])) {
            const auto* transformedLine =
                std::get_if<RS_LineData>(&transformedPolyline->segments[i]);
            REQUIRE(transformedLine);
            RS_Vector expectedStart = line->startpoint;
            RS_Vector expectedEnd = line->endpoint;
            expectedStart.rotate({0, 0}, angle);
            expectedEnd.rotate({0, 0}, angle);
            CHECK(expectedStart.distanceTo(transformedLine->startpoint) < 1e-12);
            CHECK(expectedEnd.distanceTo(transformedLine->endpoint) < 1e-12);
        } else {
            const auto& arc = std::get<RS_ArcData>(sourcePolyline->segments[i]);
            const auto* transformedArc =
                std::get_if<RS_ArcData>(&transformedPolyline->segments[i]);
            REQUIRE(transformedArc);
            RS_Vector expectedCenter = arc.center;
            expectedCenter.rotate({0, 0}, angle);
            CHECK(expectedCenter.distanceTo(transformedArc->center) < 1e-12);
            CHECK(std::abs(arc.radius - transformedArc->radius) < 1e-12);
            CHECK(std::abs(std::remainder(transformedArc->angle1 - arc.angle1 - angle,
                                          2.0 * M_PI)) < angularTolerance);
            CHECK(std::abs(std::remainder(transformedArc->angle2 - arc.angle2 - angle,
                                          2.0 * M_PI)) < angularTolerance);
            CHECK(arc.reversed == transformedArc->reversed);
        }
    }
}

TEST_CASE("mixed-bulge region offset is rotation invariant",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][rotation]") {
    constexpr double angle = 0.37;
    const auto makeSourceProfile = [=](double secondArcBulge, bool rotateSource = false,
                                       bool translateSource = false, bool reflectSource = false,
                                       double sourceScale = 1.0) {
        auto polyline = std::make_unique<RS_Polyline>();
        polyline->addVertex({20 * sourceScale, 10 * sourceScale});
        polyline->addVertex({20 * sourceScale, -10 * sourceScale}, -0.5);
        polyline->addVertex({-20 * sourceScale, 10 * sourceScale}, secondArcBulge);
        polyline->addVertex({-20 * sourceScale, -10 * sourceScale});
        polyline->setClosed(true);
        polyline->endPolyline();
        if (reflectSource) polyline->mirror({0, 0}, {1, 0});
        if (rotateSource) polyline->rotate({0, 0}, angle);
        if (translateSource) polyline->move({1e6, -2e6});
        return polyline;
    };
    auto build = [=](double secondArcBulge, double distance, bool rotateSource,
                     bool translateSource, bool reflectSource = false) {
        const auto sourceProfile = makeSourceProfile(secondArcBulge, rotateSource,
                                                     translateSource, reflectSource);
        RS_Polyline& polyline = *sourceProfile;
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(polyline);
        REQUIRE(source);
        const LC_OffsetSourceDefinition definition{*source, -distance, 1e-4, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, polyline);
        REQUIRE(options);
        const auto geometry = LC_CurveOffset::buildDirectBranches(
            polyline, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, distance),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        if (geometry.status == LC_CurveOffsetStatus::Ok) {
            REQUIRE(std::isfinite(geometry.maxObservedError));
            CHECK(geometry.maxObservedError <= options->tolerance.requestedGeometry / 8.0);
        }
        return geometry;
    };
    const auto requestedGeometryTolerance = [](const RS_Polyline& source, const double distance) {
        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
        REQUIRE(sourceGeometry);
        const LC_OffsetSourceDefinition definition{*sourceGeometry, -distance, 1e-4, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        return options->tolerance.requestedGeometry;
    };
    const auto certifiedLocusErrorBound = [](const LC_CurveOffsetGeometryResult& geometry,
                                              const RS_Polyline& source, const double errorLimit) {
        struct ExactPrimitive {
            enum class Kind { Segment, Arc } kind;
            RS_Vector start;
            RS_Vector end;
            RS_Vector centre;
            double radius{0.0};
            double startAngle{0.0};
            double direction{1.0};
            double sweep{0.0};
        };
        double signedDistance = 0.0;
        bool haveDistance = false;
        for (const auto& branch : geometry.branches) {
            for (const auto& piece : branch.cubicPieces) {
                if (!piece.provenance.arcCentre.valid) {
                    signedDistance = piece.provenance.signedDistance;
                    haveDistance = true;
                    break;
                }
            }
            if (haveDistance) break;
        }
        if (!haveDistance) return std::numeric_limits<double>::infinity();

        const RS_Vector origin = source.getStartpoint();
        if (!origin.valid || !std::isfinite(origin.x) || !std::isfinite(origin.y)) {
            return std::numeric_limits<double>::infinity();
        }
        double normalizationScale = std::abs(signedDistance);
        for (const RS_Entity* entity : source) {
            if (const auto* line = dynamic_cast<const RS_Line*>(entity)) {
                normalizationScale = std::max({normalizationScale,
                    line->getStartpoint().distanceTo(origin),
                    line->getEndpoint().distanceTo(origin)});
            } else if (const auto* arc = dynamic_cast<const RS_Arc*>(entity)) {
                normalizationScale = std::max({normalizationScale,
                    arc->getCenter().distanceTo(origin) + arc->getRadius(),
                    std::abs(arc->getRadius())});
            }
        }
        if (!(normalizationScale > 0.0) || !std::isfinite(normalizationScale)) {
            return std::numeric_limits<double>::infinity();
        }
        const auto normalizePoint = [&](const RS_Vector& point) {
            return (point - origin) / normalizationScale;
        };
        const double inputRoundoffSlack = 128.0 * std::numeric_limits<double>::epsilon() *
            std::max({1.0, std::abs(origin.x), std::abs(origin.y), normalizationScale}) /
            normalizationScale;
        signedDistance /= normalizationScale;
        const double normalizedErrorLimit = errorLimit / normalizationScale;

        // Fragment orientation can reverse, so source offsets use both signed sides.
        // Arc sweeps are bounded; join sectors come from their exact piece provenance.
        std::vector<ExactPrimitive> primitives;
        std::vector<RS_Vector> sourceVertices;
        for (const RS_Entity* entity : source) {
            sourceVertices.push_back(normalizePoint(entity->getStartpoint()));
            sourceVertices.push_back(normalizePoint(entity->getEndpoint()));
            if (const auto* line = dynamic_cast<const RS_Line*>(entity)) {
                const RS_Vector start = normalizePoint(line->getStartpoint());
                const RS_Vector end = normalizePoint(line->getEndpoint());
                const RS_Vector delta = end - start;
                const double length = delta.magnitude();
                if (!(length > 0.0)) continue;
                const RS_Vector tangent = delta / length;
                const RS_Vector normal{-tangent.y, tangent.x};
                for (const double offsetDistance : {signedDistance, -signedDistance}) {
                    const RS_Vector offset = normal * offsetDistance;
                    primitives.push_back({ExactPrimitive::Kind::Segment, start + offset, end + offset});
                }
            } else if (const auto* arc = dynamic_cast<const RS_Arc*>(entity)) {
                const double direction = arc->isReversed() ? -1.0 : 1.0;
                for (const double offsetDistance : {signedDistance, -signedDistance}) {
                    const double signedRadius = arc->getRadius() / normalizationScale -
                        direction * offsetDistance;
                    const double startAngle = arc->getAngle1() + (signedRadius < 0.0 ? M_PI : 0.0);
                    const double radius = std::abs(signedRadius);
                    const double sweep = arc->getAngleLength();
                    const std::size_t arcPieces = static_cast<std::size_t>(
                        std::ceil(sweep / (0.5 * M_PI)));
                    for (std::size_t arcPiece = 0; arcPiece < arcPieces; ++arcPiece) {
                        const double first = sweep * static_cast<double>(arcPiece) /
                            static_cast<double>(arcPieces);
                        const double last = sweep * static_cast<double>(arcPiece + 1) /
                            static_cast<double>(arcPieces);
                        primitives.push_back({ExactPrimitive::Kind::Arc, {}, {},
                            normalizePoint(arc->getCenter()), radius,
                            startAngle + direction * first, direction, last - first});
                    }
                }
            }
        }
        const auto distanceToSegment = [](const RS_Vector& point, const RS_Vector& start,
                                          const RS_Vector& end) {
            const RS_Vector axis = end - start;
            const double lengthSquared = axis.squared();
            const double parameter = lengthSquared > 0.0
                ? std::clamp((point - start).dotP(axis) / lengthSquared, 0.0, 1.0) : 0.0;
            return point.distanceTo(start + axis * parameter);
        };
        const auto distanceToPrimitive = [&](const RS_Vector& point, const ExactPrimitive& primitive) {
            if (primitive.kind == ExactPrimitive::Kind::Segment) {
                return distanceToSegment(point, primitive.start, primitive.end);
            }
            const RS_Vector radial = point - primitive.centre;
            const double radialError = std::abs(radial.magnitude() - primitive.radius);
            if (primitive.radius == 0.0) {
                return radialError;
            }
            double along = std::fmod(primitive.direction *
                (std::atan2(radial.y, radial.x) - primitive.startAngle), 2.0 * M_PI);
            if (along < 0.0) along += 2.0 * M_PI;
            if (along <= primitive.sweep + 64.0 * std::numeric_limits<double>::epsilon()) {
                return radialError;
            }
            const auto endpoint = [&](const double parameter) {
                const double angle = primitive.startAngle + primitive.direction * parameter;
                return primitive.centre +
                    RS_Vector{std::cos(angle), std::sin(angle)} * primitive.radius;
            };
            return std::min(point.distanceTo(endpoint(0.0)),
                            point.distanceTo(endpoint(primitive.sweep)));
        };
        const auto primitiveEndpoint = [](const ExactPrimitive& primitive, const bool end) {
            if (primitive.kind == ExactPrimitive::Kind::Segment) {
                return end ? primitive.end : primitive.start;
            }
            const double parameter = end ? primitive.sweep : 0.0;
            const double angle = primitive.startAngle + primitive.direction * parameter;
            return primitive.centre +
                RS_Vector{std::cos(angle), std::sin(angle)} * primitive.radius;
        };
        const auto bezierAt = [](const std::array<RS_Vector, 4>& bezier, const double parameter) {
            const double inverse = 1.0 - parameter;
            return bezier[0] * (inverse * inverse * inverse) +
                bezier[1] * (3.0 * inverse * inverse * parameter) +
                bezier[2] * (3.0 * inverse * parameter * parameter) +
                bezier[3] * (parameter * parameter * parameter);
        };
        const auto splitBezier = [](const std::array<RS_Vector, 4>& bezier) {
            const RS_Vector a = (bezier[0] + bezier[1]) * 0.5;
            const RS_Vector b = (bezier[1] + bezier[2]) * 0.5;
            const RS_Vector c = (bezier[2] + bezier[3]) * 0.5;
            const RS_Vector d = (a + b) * 0.5;
            const RS_Vector e = (b + c) * 0.5;
            const RS_Vector middle = (d + e) * 0.5;
            return std::pair{
                std::array<RS_Vector, 4>{bezier[0], a, d, middle},
                std::array<RS_Vector, 4>{middle, e, c, bezier[3]}};
        };
        const auto cross2 = [](const RS_Vector& lhs, const RS_Vector& rhs) {
            return lhs.x * rhs.y - lhs.y * rhs.x;
        };
        // Bound each control hull against a finite segment or a convex arc sector.
        const auto certifiedBound = [&](const std::array<RS_Vector, 4>& bezier,
                                        const ExactPrimitive& primitive) {
            const double scale = std::max({1.0, primitive.radius,
                std::abs(primitive.centre.x), std::abs(primitive.centre.y),
                std::abs(primitive.start.x), std::abs(primitive.start.y),
                std::abs(primitive.end.x), std::abs(primitive.end.y)});
            const double slack = std::max(
                128.0 * std::numeric_limits<double>::epsilon() * scale,
                inputRoundoffSlack);
            if (primitive.kind == ExactPrimitive::Kind::Segment) {
                const RS_Vector axis = primitive.end - primitive.start;
                const double length = axis.magnitude();
                if (!(length > 0.0)) return std::numeric_limits<double>::infinity();
                double maxDistance = 0.0;
                for (const RS_Vector& control : bezier) {
                    const RS_Vector relative = control - primitive.start;
                    const double projection = relative.dotP(axis) / axis.squared();
                    if (projection < -slack / length || projection > 1.0 + slack / length) {
                        return std::numeric_limits<double>::infinity();
                    }
                    maxDistance = std::max(maxDistance, std::abs(cross2(relative, axis)) / length);
                }
                return maxDistance;
            }

            const RS_Vector startRay{std::cos(primitive.startAngle), std::sin(primitive.startAngle)};
            const double endAngle = primitive.startAngle + primitive.direction * primitive.sweep;
            const RS_Vector endRay{std::cos(endAngle), std::sin(endAngle)};
            double minX = std::numeric_limits<double>::infinity();
            double maxX = -std::numeric_limits<double>::infinity();
            double minY = std::numeric_limits<double>::infinity();
            double maxY = -std::numeric_limits<double>::infinity();
            for (const RS_Vector& control : bezier) {
                const RS_Vector relative = control - primitive.centre;
                const double firstSide = cross2(startRay, relative) * primitive.direction;
                const double secondSide = cross2(relative, endRay) * primitive.direction;
                if (firstSide < -slack || secondSide < -slack) {
                    return std::numeric_limits<double>::infinity();
                }
                minX = std::min(minX, relative.x);
                maxX = std::max(maxX, relative.x);
                minY = std::min(minY, relative.y);
                maxY = std::max(maxY, relative.y);
            }
            const auto minAbs = [](const double low, const double high) {
                return low <= 0.0 && high >= 0.0 ? 0.0 : std::min(std::abs(low), std::abs(high));
            };
            const double minRadius = std::hypot(minAbs(minX, maxX), minAbs(minY, maxY));
            const double maxRadius = std::hypot(std::max(std::abs(minX), std::abs(maxX)),
                                                std::max(std::abs(minY), std::abs(maxY)));
            return std::max(std::abs(minRadius - primitive.radius),
                            std::abs(maxRadius - primitive.radius));
        };
        // De Casteljau subdivision tightens the hull bounds and may select a different exact span.
        const auto certify = [&](auto&& self, const std::array<RS_Vector, 4>& bezier,
                                 const unsigned depth) -> double {
            const RS_Vector midpoint = bezierAt(bezier, 0.5);
            double nearestDistance = std::numeric_limits<double>::infinity();
            for (const ExactPrimitive& primitive : primitives) {
                const double distance = distanceToPrimitive(midpoint, primitive);
                nearestDistance = std::min(nearestDistance, distance);
            }
            if (!std::isfinite(nearestDistance)) return std::numeric_limits<double>::infinity();
            // Keep every candidate that could satisfy the midpoint error budget;
            // nearest-only selection is unstable where source and join spans meet.
            for (const ExactPrimitive& primitive : primitives) {
                if (distanceToPrimitive(midpoint, primitive) > nearestDistance + normalizedErrorLimit) {
                    continue;
                }
                const double bound = certifiedBound(bezier, primitive);
                if (bound <= normalizedErrorLimit) return bound;
            }
            // A hull that straddles a span junction may fit neither span alone.
            // If all four controls fit in a disk about their shared exact endpoint,
            // convexity bounds the whole Bezier to that point on the candidate union.
            for (const ExactPrimitive& primitive : primitives) {
                for (const bool end : {false, true}) {
                    const RS_Vector endpoint = primitiveEndpoint(primitive, end);
                    double endpointBound = 0.0;
                    for (const RS_Vector& control : bezier) {
                        endpointBound = std::max(endpointBound, control.distanceTo(endpoint));
                    }
                    if (endpointBound <= normalizedErrorLimit) return endpointBound;
                }
            }
            if (depth >= 20) return std::numeric_limits<double>::infinity();
            const auto [left, right] = splitBezier(bezier);
            return std::max(self(self, left, depth + 1), self(self, right, depth + 1));
        };
        double maximum = 0.0;
        for (const auto& branch : geometry.branches) {
            for (const auto& piece : branch.cubicPieces) {
                const auto& provenance = piece.provenance;
                bool addedJoinArc = false;
                if (provenance.arcCentre.valid) {
                    const RS_Vector centre = normalizePoint(provenance.arcCentre);
                    // Source-arc parameters are not circle angles; only joins use
                    // provenance sectors centered at a source vertex.
                    addedJoinArc = std::any_of(sourceVertices.begin(), sourceVertices.end(),
                        [&](const RS_Vector& vertex) {
                            return centre.distanceTo(vertex) <= inputRoundoffSlack;
                        });
                    if (addedJoinArc) {
                        const double sweep = provenance.sourceT1 - provenance.sourceT0;
                        primitives.push_back({ExactPrimitive::Kind::Arc, {}, {}, centre,
                            std::abs(provenance.signedDistance) / normalizationScale, provenance.sourceT0,
                            std::copysign(1.0, sweep), std::abs(sweep)});
                    }
                }
                std::array<RS_Vector, 4> normalizedBezier{};
                std::transform(piece.bezier.begin(), piece.bezier.end(), normalizedBezier.begin(),
                               normalizePoint);
                maximum = std::max(maximum, certify(certify, normalizedBezier, 0));
                if (addedJoinArc) primitives.pop_back();
            }
        }
        return maximum * normalizationScale;
    };
    auto samples = [=](const LC_CurveOffsetGeometryResult& geometry, bool inverseRotate,
                       bool inverseTranslate) {
        std::vector<std::array<RS_Vector, 2>> segments;
        const auto transform = [&](RS_Vector point) {
            if (inverseTranslate) {
                point.x -= 1e6;
                point.y += 2e6;
            }
            if (inverseRotate) point.rotate({0, 0}, -angle);
            return point;
        };
        for (const auto& branch : geometry.branches) {
            for (const auto& piece : branch.cubicPieces) {
                auto evaluate = [&](double t) {
                    const double u = 1.0 - t;
                    return transform(piece.bezier[0] * (u * u * u) +
                        piece.bezier[1] * (3.0 * u * u * t) +
                        piece.bezier[2] * (3.0 * u * t * t) +
                        piece.bezier[3] * (t * t * t));
                };
                RS_Vector previous = evaluate(0.0);
                for (unsigned i = 1; i <= 64; ++i) {
                    const RS_Vector current = evaluate(static_cast<double>(i) / 64.0);
                    segments.push_back({previous, current});
                    previous = current;
                }
            }
        }
        return segments;
    };
    auto directedGap = [](const std::vector<std::array<RS_Vector, 2>>& from,
                          const std::vector<std::array<RS_Vector, 2>>& to) {
        double maximum = 0.0;
        for (const auto& segment : from) {
            for (const RS_Vector& point : {segment[0], (segment[0] + segment[1]) * 0.5, segment[1]}) {
                double nearest = std::numeric_limits<double>::infinity();
                for (const auto& candidate : to) {
                    const RS_Vector axis = candidate[1] - candidate[0];
                    const double lengthSquared = axis.squared();
                    const double t = lengthSquared > 0.0
                        ? std::clamp((point - candidate[0]).dotP(axis) / lengthSquared, 0.0, 1.0)
                        : 0.0;
                    nearest = std::min(nearest, point.distanceTo(candidate[0] + axis * t));
                }
                maximum = std::max(maximum, nearest);
            }
        }
        return maximum;
    };
    for (const double distance : {0.25, 0.5}) {
      for (const double secondArcBulge : {0.15, 0.25, 0.35, 0.5}) {
        CAPTURE(distance, secondArcBulge);
        const auto original = build(secondArcBulge, distance, false, false);
        const auto rotated = build(secondArcBulge, distance, true, false);
        const auto translated = build(secondArcBulge, distance, false, true);
        const auto rotatedTranslated =
            build(secondArcBulge, distance, true, true);
        const auto reflected =
            build(secondArcBulge, distance, false, false, true);
        const auto reflectedRotatedTranslated =
            build(secondArcBulge, distance, true, true, true);
        const auto rotatedSource =
            makeSourceProfile(secondArcBulge, true, false);
        const auto translatedSource =
            makeSourceProfile(secondArcBulge, false, true);
        const auto rotatedTranslatedSource =
            makeSourceProfile(secondArcBulge, true, true);
        const auto reflectedSource =
            makeSourceProfile(secondArcBulge, false, false, true);
        const auto reflectedRotatedTranslatedSource =
            makeSourceProfile(secondArcBulge, true, true, true);
        REQUIRE(original.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(rotated.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(translated.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(rotatedTranslated.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(reflected.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(reflectedRotatedTranslated.status == LC_CurveOffsetStatus::Ok);
        const auto checkCertifiedLocus =
            [&](const LC_CurveOffsetGeometryResult &geometry,
                const RS_Polyline &profile, double geometryDistance) {
              const double requestedGeometry =
                  requestedGeometryTolerance(profile, geometryDistance);
              const double locusErrorBound = certifiedLocusErrorBound(
                  geometry, profile, requestedGeometry / 8.0);
              CAPTURE(locusErrorBound);
              CAPTURE(requestedGeometry);
              CHECK(locusErrorBound <= requestedGeometry / 8.0);
            };
        const auto sourceProfile = makeSourceProfile(secondArcBulge);
        checkCertifiedLocus(original, *sourceProfile, distance);
        checkCertifiedLocus(rotated, *rotatedSource, distance);
        checkCertifiedLocus(translated, *translatedSource, distance);
        checkCertifiedLocus(rotatedTranslated, *rotatedTranslatedSource, distance);
        checkCertifiedLocus(reflected, *reflectedSource, distance);
        checkCertifiedLocus(reflectedRotatedTranslated,
                            *reflectedRotatedTranslatedSource, distance);
        if (secondArcBulge == 0.15 && distance == 0.25) {
            for (const double sourceScale : {1e-3, 10.0, 1e3}) {
                CAPTURE(sourceScale);
                auto scaledProfile = makeSourceProfile(secondArcBulge, false, false, false, sourceScale);
                const auto scaledSource = LC_OffsetSourceGeometry::captureForGeneration(*scaledProfile);
                REQUIRE(scaledSource);
                const double scaledDistance = distance * sourceScale;
                const LC_OffsetSourceDefinition scaledDefinition{
                    *scaledSource, -scaledDistance, 1e-4, false};
                const auto scaledOptions = LC_OffsetWorkerTolerance::directOptions(
                    scaledDefinition, *scaledProfile);
                REQUIRE(scaledOptions);
                const auto scaledGeometry = LC_CurveOffset::buildDirectBranches(
                    *scaledProfile, LC_CurveOffset::makeSideRequest(
                        LC_CurveOffsetSide::Right, scaledDistance),
                    *scaledOptions, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(scaledGeometry.status == LC_CurveOffsetStatus::Ok);
                checkCertifiedLocus(scaledGeometry, *scaledProfile, scaledDistance);
            }
        }
        CHECK_FALSE(original.intersectionDiagnostics.regionArrangementWork
                        .intervalFallback);
        CHECK(translated.intersectionDiagnostics.regionArrangementWork
                  .exactPrimitiveNoding);
        CHECK(rotatedTranslated.intersectionDiagnostics.regionArrangementWork
                  .exactPrimitiveNoding);
        CHECK(reflectedRotatedTranslated.intersectionDiagnostics
                  .regionArrangementWork.exactPrimitiveNoding);
        const auto reference = samples(original, false, false);
        for (const auto &[geometry, inverseRotate, inverseTranslate] :
             {std::tuple{rotated, true, false},
              std::tuple{translated, false, true},
              std::tuple{rotatedTranslated, true, true}}) {
          const auto transformed =
              samples(geometry, inverseRotate, inverseTranslate);
          const double gap = std::max(directedGap(reference, transformed),
                                      directedGap(transformed, reference));
          CAPTURE(inverseRotate);
          CAPTURE(inverseTranslate);
          CAPTURE(gap);
          CHECK(gap < 2.5e-4);
        }
        const auto reflectedReference = samples(reflected, false, false);
        const auto reflectedTransformed =
            samples(reflectedRotatedTranslated, true, true);
        const double reflectedGap =
            std::max(directedGap(reflectedReference, reflectedTransformed),
                     directedGap(reflectedTransformed, reflectedReference));
        CAPTURE(reflectedGap);
        CHECK(reflectedGap < 2.5e-4);
      }
    }
}

TEST_CASE("simple closed mixed-bulge offsets are invariant to the polyline seam",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam]") {
    const std::array<RS_Vector, 4> vertices{{{0, 0}, {10, 0}, {10, 10}, {0, 10}}};
    const std::array<double, 4> bulges{{0.2, 0.0, 0.0, 0.0}};
    const auto cubicAt = [](const std::array<RS_Vector, 4>& controls, const double t) {
        const double u = 1.0 - t;
        return controls[0] * (u * u * u) + controls[1] * (3.0 * u * u * t) +
               controls[2] * (3.0 * u * t * t) + controls[3] * (t * t * t);
    };
    const auto samples = [&](const LC_CurveOffsetGeometryResult& result) {
        std::vector<RS_Vector> points;
        for (const LC_OffsetBranch& branch : result.branches) {
            REQUIRE(branch.closed);
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                for (unsigned step = 0; step < 32; ++step)
                    points.push_back(cubicAt(piece.bezier, static_cast<double>(step) / 32.0));
            }
        }
        return points;
    };
    const auto directedGap = [](const std::vector<RS_Vector>& from,
                                const std::vector<RS_Vector>& to) {
        double maximum = 0.0;
        for (const RS_Vector& point : from) {
            double nearest = std::numeric_limits<double>::infinity();
            for (const RS_Vector& candidate : to)
                nearest = std::min(nearest, point.distanceTo(candidate));
            maximum = std::max(maximum, nearest);
        }
        return maximum;
    };

    std::vector<RS_Vector> reference;
    for (std::size_t seam = 0; seam < vertices.size(); ++seam) {
        auto source = std::make_unique<RS_Polyline>();
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const std::size_t vertex = (seam + i) % vertices.size();
            source->addVertex(vertices[vertex], bulges[vertex]);
        }
        source->setClosed(true);
        source->endPolyline();

        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(*source);
        REQUIRE(sourceGeometry);
        const LC_OffsetSourceDefinition definition{*sourceGeometry, 0.5, 1e-5, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *source);
        REQUIRE(options);
        const auto result = LC_CurveOffset::buildDirectBranches(
            *source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5), *options,
            LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(seam);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(result.branches.empty());
        const auto current = samples(result);
        REQUIRE_FALSE(current.empty());
        if (seam == 0) {
            reference = current;
            continue;
        }
        const double gap = std::max(directedGap(reference, current),
                                    directedGap(current, reference));
        CHECK(gap < 0.01);
    }
}

TEST_CASE("small crossing mixed-bulge topology resolves consistently across the seam",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam]") {
    constexpr double scale = 1e-3;
    const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
    const std::array<double, 4> bulges{{0.0, -0.5, 0.15, 0.0}};
    for (std::size_t seam = 0; seam < vertices.size(); ++seam) {
        auto source = std::make_unique<RS_Polyline>();
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const std::size_t vertex = (seam + i) % vertices.size();
            source->addVertex(vertices[vertex] * scale, bulges[vertex]);
        }
        source->setClosed(true);
        source->endPolyline();
        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(*source);
        REQUIRE(sourceGeometry);
        const double distance = 0.125 * scale;
        const LC_OffsetSourceDefinition definition{*sourceGeometry, -distance, 1e-4, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *source);
        REQUIRE(options);
        const auto result = LC_CurveOffset::buildDirectBranches(
            *source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, distance),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(seam);
        CHECK(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(result.branches.empty());
        CHECK(std::all_of(result.branches.begin(), result.branches.end(),
                          [](const LC_OffsetBranch& branch) { return branch.closed; }));
    }
}

TEST_CASE("small mixed-bulge RegionBoundary survives seam endpoint roundoff",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][self-noding]") {
    constexpr double scale = 1e-3;
    RS_Polyline source;
    source.addVertex({-20 * scale, -10 * scale});
    source.addVertex({20 * scale, 10 * scale});
    source.addVertex({20 * scale, -10 * scale}, -0.5);
    source.addVertex({-20 * scale, 10 * scale}, 0.25);
    source.setClosed(true);
    source.endPolyline();

    const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
    REQUIRE(sourceGeometry);
    const double distance = 0.125 * scale;
    const LC_OffsetSourceDefinition definition{*sourceGeometry, -distance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, distance),
        *options, LC_CurveOffset::makeDirectSourceBudget());
    CAPTURE(result.status, result.intersectionDiagnostics.stage,
            result.intersectionDiagnostics.failureSite, result.intersectionDiagnostics.status,
            result.intersectionDiagnostics.failureDepth, result.intersectionDiagnostics.hasFailureDomain,
            result.intersectionDiagnostics.work.totalBoxPairs);
    CHECK(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    CHECK(std::all_of(result.branches.begin(), result.branches.end(),
                      [](const LC_OffsetBranch& branch) { return branch.closed; }));
}

TEST_CASE("small mixed-bulge seam matrix resolves the former multiple-continuation case",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam]") {
    constexpr double scale = 1e-3;
    const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
    for (const double secondBulge : {0.15, 0.25, 0.35, 0.5}) {
        for (const double ratio : {0.125, 0.25, 0.5, 0.75}) {
            for (const bool erosion : {false, true}) {
                const std::array<double, 4> bulges{{0.0, -0.5, secondBulge, 0.0}};
                RS_Polyline source;
                for (std::size_t i = 0; i < vertices.size(); ++i) {
                    const std::size_t vertex = (3 + i) % vertices.size();
                    source.addVertex(vertices[vertex] * scale, bulges[vertex]);
                }
                source.setClosed(true);
                source.endPolyline();
                const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
                REQUIRE(sourceGeometry);
                const double distance = ratio * scale;
                const LC_OffsetSourceDefinition definition{*sourceGeometry, -distance, 1e-4, false};
                const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
                REQUIRE(options);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(
                        erosion ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right, distance),
                    *options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(secondBulge, ratio, erosion);
                CHECK(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                CHECK(std::all_of(result.branches.begin(), result.branches.end(),
                                  [](const LC_OffsetBranch& branch) { return branch.closed; }));
            }
        }
    }
}

TEST_CASE("ordinary-scale mixed-bulge outcomes are invariant to the polyline seam",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam]") {
    const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
    const auto cubicAt = [](const std::array<RS_Vector, 4>& controls, const double t) {
        const double u = 1.0 - t;
        return controls[0] * (u * u * u) + controls[1] * (3.0 * u * u * t) +
               controls[2] * (3.0 * u * t * t) + controls[3] * (t * t * t);
    };
    struct BranchMeasure {
        double signedArea = 0.0;
        double length = 0.0;
        RS_Vector min{std::numeric_limits<double>::infinity(),
                      std::numeric_limits<double>::infinity()};
        RS_Vector max{-std::numeric_limits<double>::infinity(),
                      -std::numeric_limits<double>::infinity()};
    };
    const auto measureBranches = [&](const LC_CurveOffsetGeometryResult& result) {
        std::vector<BranchMeasure> measures;
        for (const LC_OffsetBranch& branch : result.branches) {
            REQUIRE(branch.closed);
            BranchMeasure measure;
            long double twiceArea = 0.0L;
            RS_Vector previous;
            bool havePrevious = false;
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                for (unsigned step = 0; step <= 32; ++step) {
                    const RS_Vector point = cubicAt(piece.bezier,
                        static_cast<double>(step) / 32.0);
                    measure.min.x = std::min(measure.min.x, point.x);
                    measure.min.y = std::min(measure.min.y, point.y);
                    measure.max.x = std::max(measure.max.x, point.x);
                    measure.max.y = std::max(measure.max.y, point.y);
                    if (havePrevious) {
                        twiceArea += static_cast<long double>(previous.x) * point.y -
                                     static_cast<long double>(previous.y) * point.x;
                        measure.length += previous.distanceTo(point);
                    }
                    previous = point;
                    havePrevious = true;
                }
            }
            REQUIRE(havePrevious);
            const RS_Vector first = cubicAt(branch.cubicPieces.front().bezier, 0.0);
            twiceArea += static_cast<long double>(previous.x) * first.y -
                         static_cast<long double>(previous.y) * first.x;
            measure.length += previous.distanceTo(first);
            measure.signedArea = static_cast<double>(twiceArea / 2.0L);
            measures.push_back(measure);
        }
        std::sort(measures.begin(), measures.end(), [](const BranchMeasure& a,
                                                       const BranchMeasure& b) {
            return a.signedArea < b.signedArea;
        });
        return measures;
    };

    for (const double scale : {1.0, 10.0}) {
        for (const double secondBulge : {0.15, 0.25, 0.35, 0.5}) {
            for (const double ratio : {0.125, 0.25, 0.5, 0.75}) {
                for (const bool erosion : {false, true}) {
                    const std::array<double, 4> bulges{{0.0, -0.5, secondBulge, 0.0}};
                    const double distance = ratio * scale;
                    std::optional<LC_CurveOffsetGeometryResult> reference;
                    std::vector<BranchMeasure> referenceMeasures;
                    for (std::size_t seam = 0; seam < vertices.size(); ++seam) {
                        RS_Polyline source;
                        for (std::size_t i = 0; i < vertices.size(); ++i) {
                            const std::size_t vertex = (seam + i) % vertices.size();
                            source.addVertex(vertices[vertex] * scale, bulges[vertex]);
                        }
                        source.setClosed(true);
                        source.endPolyline();
                        const auto sourceGeometry =
                            LC_OffsetSourceGeometry::captureForGeneration(source);
                        REQUIRE(sourceGeometry);
                        const LC_OffsetSourceDefinition definition{
                            *sourceGeometry, -distance, 1e-4 * scale, false};
                        const auto options =
                            LC_OffsetWorkerTolerance::directOptions(definition, source);
                        REQUIRE(options);
                        const auto result = LC_CurveOffset::buildDirectBranches(
                            source,
                            LC_CurveOffset::makeSideRequest(
                                erosion ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                distance),
                            *options, LC_CurveOffset::makeDirectSourceBudget());
                        CAPTURE(scale, secondBulge, ratio, erosion, seam,
                                static_cast<int>(result.status),
                                static_cast<int>(result.intersectionDiagnostics.stage),
                                static_cast<int>(result.intersectionDiagnostics.failureSite),
                                static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure));

                        if (seam == 0) {
                            reference = result;
                            if (result.status == LC_CurveOffsetStatus::Ok)
                                referenceMeasures = measureBranches(result);
                            continue;
                        }

                        REQUIRE(reference);
                        CHECK(result.status == reference->status);
                        CHECK(result.intersectionDiagnostics.stage ==
                              reference->intersectionDiagnostics.stage);
                        CHECK(result.intersectionDiagnostics.failureSite ==
                              reference->intersectionDiagnostics.failureSite);
                        CHECK(result.intersectionDiagnostics.cycleAssemblyFailure ==
                              reference->intersectionDiagnostics.cycleAssemblyFailure);
                        if (result.status == LC_CurveOffsetStatus::Ok &&
                            reference->status == LC_CurveOffsetStatus::Ok) {
                            REQUIRE(result.branches.size() == reference->branches.size());
                            const auto currentMeasures = measureBranches(result);
                            REQUIRE(currentMeasures.size() == referenceMeasures.size());
                            for (std::size_t i = 0; i < currentMeasures.size(); ++i) {
                                const BranchMeasure& expected = referenceMeasures[i];
                                const BranchMeasure& actual = currentMeasures[i];
                                CAPTURE(i, expected.signedArea, actual.signedArea,
                                        expected.length, actual.length);
                                CHECK(std::abs(expected.signedArea - actual.signedArea) <
                                      0.05 * scale * scale);
                                CHECK(std::abs(expected.length - actual.length) <
                                      0.01 * scale);
                                CHECK(actual.min.distanceTo(expected.min) < 0.01 * scale);
                                CHECK(actual.max.distanceTo(expected.max) < 0.01 * scale);
                            }
                        } else {
                            CHECK(result.branches.empty());
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("transformed mixed-bulge offsets resolve seam endpoint roundoff",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam][transform]") {
    struct Scenario {
        unsigned frame;
        double distance;
        bool erosion;
    };
    const std::array<Scenario, 3> scenarios{{{1u, 1.25, false},
                                             {1u, 1.25, true},
                                             {3u, 5.0, false}}};
    const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
    constexpr double scale = 10.0;

    for (const Scenario& scenario : scenarios) {
        const bool reflected = scenario.frame == 3u;
        const auto transform = [&](RS_Vector point) {
            point.scale(scale);
            if (reflected) point.y = -point.y;
            point.rotate(0.37);
            if (scenario.frame == 3u) point += RS_Vector{1e6, -2e6};
            return point;
        };
        const double orientation = reflected ? -1.0 : 1.0;
        const std::array<double, 4> bulges{{0.0, -0.5 * orientation,
                                            0.15 * orientation, 0.0}};
        std::optional<std::size_t> expectedBranchCount;
        for (std::size_t seam = 0; seam < vertices.size(); ++seam) {
            RS_Polyline source;
            for (std::size_t i = 0; i < vertices.size(); ++i) {
                const std::size_t vertex = (seam + i) % vertices.size();
                source.addVertex(transform(vertices[vertex]), bulges[vertex]);
            }
            source.setClosed(true);
            source.endPolyline();
            const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
            REQUIRE(sourceGeometry);
            const LC_OffsetSourceDefinition definition{
                *sourceGeometry, -scenario.distance, 1e-3, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(
                    scenario.erosion ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                    scenario.distance),
                *options, LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(scenario.frame, scenario.distance, scenario.erosion, seam,
                    static_cast<int>(result.status),
                    static_cast<int>(result.intersectionDiagnostics.stage),
                    static_cast<int>(result.intersectionDiagnostics.failureSite),
                    static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure));
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            CHECK(result.intersectionDiagnostics.failureSite ==
                  LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::None);
            if (!expectedBranchCount) expectedBranchCount = result.branches.size();
            CHECK(result.branches.size() == *expectedBranchCount);
            CHECK(std::all_of(result.branches.begin(), result.branches.end(),
                              [](const LC_OffsetBranch& branch) { return branch.closed; }));
        }
    }
}

TEST_CASE("small rotated mixed-bulge duplicate boundary pieces are seam invariant",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][seam][topology]") {
    constexpr double scale = 1e-3;
    constexpr double distance = 0.125 * scale;
    const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
    const std::array<double, 4> bulges{{0.0, -0.5, 0.15, 0.0}};
    std::size_t expectedBranchCount = 0;
    for (std::size_t seam = 0; seam < vertices.size(); ++seam) {
        RS_Polyline source;
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const std::size_t vertex = (seam + i) % vertices.size();
            RS_Vector point = vertices[vertex] * scale;
            point.rotate(0.37);
            source.addVertex(point, bulges[vertex]);
        }
        source.setClosed(true);
        source.endPolyline();
        const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(source);
        REQUIRE(sourceGeometry);
        const LC_OffsetSourceDefinition definition{
            *sourceGeometry, -distance, 1e-4 * scale, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, distance),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(seam, static_cast<int>(result.status),
                static_cast<int>(result.intersectionDiagnostics.stage),
                static_cast<int>(result.intersectionDiagnostics.failureSite),
                static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure));
        CHECK(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(result.branches.empty());
        CHECK(std::all_of(result.branches.begin(), result.branches.end(),
                          [](const LC_OffsetBranch& branch) { return branch.closed; }));
        if (seam == 0u) {
            expectedBranchCount = result.branches.size();
        } else {
            CHECK(result.branches.size() == expectedBranchCount);
        }
    }
}

TEST_CASE("mixed-bulge region cycles match independent dilation and erosion membership",
          "[lc-offsetcurve][worker-kernel][polyline][mixed-bulge][region-boundary][topology]") {
    const double scale = GENERATE(1e-3, 1.0, 10.0, 1e3);
    const unsigned frame = GENERATE(0u, 1u, 2u, 3u);
    const std::size_t seamStart = scale < 0.01
                                      ? GENERATE(std::size_t{0}, std::size_t{1},
                                                 std::size_t{2}, std::size_t{3})
                                  : (scale == 1.0 || scale == 10.0 || scale == 1e3)
                                      ? GENERATE(std::size_t{0}, std::size_t{1},
                                                 std::size_t{2}, std::size_t{3})
                                      : 0;
    const bool erosion = GENERATE(false, true);
    for (const double secondArcBulge : {0.15, 0.25, 0.35, 0.5}) {
        for (const double baseDistance : {0.125, 0.25, 0.5, 0.75}) {
            const double distance = baseDistance * scale;
            CAPTURE(scale, frame, seamStart, secondArcBulge, distance, erosion);
            const bool reflected = frame == 3u;
            const auto transform = [&](RS_Vector point) {
                point.scale(scale);
                if (reflected) point.y = -point.y;
                if (frame != 0u) point.rotate(0.37);
                if (frame >= 2u) point += RS_Vector{1e6, -2e6};
                return point;
            };
            const double orientation = reflected ? -1.0 : 1.0;
            auto source = std::make_unique<RS_Polyline>();
            const std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
            const std::array<double, 4> bulges{{0.0, -0.5 * orientation,
                                                secondArcBulge * orientation, 0.0}};
            for (std::size_t i = 0; i < vertices.size(); ++i) {
                const std::size_t vertex = (seamStart + i) % vertices.size();
                source->addVertex(transform(vertices[vertex]), bulges[vertex]);
            }
            source->setClosed(true);
            source->endPolyline();

            const auto sourceGeometry = LC_OffsetSourceGeometry::captureForGeneration(*source);
            REQUIRE(sourceGeometry);
            const LC_OffsetSourceDefinition definition{*sourceGeometry, -distance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *source);
            REQUIRE(options);
            REQUIRE(options->mode == LC_CurveOffsetMode::RegionBoundary);
            const auto result =
                LC_CurveOffset::buildDirectBranches(*source, LC_CurveOffset::makeSideRequest(erosion ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right, distance), *options,
                                                    LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(static_cast<int>(result.status),
                    static_cast<int>(result.intersectionDiagnostics.stage),
                    static_cast<int>(result.intersectionDiagnostics.failureSite),
                    static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure),
                    result.intersectionDiagnostics.failureDepth,
                    result.intersectionDiagnostics.cycleAssemblyEndpointGap,
                    result.branches.size(), result.sourceIntersections, result.offsetIntersections,
                    result.removedIntervals,
                    result.intersectionDiagnostics.regionArrangementWork.exactPrimitiveNoding,
                    result.intersectionDiagnostics.regionArrangementWork.intervalFallback,
                    result.intersectionDiagnostics.regionArrangementWork.exact.totalBoxPairs,
                    result.intersectionDiagnostics.regionArrangementWork.exact.generatedItems,
                    result.intersectionDiagnostics.regionArrangementWork.intervalSolver.totalBoxPairs,
                    result.intersectionDiagnostics.regionArrangementWork.intervalSolver.generatedItems);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());

            using Segment = std::array<RS_Vector, 2>;
            std::vector<Segment> sourceSegments;
            std::vector<Segment> outputSegments;
            double minX = std::numeric_limits<double>::infinity();
            double minY = minX;
            double maxX = -minX;
            double maxY = -minX;
            const auto addSourceSegment = [&](const RS_Vector& a, const RS_Vector& b) {
                sourceSegments.push_back({a, b});
                minX = std::min({minX, a.x, b.x});
                minY = std::min({minY, a.y, b.y});
                maxX = std::max({maxX, a.x, b.x});
                maxY = std::max({maxY, a.y, b.y});
            };
            const double pi = std::acos(-1.0);
            for (const RS_Entity* entity : *source) {
                if (const auto* line = dynamic_cast<const RS_Line*>(entity)) {
                    addSourceSegment(line->getStartpoint(), line->getEndpoint());
                }
                else if (const auto* arc = dynamic_cast<const RS_Arc*>(entity)) {
                    const RS_Vector center = arc->getCenter();
                    const RS_Vector start = arc->getStartpoint();
                    const double startAngle = (start - center).angle();
                    const double direction = arc->isReversed() ? -1.0 : 1.0;
                    const double sweep = arc->getAngleLength();
                    const std::size_t steps = static_cast<std::size_t>(std::ceil(sweep / (pi / 128.0)));
                    RS_Vector previous = start;
                    for (std::size_t i = 1; i <= steps; ++i) {
                        const double angle = startAngle + direction * sweep * static_cast<double>(i) / static_cast<double>(steps);
                        const RS_Vector point =
                            i == steps ? arc->getEndpoint() : center + RS_Vector{std::cos(angle), std::sin(angle)} * arc->getRadius();
                        addSourceSegment(previous, point);
                        previous = point;
                    }
                }
            }

            const auto cubicAt = [](const std::array<RS_Vector, 4>& controls, const double t) {
                const double u = 1.0 - t;
                return controls[0] * (u * u * u) + controls[1] * (3.0 * u * u * t) + controls[2] * (3.0 * u * t * t) +
                    controls[3] * (t * t * t);
            };
            for (const auto& branch : result.branches) {
                REQUIRE(branch.closed);
                bool haveStart = false;
                RS_Vector first;
                RS_Vector last;
                for (const auto& piece : branch.cubicPieces) {
                    RS_Vector previous = cubicAt(piece.bezier, 0.0);
                    if (!haveStart) {
                        first = previous;
                        haveStart = true;
                    }
                    for (unsigned i = 1; i <= 48; ++i) {
                        const RS_Vector point = cubicAt(piece.bezier, static_cast<double>(i) / 48.0);
                        outputSegments.push_back({previous, point});
                        previous = point;
                    }
                    last = previous;
                }
                REQUIRE(haveStart);
                if (last.distanceTo(first) > 1e-10)
                    outputSegments.push_back({last, first});
            }

            const auto winding = [](const std::vector<Segment>& segments, const RS_Vector& point) {
                int value = 0;
                for (const Segment& segment : segments) {
                    const RS_Vector& a = segment[0];
                    const RS_Vector& b = segment[1];
                    const double side = (b.x - a.x) * (point.y - a.y) - (point.x - a.x) * (b.y - a.y);
                    if (a.y <= point.y && b.y > point.y && side > 0.0)
                        ++value;
                    else if (a.y > point.y && b.y <= point.y && side < 0.0)
                        --value;
                }
                return value;
            };
            const auto distanceToSegment = [](const RS_Vector& point, const RS_Vector& a, const RS_Vector& b) {
                const RS_Vector axis = b - a;
                const double lengthSquared = axis.squared();
                const double t = lengthSquared > 0.0 ? std::clamp((point - a).dotP(axis) / lengthSquared, 0.0, 1.0) : 0.0;
                return point.distanceTo(a + axis * t);
            };
            const auto sourceBoundaryDistance = [&](const RS_Vector& point) {
                double minimum = std::numeric_limits<double>::infinity();
                for (const RS_Entity* entity : *source) {
                    if (const auto* line = dynamic_cast<const RS_Line*>(entity)) {
                        minimum = std::min(minimum, distanceToSegment(point, line->getStartpoint(), line->getEndpoint()));
                    }
                    else if (const auto* arc = dynamic_cast<const RS_Arc*>(entity)) {
                        const RS_Vector center = arc->getCenter();
                        const RS_Vector radial = point - center;
                        const double startAngle = (arc->getStartpoint() - center).angle();
                        const double direction = arc->isReversed() ? -1.0 : 1.0;
                        double along = std::fmod(direction * (std::atan2(radial.y, radial.x) - startAngle), 2.0 * pi);
                        if (along < 0.0)
                            along += 2.0 * pi;
                        const double radialError = std::abs(radial.magnitude() - arc->getRadius());
                        const double arcDistance = along <= arc->getAngleLength()
                            ? radialError
                            : std::min(point.distanceTo(arc->getStartpoint()), point.distanceTo(arc->getEndpoint()));
                        minimum = std::min(minimum, arcDistance);
                    }
                }
                return minimum;
            };

            std::size_t checked = 0;
            std::size_t insideCount = 0;
            std::size_t outsideCount = 0;
            bool capturedFirstMismatch = false;
            std::string firstMismatchGeometry;
            const double padding = scale * (baseDistance + 4.0);
            const double sampleStep = scale < 0.01 ? 0.5 * scale : 2.0 * scale;
            const double boundaryExclusion = scale < 0.01 ? 0.05 * distance : 0.75 * scale;
            for (double y = minY - padding; y <= maxY + padding; y += sampleStep) {
                for (double x = minX - padding; x <= maxX + padding; x += sampleStep) {
                    const RS_Vector point{x, y};
                    const double boundsRoundoff = 16.0 * std::numeric_limits<double>::epsilon() *
                        std::max({std::abs(x), std::abs(y), std::abs(minX), std::abs(minY),
                                  std::abs(maxX), std::abs(maxY), maxX - minX, maxY - minY});
                    const bool withinSourceBounds = x > minX + boundsRoundoff &&
                        x < maxX - boundsRoundoff && y > minY + boundsRoundoff &&
                        y < maxY - boundsRoundoff;
                    const bool sourceInside = withinSourceBounds && winding(sourceSegments, point) != 0;
                    const double boundaryDistance = sourceBoundaryDistance(point);
                    if (std::abs(boundaryDistance - distance) < boundaryExclusion)
                        continue;
                    const bool expectedInside = erosion
                        ? sourceInside && boundaryDistance > distance
                        : sourceInside || boundaryDistance < distance;
                    const bool actualInside = winding(outputSegments, point) != 0;
                    if (actualInside != expectedInside) {
                        if (!capturedFirstMismatch) {
                            for (std::size_t branchIndex = 0; branchIndex < result.branches.size(); ++branchIndex) {
                                const auto& branch = result.branches[branchIndex];
                                firstMismatchGeometry += " branch " + std::to_string(branchIndex);
                                for (const auto& piece : branch.cubicPieces) {
                                    firstMismatchGeometry += " [";
                                    for (const RS_Vector& control : piece.bezier) {
                                        firstMismatchGeometry += std::to_string(control.x) + "," +
                                            std::to_string(control.y) + ";";
                                    }
                                    firstMismatchGeometry += "]";
                                }
                            }
                            capturedFirstMismatch = true;
                        }
                        CAPTURE(x, y, sourceInside, boundaryDistance, expectedInside, actualInside,
                                sampleStep, boundaryExclusion, boundsRoundoff, withinSourceBounds, minX, minY,
                                maxX, maxY, firstMismatchGeometry);
                        CHECK(actualInside == expectedInside);
                    }
                    else {
                        CHECK(actualInside == expectedInside);
                    }
                    expectedInside ? ++insideCount : ++outsideCount;
                    ++checked;
                }
            }
            CHECK(checked > 300);
            CHECK(insideCount > 0);
            CHECK(outsideCount > 0);
        }
    }
}

TEST_CASE("polyline source validation rejects degenerate and inconsistent chains",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline]") {
    const std::array<LC_OffsetPolylineData, 4> invalidVariants{
        LC_OffsetPolylineData{{0, 0}, {1, 0}, false,
            {RS_LineData{{0, 0}, {0, 0}}, RS_LineData{{0, 0}, {1, 0}}}},
        LC_OffsetPolylineData{{0, 0}, {2, 0}, false,
            {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1.01, 0}, {2, 0}}}},
        LC_OffsetPolylineData{{0, 0}, {2, 0}, false,
            {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1, 0}, {2, 0}},
             RS_LineData{{2, 0}, {2, 0}}}},
        LC_OffsetPolylineData{{0, 0}, {1, 0}, true,
            {RS_LineData{{0, 0}, {1, 0}}}}
    };

    for (const auto& data : invalidVariants) {
        const LC_OffsetSourceGeometry source{data};
        CHECK_FALSE(source.isWellFormed());
        CHECK_FALSE(source.makeEntity());
        const LC_OffsetSourceDefinition definition{source, .25, 1e-4, false};
        CHECK_FALSE(definition.isWellFormed());
    }
}

TEST_CASE("long mixed polyline cache promotion preserves segment order across offset sides",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline]") {
    const double pi = std::acos(-1.0);
    const LC_OffsetPolylineData data{{0, 0}, {-1, 1}, false, {
        RS_LineData{{0, 0}, {2, 0}},
        RS_ArcData{{2, 1}, 1, -pi / 2, 0, false},
        RS_LineData{{3, 1}, {3, 3}},
        RS_ArcData{{2, 3}, 1, 0, pi / 2, false},
        RS_LineData{{2, 4}, {0, 4}},
        RS_ArcData{{0, 3}, 1, pi / 2, pi, false},
        RS_LineData{{-1, 3}, {-1, 1}}
    }};
    const LC_OffsetSourceGeometry source{data};
    REQUIRE(source.isWellFormed());
    for (const double signedDistance : {-.5, -.1, .1, .5}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
        const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
        const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
        const auto& generated = native(generationReply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());

        if (generated.ordinary.size() == 1 &&
            std::holds_alternative<RS_SplineData>(generated.ordinary.front())) {
            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        } else {
            RS_SplineData cache;
            const auto& segment = std::get<req::Segment>(generated.ordinary.front());
            cache.degree = 1;
            cache.controlPoints = {segment.start, segment.end};
            cache.knotslist = {0, 0, 1, 1};
            cache.weights = {1, 1};
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(validated.changed);
        }
    }
}

TEST_CASE("spline and fit-point caches promote on both signed offset sides",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData rationalQuadratic{2, false};
    rationalQuadratic.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    rationalQuadratic.knotslist = {0, 0, 0, 1, 1, 1};
    rationalQuadratic.weights = {1, .7, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 3> sources{
        LC_OffsetSourceGeometry{rationalQuadratic},
        LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{fitPoints}
    };
    for (const auto& source : sources) {
        CAPTURE(static_cast<int>(source.kind()));
        for (const double signedDistance : {-.25, .25}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        }
    }
}

TEST_CASE("repeated fit-point worker caches follow independent exact normals",
          "[lc-offsetcurve][worker-kernel][source-cache][fit-points][repeated][oracle]") {
    const auto profile = [](std::vector<RS_Vector> points) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = std::move(points);
        return data;
    };
    const LC_SplinePointsData adjacentRepeat =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}});
    const LC_SplinePointsData separatedRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}});
    const LC_SplinePointsData twoInteriorRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {2, 0}, {3, 1}});
    const LC_SplinePointsData spacedInteriorRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 2}, {4, 0}, {4, 0}, {5, 1}});
    const LC_SplinePointsData nonAdjacentRepeatedLocation =
        profile({{0, 0}, {1, 1}, {2, 0}, {1, 1}, {3, 2}, {4, 0}});
    std::vector<RS_Vector> reversedRepeatedLocationPoints =
        nonAdjacentRepeatedLocation.splinePoints;
    std::reverse(reversedRepeatedLocationPoints.begin(), reversedRepeatedLocationPoints.end());
    const LC_SplinePointsData reversedNonAdjacentRepeatedLocation =
        profile(std::move(reversedRepeatedLocationPoints));
    std::vector<RS_Vector> reversedSpacedPoints = spacedInteriorRepeats.splinePoints;
    std::reverse(reversedSpacedPoints.begin(), reversedSpacedPoints.end());
    const LC_SplinePointsData reversedSpacedRepeats = profile(std::move(reversedSpacedPoints));
    const LC_SplinePointsData leadingRepeat =
        profile({{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}});
    const LC_SplinePointsData trailingRepeat =
        profile({{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}});
    const LC_SplinePointsData tripleInteriorRepeat =
        profile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}});
    const auto rotatedTranslated = [](LC_SplinePointsData data, const double scale = 1.0) {
        const double angle = 37.0 * std::acos(-1.0) / 180.0;
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        for (RS_Vector& point : data.splinePoints) {
            point = {1e6 + scale * (point.x * cosine - point.y * sine),
                     -2e6 + scale * (point.x * sine + point.y * cosine)};
        }
        return data;
    };
    const std::array<std::pair<LC_SplinePointsData, double>, 16> profiles{{
        {adjacentRepeat, 1.0}, {separatedRepeats, 1.0},
        {twoInteriorRepeats, 1.0}, {spacedInteriorRepeats, 1.0},
        {reversedSpacedRepeats, 1.0},
        {leadingRepeat, 1.0}, {trailingRepeat, 1.0}, {tripleInteriorRepeat, 1.0},
        {rotatedTranslated(adjacentRepeat), 1.0},
        {rotatedTranslated(separatedRepeats), 1.0},
        {rotatedTranslated(spacedInteriorRepeats, 1e-3), 1e-3},
        {rotatedTranslated(reversedSpacedRepeats, 1e-3), 1e-3},
        {nonAdjacentRepeatedLocation, 1.0},
        {reversedNonAdjacentRepeatedLocation, 1.0},
        {rotatedTranslated(nonAdjacentRepeatedLocation, 1e-3), 1e-3},
        {rotatedTranslated(reversedNonAdjacentRepeatedLocation, 1e-3), 1e-3}
    }};
    const auto nearestDistance = [](const RS_Spline& spline, const RS_Vector& point) {
        double start = 0.0;
        double end = 0.0;
        if (!spline.getParameterDomain(start, end)) return RS_MAXDOUBLE;
        const auto at = [&](const double parameter, LC_CurveJet& jet) {
            return spline.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet);
        };
        double best = RS_MAXDOUBLE;
        const auto consider = [&](const double parameter) {
            LC_CurveJet jet;
            if (at(parameter, jet)) best = std::min(best, jet.point.distanceTo(point));
        };
        const auto& knots = spline.getData().knotslist;
        for (std::size_t knot = 0; knot + 1 < knots.size(); ++knot) {
            const double low = std::max(start, knots[knot]);
            const double high = std::min(end, knots[knot + 1]);
            if (!(low < high)) continue;
            consider(low);
            consider(high);
            for (int seed = 0; seed <= 16; ++seed) {
                double parameter = low + (high - low) * static_cast<double>(seed) / 16.0;
                for (int iteration = 0; iteration < 20; ++iteration) {
                    LC_CurveJet jet;
                    if (!at(parameter, jet)) break;
                    const RS_Vector residual = jet.point - point;
                    const double first = RS_Vector::dotP(residual, jet.first);
                    const double second = jet.first.squared() +
                        RS_Vector::dotP(residual, jet.second);
                    if (!std::isfinite(first) || !std::isfinite(second) ||
                        std::abs(second) <= std::numeric_limits<double>::epsilon()) break;
                    const double next = std::clamp(parameter - first / second, low, high);
                    if (std::abs(next - parameter) <= 1e-14 * std::max(1.0, std::abs(parameter))) {
                        parameter = next;
                        break;
                    }
                    parameter = next;
                }
                consider(parameter);
            }
        }
        return best;
    };
    RS_SplineData lineData{3, false};
    lineData.controlPoints = {{0, 0}, {1.0 / 3.0, 0}, {2.0 / 3.0, 0}, {1, 0}};
    lineData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    lineData.weights.assign(4, 1.0);
    RS_Spline lineSpline{nullptr, lineData};
    CHECK(std::abs(nearestDistance(lineSpline, {0.25, 1}) - 1.0) <= 1e-12);
    RS_SplineData quarterCircle{2, false};
    quarterCircle.controlPoints = {{1, 0}, {1, 1}, {0, 1}};
    quarterCircle.knotslist = {0, 0, 0, 1, 1, 1};
    quarterCircle.weights = {1, std::sqrt(0.5), 1};
    RS_Spline circleSpline{nullptr, quarterCircle};
    CHECK(std::abs(nearestDistance(circleSpline, {0, 0}) - 1.0) <= 1e-12);
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePointsData oracleProfile = profiles[profileIndex].first;
        RS_Vector expectedTranslation{0, 0};
        if (profileIndex == 4) {
            expectedTranslation = oracleProfile.splinePoints.front();
            for (RS_Vector& point : oracleProfile.splinePoints) {
                point.x -= expectedTranslation.x;
                point.y -= expectedTranslation.y;
            }
        } else if (profileIndex >= 8) {
            expectedTranslation = oracleProfile.splinePoints.front();
            for (RS_Vector& point : oracleProfile.splinePoints) {
                point.x -= expectedTranslation.x;
                point.y -= expectedTranslation.y;
            }
            for (RS_Vector& point : oracleProfile.controlPoints) {
                point.x -= 1e6;
                point.y += 2e6;
            }
        }
        const LC_OffsetSourceGeometry source{profiles[profileIndex].first};
        const LC_OffsetSourceGeometry oracleSource{oracleProfile};
        auto sourceEntity = oracleSource.makeEntity();
        REQUIRE(sourceEntity);
        const auto* fitPointSource = dynamic_cast<const LC_SplinePoints*>(sourceEntity.get());
        REQUIRE(fitPointSource);
        for (const double baseDistance : {-.5, -.2, .2, .5}) {
            const double signedDistance = baseDistance * profiles[profileIndex].second;
            CAPTURE(baseDistance, signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const LC_OffsetSourceDefinition oracleDefinition{
                oracleSource, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(
                oracleDefinition, *fitPointSource);
            if (profileIndex >= 5 && profileIndex <= 7) {
                REQUIRE(options);
            }
            const req::Request generation{token,
                req::GenerateSource{definition, {}}};
            if (!options) {
                const auto rejectedReply = LC_OffsetWorkerKernel::run(generation);
                const auto& rejected = native(rejectedReply, 7);
                CHECK(rejected.engineStatus != LC_CurveOffsetStatus::Ok);
                CHECK(rejected.ordinaryStatus != result::OrdinaryStatus::Complete);
                CHECK(rejected.ordinary.empty());
                continue;
            }
            const auto reply = LC_OffsetWorkerKernel::run(generation);
            const auto& generated = native(reply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            const auto centeredReply = LC_OffsetWorkerKernel::run(
                {token, req::GenerateSource{oracleDefinition, {}}});
            const auto& centered = native(centeredReply, 7);
            REQUIRE(centered.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(centered.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(centered.ordinary.size() == generated.ordinary.size());
            for (std::size_t branchIndex = 0; branchIndex < generated.ordinary.size(); ++branchIndex) {
                const auto* worldSpline = std::get_if<RS_SplineData>(
                    &generated.ordinary[branchIndex]);
                const auto* centeredSpline = std::get_if<RS_SplineData>(
                    &centered.ordinary[branchIndex]);
                REQUIRE(worldSpline);
                REQUIRE(centeredSpline);
                REQUIRE(worldSpline->controlPoints.size() == centeredSpline->controlPoints.size());
                REQUIRE(worldSpline->knotslist == centeredSpline->knotslist);
                REQUIRE(worldSpline->weights == centeredSpline->weights);
                for (std::size_t pointIndex = 0; pointIndex < worldSpline->controlPoints.size(); ++pointIndex) {
                    CHECK(worldSpline->controlPoints[pointIndex].distanceTo(
                              centeredSpline->controlPoints[pointIndex] + expectedTranslation) < 1e-7);
                }
            }

            const auto geometry = LC_CurveOffset::buildDirectBranches(
                *fitPointSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance > 0.0 ? LC_CurveOffsetSide::Left
                                         : LC_CurveOffsetSide::Right,
                    std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinary.size() == geometry.branches.size());
            std::vector<std::unique_ptr<RS_Spline>> workerSplines;
            workerSplines.reserve(generated.ordinary.size());
            for (const auto& ordinary : generated.ordinary) {
                const auto* data = std::get_if<RS_SplineData>(&ordinary);
                REQUIRE(data);
                workerSplines.push_back(std::make_unique<RS_Spline>(nullptr, *data));
            }

            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const auto cubicPoint = [](const std::array<RS_Vector, 4>& bezier,
                                       const double parameter) {
                const double inverse = 1.0 - parameter;
                return bezier[0] * (inverse * inverse * inverse) +
                       bezier[1] * (3.0 * inverse * inverse * parameter) +
                       bezier[2] * (3.0 * inverse * parameter * parameter) +
                       bezier[3] * (parameter * parameter * parameter);
            };
            const auto arcDeviation = [](const RS_Vector& point,
                                         const LC_OffsetBranchProvenance& provenance) {
                const double radius = std::abs(provenance.signedDistance);
                const double middle = 0.5 * (provenance.sourceT0 + provenance.sourceT1);
                const double half = 0.5 * std::abs(provenance.sourceT1 - provenance.sourceT0);
                const RS_Vector relative = point - provenance.arcCentre;
                double deviation = std::abs(relative.magnitude() - radius);
                const double angle = std::atan2(relative.y, relative.x);
                const double twoPi = 2.0 * std::acos(-1.0);
                const double unwrapped = angle + twoPi * std::round((middle - angle) / twoPi);
                if (std::abs(unwrapped - middle) > half) {
                    const auto endpoint = [&](const double endpointAngle) {
                        return provenance.arcCentre +
                            RS_Vector{std::cos(endpointAngle), std::sin(endpointAngle)} * radius;
                    };
                    deviation = std::max(deviation, std::min(
                        point.distanceTo(endpoint(provenance.sourceT0)),
                        point.distanceTo(endpoint(provenance.sourceT1))));
                }
                return deviation;
            };
            double maximumDeviation = 0.0;
            double maximumWorkerDeviation = 0.0;
            double maximumSourceEvaluationDeviation = 0.0;
            std::size_t samples = 0;
            for (const auto& branch : geometry.branches) {
                for (std::size_t pieceIndex = 0; pieceIndex < branch.cubicPieces.size(); ++pieceIndex) {
                    const auto& piece = branch.cubicPieces[pieceIndex];
                    const double localWidth = piece.localU1 - piece.localU0;
                    REQUIRE(localWidth > 0.0);
                    for (const double fraction : {.2, .5, .8}) {
                        const double localParameter = piece.localU0 + localWidth * fraction;
                        RS_Vector exactOffset;
                        double deviation = 0.0;
                        if (piece.provenance.arcCentre.valid) {
                            const double angle = piece.provenance.sourceT0 +
                                (piece.provenance.sourceT1 - piece.provenance.sourceT0) * fraction;
                            exactOffset = piece.provenance.arcCentre +
                                RS_Vector{std::cos(angle), std::sin(angle)} * std::abs(signedDistance);
                            deviation = arcDeviation(cubicPoint(piece.bezier, localParameter),
                                                     piece.provenance);
                        } else {
                            const double parameter = piece.provenance.sourceT0 +
                                (piece.provenance.sourceT1 - piece.provenance.sourceT0) * fraction;
                            const std::size_t sourceSpan = piece.provenance.sourceSpan;
                            REQUIRE(sourceSpan < fitPointSource->getSegmentCount());
                            LC_SplinePointsSegment sourceSegment;
                            REQUIRE(fitPointSource->tryGetSegment(sourceSpan, sourceSegment));
                            const double sourceLocal = parameter - static_cast<double>(sourceSpan);
                            RS_Vector sourcePoint;
                            RS_Vector sourceTangent;
                            if (sourceSegment.kind == LC_SplinePointsSegment::Kind::Quadratic) {
                                const double inverse = 1.0 - sourceLocal;
                                sourcePoint = sourceSegment.start * (inverse * inverse) +
                                              sourceSegment.control * (2.0 * inverse * sourceLocal) +
                                              sourceSegment.end * (sourceLocal * sourceLocal);
                                sourceTangent =
                                    (sourceSegment.control - sourceSegment.start) * (2.0 * inverse) +
                                    (sourceSegment.end - sourceSegment.control) * (2.0 * sourceLocal);
                            } else if (sourceSegment.kind == LC_SplinePointsSegment::Kind::Line) {
                                sourcePoint = sourceSegment.start * (1.0 - sourceLocal) +
                                              sourceSegment.end * sourceLocal;
                                sourceTangent = sourceSegment.end - sourceSegment.start;
                            } else {
                                FAIL("A repeated fit-point source unexpectedly contains a point segment");
                            }
                            const double speed = sourceTangent.magnitude();
                            REQUIRE(speed > 0.0);
                            const RS_Vector normal{-sourceTangent.y / speed,
                                                   sourceTangent.x / speed};
                            exactOffset = sourcePoint + normal * signedDistance;
                            LC_CurveJet sourceJet;
                            REQUIRE(fitPointSource->tryEvaluateJet(
                                parameter, LC_CurveEvaluationSide::Interior, sourceJet));
                            maximumSourceEvaluationDeviation = std::max(
                                maximumSourceEvaluationDeviation,
                                sourcePoint.distanceTo(sourceJet.point));
                            deviation = cubicPoint(piece.bezier, localParameter)
                                            .distanceTo(exactOffset);
                        }
                        maximumDeviation = std::max(maximumDeviation, deviation);
                        double workerDeviation = RS_MAXDOUBLE;
                        for (const auto& workerSpline : workerSplines) {
                            workerDeviation = std::min(workerDeviation,
                                nearestDistance(*workerSpline, exactOffset + expectedTranslation));
                        }
                        maximumWorkerDeviation = std::max(maximumWorkerDeviation,
                                                          workerDeviation);
                        ++samples;
                    }
                }
            }
            CAPTURE(maximumDeviation, maximumWorkerDeviation,
                    maximumSourceEvaluationDeviation, samples, geometry.branches.size(),
                    generated.ordinary.size(), cache.controlPoints.size(),
                    options->tolerance.requestedGeometry);
            REQUIRE(samples > 0);
            CHECK(maximumSourceEvaluationDeviation <= 1e-10);
            CHECK(maximumDeviation <= options->tolerance.requestedGeometry);
            CHECK(maximumWorkerDeviation <= options->tolerance.requestedGeometry);

            const req::Request validation{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validation);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        }
    }
}

TEST_CASE("nonuniform rational spline knot layouts preserve exact cache validation",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData quadratic{2, false};
    quadratic.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    quadratic.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    quadratic.weights = {1, .6, 1.8, .8, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    cubic.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    cubic.weights = {1, .7, 1.4, .9, 1.6, 1};
    const std::array<LC_OffsetSourceGeometry, 2> sources{
        LC_OffsetSourceGeometry{quadratic}, LC_OffsetSourceGeometry{cubic}};

    for (const auto& source : sources) {
        CAPTURE(static_cast<int>(source.kind()));
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.2, .2}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            if (generated.ordinary.size() == 1 &&
                std::holds_alternative<RS_SplineData>(generated.ordinary.front())) {
                const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
                const req::Request validationRequest{token,
                    req::ValidateSourceCache{cache, definition, {}}};
                const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
                const auto& validated = native(validationReply, 8);
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
            } else {
                const RS_SplineData cache = arcCache();
                const req::Request validationRequest{token,
                    req::ValidateSourceCache{cache, definition, {}}};
                const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
                const auto& validated = native(validationReply, 8);
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
            }
        }
    }
}

TEST_CASE("smooth internal-knot rational spline produces an exact-promotable cache",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, .25}, {3, .25}, {4, 0}};
    rational.knotslist = {0, 0, 0, .5, 1, 1, 1};
    rational.weights = {1, .9, 1.1, 1};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{rational}, .05, 1e-4, false};
    REQUIRE(definition.isWellFormed());

    const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
    const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
    const auto& generated = native(generationReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validationRequest{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
    const auto& validated = native(validationReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
}
