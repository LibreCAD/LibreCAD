/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Translated polyline caches and refused partial branches through DXF and DWG import.

#include "lc_offsetcurve_cacheimport_fixture.h"

TEST_CASE("scaled translated polyline caches persist through staged DXF and DWG import",
          "[lc-offsetcurve][import-session][typed-source][polyline][precision][combined]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-polyline-translated-import");
    namespace xd = LC_OffsetCurveXData;
    namespace values = LC_OffsetWorkerRequest::Values;
    namespace req = LC_OffsetWorkerRequest;
    namespace result = LC_OffsetWorkerResult;

    const double pi = std::acos(-1.0);
    RS_Polyline mixedBulgeEntity;
    mixedBulgeEntity.addVertex({0, 0}, 0.2);
    mixedBulgeEntity.addVertex({8, 0}, -0.2);
    mixedBulgeEntity.addVertex({8, 6});
    mixedBulgeEntity.addVertex({0, 6});
    mixedBulgeEntity.setClosed(true);
    mixedBulgeEntity.endPolyline();
    const auto mixedBulgeSource = LC_OffsetSourceGeometry::capture(mixedBulgeEntity);
    REQUIRE(mixedBulgeSource);
    REQUIRE(mixedBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    RS_Polyline majorMinorBulgeEntity;
    majorMinorBulgeEntity.addVertex({0, 0}, 2.0);
    majorMinorBulgeEntity.addVertex({10, 0}, -0.2);
    majorMinorBulgeEntity.addVertex({10, 10});
    majorMinorBulgeEntity.addVertex({0, 10});
    majorMinorBulgeEntity.setClosed(true);
    majorMinorBulgeEntity.endPolyline();
    const auto majorMinorBulgeSource = LC_OffsetSourceGeometry::capture(majorMinorBulgeEntity);
    REQUIRE(majorMinorBulgeSource);
    REQUIRE(majorMinorBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& majorMinorBulgeData =
        std::get<LC_OffsetPolylineData>(majorMinorBulgeSource->value);
    REQUIRE(majorMinorBulgeData.closed);
    REQUIRE(majorMinorBulgeData.segments.size() == 4);
    const auto* positiveMajorArc =
        std::get_if<RS_ArcData>(&majorMinorBulgeData.segments[0]);
    const auto* negativeMinorArc =
        std::get_if<RS_ArcData>(&majorMinorBulgeData.segments[1]);
    REQUIRE(positiveMajorArc);
    REQUIRE(negativeMinorArc);
    const auto directedSweep = [](const RS_ArcData& arc) {
        double sweep = arc.angle2 - arc.angle1;
        if (arc.reversed && sweep > 0.0) sweep -= 2.0 * std::acos(-1.0);
        if (!arc.reversed && sweep < 0.0) sweep += 2.0 * std::acos(-1.0);
        return sweep;
    };
    CHECK(directedSweep(*positiveMajorArc) > std::acos(-1.0));
    CHECK(directedSweep(*negativeMinorArc) < 0.0);
    CHECK(std::abs(directedSweep(*negativeMinorArc)) < std::acos(-1.0));
    CHECK(std::holds_alternative<RS_LineData>(majorMinorBulgeData.segments[2]));
    CHECK(std::holds_alternative<RS_LineData>(majorMinorBulgeData.segments[3]));
    RS_Polyline reversedMajorMinorBulgeEntity;
    reversedMajorMinorBulgeEntity.addVertex({0, 0});
    reversedMajorMinorBulgeEntity.addVertex({0, 10});
    reversedMajorMinorBulgeEntity.addVertex({10, 10}, 0.2);
    reversedMajorMinorBulgeEntity.addVertex({10, 0}, -2.0);
    reversedMajorMinorBulgeEntity.setClosed(true);
    reversedMajorMinorBulgeEntity.endPolyline();
    const auto reversedMajorMinorBulgeSource =
        LC_OffsetSourceGeometry::capture(reversedMajorMinorBulgeEntity);
    REQUIRE(reversedMajorMinorBulgeSource);
    REQUIRE(reversedMajorMinorBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& reversedMajorMinorBulgeData =
        std::get<LC_OffsetPolylineData>(reversedMajorMinorBulgeSource->value);
    REQUIRE(reversedMajorMinorBulgeData.closed);
    REQUIRE(reversedMajorMinorBulgeData.segments.size() == 4);
    CHECK(std::holds_alternative<RS_LineData>(reversedMajorMinorBulgeData.segments[0]));
    CHECK(std::holds_alternative<RS_LineData>(reversedMajorMinorBulgeData.segments[1]));
    const auto* reversedPositiveMinorArc =
        std::get_if<RS_ArcData>(&reversedMajorMinorBulgeData.segments[2]);
    const auto* reversedNegativeMajorArc =
        std::get_if<RS_ArcData>(&reversedMajorMinorBulgeData.segments[3]);
    REQUIRE(reversedPositiveMinorArc);
    REQUIRE(reversedNegativeMajorArc);
    CHECK(directedSweep(*reversedPositiveMinorArc) > 0.0);
    CHECK(std::abs(directedSweep(*reversedPositiveMinorArc)) < std::acos(-1.0));
    CHECK(directedSweep(*reversedNegativeMajorArc) < -std::acos(-1.0));
    RS_Polyline rejectedClosedOppositeMajorBulges;
    rejectedClosedOppositeMajorBulges.addVertex({0, 0}, 2.0);
    rejectedClosedOppositeMajorBulges.addVertex({10, 0});
    rejectedClosedOppositeMajorBulges.addVertex({10, 100}, -2.0);
    rejectedClosedOppositeMajorBulges.addVertex({0, 100});
    rejectedClosedOppositeMajorBulges.setClosed(true);
    rejectedClosedOppositeMajorBulges.endPolyline();
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(rejectedClosedOppositeMajorBulges));
    RS_Polyline oppositeMajorBulgesEntity;
    oppositeMajorBulgesEntity.addVertex({0, 0}, 2.0);
    oppositeMajorBulgesEntity.addVertex({10, 0});
    oppositeMajorBulgesEntity.addVertex({100, 100}, -2.0);
    oppositeMajorBulgesEntity.addVertex({110, 100});
    oppositeMajorBulgesEntity.addVertex({110, -100});
    oppositeMajorBulgesEntity.endPolyline();
    const auto oppositeMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(oppositeMajorBulgesEntity);
    REQUIRE(oppositeMajorBulgesSource);
    REQUIRE(oppositeMajorBulgesSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& oppositeMajorBulgesData =
        std::get<LC_OffsetPolylineData>(oppositeMajorBulgesSource->value);
    CHECK_FALSE(oppositeMajorBulgesData.closed);
    REQUIRE(oppositeMajorBulgesData.segments.size() == 4);
    const auto* firstPositiveMajor =
        std::get_if<RS_ArcData>(&oppositeMajorBulgesData.segments[0]);
    const auto* secondNegativeMajor =
        std::get_if<RS_ArcData>(&oppositeMajorBulgesData.segments[2]);
    REQUIRE(firstPositiveMajor);
    REQUIRE(secondNegativeMajor);
    CHECK(directedSweep(*firstPositiveMajor) > std::acos(-1.0));
    CHECK(directedSweep(*secondNegativeMajor) < -std::acos(-1.0));
    CHECK(firstPositiveMajor->center.distanceTo({5, -3.75}) < 1e-12);
    CHECK(secondNegativeMajor->center.distanceTo({105, 103.75}) < 1e-12);
    CHECK(firstPositiveMajor->radius == Catch::Approx(6.25));
    CHECK(secondNegativeMajor->radius == Catch::Approx(6.25));
    CHECK(std::holds_alternative<RS_LineData>(oppositeMajorBulgesData.segments[1]));
    CHECK(std::holds_alternative<RS_LineData>(oppositeMajorBulgesData.segments[3]));
    RS_Polyline unequalMajorBulgesEntity;
    unequalMajorBulgesEntity.addVertex({0, 0}, 3.0);
    unequalMajorBulgesEntity.addVertex({10, 0});
    unequalMajorBulgesEntity.addVertex({100, 100}, -2.0);
    unequalMajorBulgesEntity.addVertex({110, 100});
    unequalMajorBulgesEntity.addVertex({110, -100});
    unequalMajorBulgesEntity.endPolyline();
    const auto unequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(unequalMajorBulgesEntity);
    REQUIRE(unequalMajorBulgesSource);
    const auto& unequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(unequalMajorBulgesSource->value);
    CHECK_FALSE(unequalMajorBulgesData.closed);
    REQUIRE(unequalMajorBulgesData.segments.size() == 4);
    const auto* positiveLargerMajor =
        std::get_if<RS_ArcData>(&unequalMajorBulgesData.segments[0]);
    const auto* negativeMajor =
        std::get_if<RS_ArcData>(&unequalMajorBulgesData.segments[2]);
    REQUIRE(positiveLargerMajor);
    REQUIRE(negativeMajor);
    CHECK(directedSweep(*positiveLargerMajor) > std::acos(-1.0));
    CHECK(directedSweep(*negativeMajor) < -std::acos(-1.0));
    CHECK(positiveLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(positiveLargerMajor->center.y == Catch::Approx(-80.0 / 12.0));
    CHECK(positiveLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    RS_Polyline reversedUnequalMajorBulgesEntity;
    reversedUnequalMajorBulgesEntity.addVertex({110, -100});
    reversedUnequalMajorBulgesEntity.addVertex({110, 100}, 2.0);
    reversedUnequalMajorBulgesEntity.addVertex({100, 100});
    reversedUnequalMajorBulgesEntity.addVertex({10, 0}, -3.0);
    reversedUnequalMajorBulgesEntity.addVertex({0, 0});
    reversedUnequalMajorBulgesEntity.endPolyline();
    const auto reversedUnequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(reversedUnequalMajorBulgesEntity);
    REQUIRE(reversedUnequalMajorBulgesSource);
    const auto& reversedUnequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(reversedUnequalMajorBulgesSource->value);
    CHECK_FALSE(reversedUnequalMajorBulgesData.closed);
    REQUIRE(reversedUnequalMajorBulgesData.segments.size() == 4);
    CHECK(std::holds_alternative<RS_LineData>(reversedUnequalMajorBulgesData.segments[0]));
    const auto* reversedPositiveMajor =
        std::get_if<RS_ArcData>(&reversedUnequalMajorBulgesData.segments[1]);
    CHECK(std::holds_alternative<RS_LineData>(reversedUnequalMajorBulgesData.segments[2]));
    const auto* reversedNegativeLargerMajor =
        std::get_if<RS_ArcData>(&reversedUnequalMajorBulgesData.segments[3]);
    REQUIRE(reversedPositiveMajor);
    REQUIRE(reversedNegativeLargerMajor);
    CHECK(directedSweep(*reversedPositiveMajor) > std::acos(-1.0));
    CHECK(directedSweep(*reversedNegativeLargerMajor) < -std::acos(-1.0));
    CHECK(reversedPositiveMajor->center.x == Catch::Approx(105.0));
    CHECK(reversedPositiveMajor->center.y == Catch::Approx(103.75));
    CHECK(reversedPositiveMajor->radius == Catch::Approx(6.25));
    CHECK(reversedNegativeLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(reversedNegativeLargerMajor->center.y == Catch::Approx(-80.0 / 12.0));
    CHECK(reversedNegativeLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    RS_Polyline reflectedUnequalMajorBulgesEntity;
    reflectedUnequalMajorBulgesEntity.addVertex({0, 0}, -3.0);
    reflectedUnequalMajorBulgesEntity.addVertex({10, 0});
    reflectedUnequalMajorBulgesEntity.addVertex({100, -100}, 2.0);
    reflectedUnequalMajorBulgesEntity.addVertex({110, -100});
    reflectedUnequalMajorBulgesEntity.addVertex({110, 100});
    reflectedUnequalMajorBulgesEntity.endPolyline();
    const auto reflectedUnequalMajorBulgesSource =
        LC_OffsetSourceGeometry::capture(reflectedUnequalMajorBulgesEntity);
    REQUIRE(reflectedUnequalMajorBulgesSource);
    const auto& reflectedUnequalMajorBulgesData =
        std::get<LC_OffsetPolylineData>(reflectedUnequalMajorBulgesSource->value);
    CHECK_FALSE(reflectedUnequalMajorBulgesData.closed);
    REQUIRE(reflectedUnequalMajorBulgesData.segments.size() == 4);
    const auto* negativeLargerMajor =
        std::get_if<RS_ArcData>(&reflectedUnequalMajorBulgesData.segments[0]);
    const auto* reflectedPositiveMajor =
        std::get_if<RS_ArcData>(&reflectedUnequalMajorBulgesData.segments[2]);
    REQUIRE(negativeLargerMajor);
    REQUIRE(reflectedPositiveMajor);
    CHECK(directedSweep(*negativeLargerMajor) < -std::acos(-1.0));
    CHECK(directedSweep(*reflectedPositiveMajor) > std::acos(-1.0));
    CHECK(negativeLargerMajor->center.x == Catch::Approx(5.0));
    CHECK(negativeLargerMajor->center.y == Catch::Approx(80.0 / 12.0));
    CHECK(negativeLargerMajor->radius == Catch::Approx(100.0 / 12.0));
    CHECK(reflectedPositiveMajor->center.x == Catch::Approx(105.0));
    CHECK(reflectedPositiveMajor->center.y == Catch::Approx(-103.75));
    CHECK(reflectedPositiveMajor->radius == Catch::Approx(6.25));
    const std::array<LC_OffsetPolylineData, 12> variants{{
        {{0, 0}, {2, 2}, false,
         {RS_ArcData{{1, 0}, 1, pi, 0, false}, RS_LineData{{2, 0}, {2, 2}}}},
        {{2, 2}, {0, 0}, false,
         {RS_LineData{{2, 2}, {2, 0}}, RS_ArcData{{1, 0}, 1, 0, pi, true}}},
        {{0, 0}, {0, 0}, true,
         {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
          RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}},
        {{2, 0}, {2, 0}, true,
         {RS_ArcData{{0, 0}, 2, 0, pi / 2, false},
          RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
          RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
          RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}},
        std::get<LC_OffsetPolylineData>(mixedBulgeSource->value),
        majorMinorBulgeData,
        reversedMajorMinorBulgeData,
        oppositeMajorBulgesData,
        unequalMajorBulgesData,
        reversedUnequalMajorBulgesData,
        reflectedUnequalMajorBulgesData,
        LC_OffsetPolylineData{{1, 0}, {1, 0}, true,
            {RS_LineData{{1, 0}, {12, 0}},
             RS_ArcData{{12, 2}, 2, 3 * pi / 2.0, 2 * pi, false},
             RS_LineData{{14, 2}, {14, 8.25}},
             RS_ArcData{{13.25, 8.25}, 0.75, 0, pi / 2.0, false},
             RS_LineData{{13.25, 9}, {1.5, 9}},
             RS_ArcData{{1.5, 7.5}, 1.5, pi / 2.0, pi, false},
             RS_LineData{{0, 7.5}, {0, 1}},
             RS_ArcData{{1, 1}, 1, pi, 3 * pi / 2.0, false}}}}};
    constexpr std::array<double, 4> scales{1e-3, 1.0, 1e3, 1e4};
    constexpr std::array<double, 2> translationRatios{1e4, 1e6};
    constexpr std::array<double, 4> normalizedDistances{-.25, -.1, .1, .25};

    LC_OffsetWorkerClient worker;
    qint64 nextRequestId = 1;
    const auto transform = [](LC_OffsetPolylineData data, const double scale,
                              const RS_Vector& translation) {
        const auto point = [&](RS_Vector& value) {
            value.x = value.x * scale + translation.x;
            value.y = value.y * scale + translation.y;
            value.z *= scale;
        };
        point(data.startpoint);
        point(data.endpoint);
        for (auto& segment : data.segments) {
            std::visit([&](auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, RS_LineData>) {
                    point(value.startpoint);
                    point(value.endpoint);
                } else {
                    point(value.center);
                    value.radius *= scale;
                }
            }, segment);
        }
        return data;
    };
    const auto sameBranchGeometry = [&](const req::Cutter& centered,
                                        const req::Cutter& translated,
                                        const RS_Vector& translation,
                                        const double tolerance) {
        if (centered.index() != translated.index()) return false;
        RS_Spline centeredSpline{nullptr, asSpline(centered)};
        RS_Spline translatedSpline{nullptr, asSpline(translated)};
        double centeredFirst = 0.0, centeredLast = 0.0;
        double translatedFirst = 0.0, translatedLast = 0.0;
        if (!centeredSpline.validate() || !translatedSpline.validate() ||
            !centeredSpline.getParameterDomain(centeredFirst, centeredLast) ||
            !translatedSpline.getParameterDomain(translatedFirst, translatedLast)) return false;
        constexpr std::size_t intervals = 4096;
        const auto sampleByLength = [&](const RS_Spline& spline, const double first,
                                        const double last)
            -> std::optional<std::array<RS_Vector, 513>> {
            std::array<double, intervals + 1> parameters{};
            std::array<double, intervals + 1> lengths{};
            std::array<RS_Vector, intervals + 1> points{};
            for (std::size_t i = 0; i <= intervals; ++i) {
                const double fraction = static_cast<double>(i) /
                    static_cast<double>(intervals);
                parameters[i] = first + (last - first) * fraction;
                const auto point = spline.getPointAt(parameters[i]);
                if (!point.valid) return std::nullopt;
                points[i] = {point.x, point.y};
                if (i > 0) lengths[i] = lengths[i - 1] + std::hypot(
                    points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
            }
            if (!(lengths.back() > 0.0) || !std::isfinite(lengths.back())) return std::nullopt;
            std::array<RS_Vector, 513> samples{};
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const double target = lengths.back() * static_cast<double>(i) /
                    static_cast<double>(samples.size() - 1);
                const auto upper = std::lower_bound(lengths.begin(), lengths.end(), target);
                const std::size_t high = static_cast<std::size_t>(upper - lengths.begin());
                if (high == 0) {
                    samples[i] = points.front();
                    continue;
                }
                const std::size_t low = high - 1;
                const double span = lengths[high] - lengths[low];
                const double ratio = span > 0.0 ? (target - lengths[low]) / span : 0.0;
                const double parameter = parameters[low] +
                    (parameters[high] - parameters[low]) * ratio;
                const auto point = spline.getPointAt(parameter);
                if (!point.valid) return std::nullopt;
                samples[i] = {point.x, point.y};
            }
            return samples;
        };
        const auto centeredSamples = sampleByLength(centeredSpline, centeredFirst, centeredLast);
        const auto translatedSamples = sampleByLength(
            translatedSpline, translatedFirst, translatedLast);
        if (!centeredSamples || !translatedSamples) return false;
        auto translatedLocal = *translatedSamples;
        for (RS_Vector& point : translatedLocal) {
            point.x -= translation.x;
            point.y -= translation.y;
        }
        const auto directedDistance = [](const auto& points, const auto& polyline) {
            double maximum = 0.0;
            for (const RS_Vector& point : points) {
                double nearest = std::numeric_limits<double>::infinity();
                for (std::size_t i = 1; i < polyline.size(); ++i) {
                    const RS_Vector start = polyline[i - 1];
                    const RS_Vector delta = polyline[i] - start;
                    const double lengthSquared = delta.x * delta.x + delta.y * delta.y;
                    const double fraction = lengthSquared > 0.0
                        ? std::clamp(((point.x - start.x) * delta.x +
                                      (point.y - start.y) * delta.y) / lengthSquared,
                                     0.0, 1.0)
                        : 0.0;
                    const double dx = point.x - (start.x + fraction * delta.x);
                    const double dy = point.y - (start.y + fraction * delta.y);
                    nearest = std::min(nearest, std::hypot(dx, dy));
                }
                maximum = std::max(maximum, nearest);
            }
            return maximum;
        };
        return std::max(directedDistance(*centeredSamples, translatedLocal),
                        directedDistance(translatedLocal, *centeredSamples)) <= 4.0 * tolerance;
    };

    std::size_t cells = 0;
    std::size_t generationRefusedCells = 0;
    std::size_t cacheRefusedCells = 0;
    std::size_t admittedCells = 0;
    std::size_t importedFiles = 0;
    std::size_t promotedFiles = 0;
    std::size_t fallbackFiles = 0;
    std::size_t partialCarrierCells = 0;
    for (std::size_t variant = 0; variant < variants.size(); ++variant) {
        for (const double scale : scales) {
            for (const double ratio : translationRatios) {
                const RS_Vector translation{ratio * scale, -ratio * scale};
                const LC_OffsetSourceGeometry centeredSource{
                    transform(variants[variant], scale, {})};
                const LC_OffsetSourceGeometry translatedSource{
                    transform(variants[variant], scale, translation)};
                REQUIRE(centeredSource.isWellFormed());
                REQUIRE(translatedSource.isWellFormed());
                for (const double normalizedDistance : normalizedDistances) {
                    ++cells;
                    CAPTURE(variant, scale, ratio, normalizedDistance);
                    const LC_OffsetSourceDefinition centeredDefinition{
                        centeredSource, normalizedDistance * scale, 1e-4, false};
                    const LC_OffsetSourceDefinition definition{
                        translatedSource, normalizedDistance * scale, 1e-4, false};
                    const auto centeredCompletion = runImportWorker(worker, {
                        {nextRequestId++, 1, 1, 1},
                        req::GenerateSource{centeredDefinition, {}}});
                    const auto& centeredReply = centeredCompletion->reply();
                    REQUIRE(centeredReply.failure == result::Failure::None);
                    REQUIRE(centeredReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(centeredReply.result));
                    const auto& centered = std::get<result::Native>(centeredReply.result);
                    const auto centeredEntity = centeredSource.makeEntity();
                    REQUIRE(centeredEntity);
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(
                        centeredDefinition, *centeredEntity);
                    REQUIRE(centeredOptions);
                    const auto sourceEntity = translatedSource.makeEntity();
                    REQUIRE(sourceEntity);
                    const auto sourceOptions = LC_OffsetWorkerTolerance::directOptions(
                        definition, *sourceEntity);
                    REQUIRE(sourceOptions);
                    const auto generatedCompletion = runImportWorker(worker, {
                        {nextRequestId++, 1, 1, 1}, req::GenerateSource{definition, {}}});
                    const auto& generatedReply = generatedCompletion->reply();
                    REQUIRE(generatedReply.failure == result::Failure::None);
                    REQUIRE(generatedReply.operation == 7);
                    REQUIRE(std::holds_alternative<result::Native>(generatedReply.result));
                    const auto& generated = std::get<result::Native>(generatedReply.result);
                    INFO("centered engine=" << (centered.engineStatus
                             ? static_cast<int>(*centered.engineStatus) : -1)
                         << " ordinary=" << static_cast<int>(centered.ordinaryStatus)
                         << " refusal=" << static_cast<int>(centered.refusal)
                         << " items=" << centered.ordinary.size()
                         << "; translated engine=" << (generated.engineStatus
                             ? static_cast<int>(*generated.engineStatus) : -1)
                         << " ordinary=" << static_cast<int>(generated.ordinaryStatus)
                         << " refusal=" << static_cast<int>(generated.refusal)
                         << " items=" << generated.ordinary.size());
                    CHECK(centered.engineStatus == generated.engineStatus);
                    CHECK(centered.ordinaryStatus == generated.ordinaryStatus);
                    CHECK(centered.ordinary.size() == generated.ordinary.size());
                    REQUIRE(centered.ordinary.size() == generated.ordinary.size());
                    std::vector<bool> matchedBranches(generated.ordinary.size(), false);
                    for (const auto& centeredBranch : centered.ordinary) {
                        bool matched = false;
                        for (std::size_t branch = 0; branch < generated.ordinary.size(); ++branch) {
                            if (matchedBranches[branch]) continue;
                            if (!sameBranchGeometry(centeredBranch, generated.ordinary[branch],
                                    translation, std::max(centeredOptions->tolerance.requestedGeometry,
                                        sourceOptions->tolerance.requestedGeometry))) continue;
                            matchedBranches[branch] = true;
                            matched = true;
                            break;
                        }
                        CHECK(matched);
                    }
                    if (generated.engineStatus != LC_CurveOffsetStatus::Ok ||
                        generated.ordinaryStatus != result::OrdinaryStatus::Complete ||
                        generated.ordinary.empty()) {
                        CHECK(generated.ordinary.empty());
                        CHECK_FALSE(generated.changed);
                        ++generationRefusedCells;
                        continue;
                    }

                    for (const auto& item : centered.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validationCompletion = runImportWorker(worker, {
                            {nextRequestId++, 1, 1, 1},
                            req::ValidateSourceCache{cache, centeredDefinition, {}}});
                        const auto& validationReply = validationCompletion->reply();
                        REQUIRE(validationReply.failure == result::Failure::None);
                        REQUIRE(validationReply.operation == 8);
                        REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                        const auto& validation =
                            std::get<result::Native>(validationReply.result);
                        if (centered.ordinary.size() == 1) {
                            REQUIRE(validation.refusal == LC_OffsetCurveRefusal::None);
                            REQUIRE(validation.changed);
                        } else {
                            CHECK(validation.refusal ==
                                  LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(validation.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }

                    bool admitted = false;
                    for (const auto& item : generated.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validationCompletion = runImportWorker(worker, {
                            {nextRequestId++, 1, 1, 1},
                            req::ValidateSourceCache{cache, definition, {}}});
                        const auto& validationReply = validationCompletion->reply();
                        REQUIRE(validationReply.failure == result::Failure::None);
                        REQUIRE(validationReply.operation == 8);
                        REQUIRE(std::holds_alternative<result::Native>(validationReply.result));
                        const auto& validation = std::get<result::Native>(validationReply.result);
                        if (generated.ordinary.size() == 1) {
                            REQUIRE(validation.refusal == LC_OffsetCurveRefusal::None);
                            REQUIRE(validation.changed);
                            admitted = true;
                        } else {
                            CHECK(validation.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(validation.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }
                    const bool partialCarrier = !admitted && generated.ordinary.size() > 1;
                    if (!admitted && !partialCarrier) {
                        ++cacheRefusedCells;
                        continue;
                    }
                    if (admitted) ++admittedCells;
                    else {
                        ++cacheRefusedCells;
                        ++partialCarrierCells;
                    }

                    const auto cache = asSpline(generated.ordinary.front());
                    RS_Spline expectedSpline{nullptr, cache};
                    REQUIRE(expectedSpline.validate());
                    const auto expectedSource = values::encodeSourceDefinition(definition);
                    REQUIRE(expectedSource);
                    for (const auto& format : cacheFormats) {
#ifndef DWGSUPPORT
                        if (format.dwg) continue;
#endif
                        const auto encoding = cacheEncoding(format.dwg, format.version == DRW::AC1015);
                        const auto carrier = typedSplineCarrier(cache, definition, encoding);
                        const auto input = directory.file(std::to_string(variant) + "-" +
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
                        CHECK((native != nullptr) == admitted);
                        CHECK((native == nullptr) == !admitted);
                        CHECK(outcome.admitted == (admitted ? 1u : 0u));
                        CHECK(outcome.downgraded == (admitted ? 0u : 1u));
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
                        CHECK(RS_Spline::geometryFingerprint(importedSpline->getData()) ==
                              RS_Spline::geometryFingerprint(cache));
                        double first = 0.0, last = 0.0;
                        double importedFirst = 0.0, importedLast = 0.0;
                        REQUIRE(expectedSpline.getParameterDomain(first, last));
                        REQUIRE(importedSpline->getParameterDomain(importedFirst, importedLast));
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double fraction = static_cast<double>(sample) / 128.0;
                            const auto expected = expectedSpline.getPointAt(first + (last - first) * fraction);
                            const auto actual = importedSpline->getPointAt(
                                importedFirst + (importedLast - importedFirst) * fraction);
                            REQUIRE(expected.valid);
                            REQUIRE(actual.valid);
                            const double coordinateMagnitude = std::max(
                                std::abs(expected.x), std::abs(expected.y));
                            const double coordinateUlp = std::nextafter(
                                coordinateMagnitude, std::numeric_limits<double>::infinity()) -
                                coordinateMagnitude;
                            CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <=
                                  4.0 * sourceOptions->tolerance.requestedGeometry +
                                  64.0 * coordinateUlp);
                        }
                        ++importedFiles;
                    }
                }
            }
        }
    }

    CHECK(cells == variants.size() * scales.size() * translationRatios.size() *
          normalizedDistances.size());
    CHECK(generationRefusedCells + cacheRefusedCells + admittedCells == cells);
#ifndef DWGSUPPORT
    CHECK(importedFiles == (admittedCells + partialCarrierCells) * 3);
    CHECK(promotedFiles == admittedCells * 3);
    CHECK(fallbackFiles == partialCarrierCells * 3);
#else
    CHECK(importedFiles == (admittedCells + partialCarrierCells) * cacheFormats.size());
    CHECK(promotedFiles == admittedCells * cacheFormats.size());
    CHECK(fallbackFiles == partialCarrierCells * cacheFormats.size());
#endif
    CHECK(promotedFiles + fallbackFiles == importedFiles);
}
