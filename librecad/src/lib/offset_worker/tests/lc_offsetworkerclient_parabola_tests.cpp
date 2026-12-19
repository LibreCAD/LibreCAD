/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Worker client parabola offsets across file lanes.

#include "lc_offsetworkerclient_fixture.h"
#include "lc_offsetfiletestsupport.h"

TEST_CASE("From-four-points parabola offsets retain worker caches across file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-from-four-points");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-6;
    constexpr double angle = 0.37;
    const RS_Vector translation{10.0, -20.0};
    const auto transform = [&](const RS_Vector& point) {
        RS_Vector mapped = point * scale;
        mapped.rotate(angle);
        return mapped + translation;
    };
    std::array<RS_Vector, 3> expectedControls;
    std::transform(controls.begin(), controls.end(), expectedControls.begin(), transform);
    const auto sampleAt = [&](const double t) {
        const double mt = 1.0 - t;
        return transform(controls[0] * (mt * mt) +
                         controls[1] * (2.0 * mt * t) +
                         controls[2] * (t * t));
    };
    std::vector<RS_Vector> samples;
    for (const double t : {0.0, 0.3, 0.7, 1.0})
        samples.push_back(sampleAt(t));
    const std::array<RS_Vector, 3> independentSamples{{
        sampleAt(0.15), sampleAt(0.5), sampleAt(0.85)}};
    const auto candidates = LC_ParabolaData::From4Points(samples);
    REQUIRE_FALSE(candidates.empty());
    const double fitTolerance = 1e-8 * scale;
    const auto candidate = std::find_if(candidates.begin(), candidates.end(), [&](const auto& value) {
        const auto matches = [&](const RS_Vector& sample) {
            return value.fromX(value.findX(sample)).distanceTo(sample) <= fitTolerance;
        };
        if (!value.isValid() || !std::all_of(samples.begin(), samples.end(), matches) ||
            !std::all_of(independentSamples.begin(), independentSamples.end(), matches))
            return false;
        const bool forwardControls = std::equal(value.m_controlPoints.begin(), value.m_controlPoints.end(),
            expectedControls.begin(), [fitTolerance](const RS_Vector& actual, const RS_Vector& expected) {
                return actual.distanceTo(expected) <= fitTolerance;
            });
        const bool reversedControls = std::equal(value.m_controlPoints.begin(), value.m_controlPoints.end(),
            expectedControls.rbegin(), [fitTolerance](const RS_Vector& actual, const RS_Vector& expected) {
                return actual.distanceTo(expected) <= fitTolerance;
            });
        return forwardControls || reversedControls;
    });
    REQUIRE(candidate != candidates.end());

#ifdef DWGSUPPORT
    const QString libreDwgReader = lc::test::findDwgReader();
#endif

    qint64 requestId = 1;
    for (const double signedDistance : {5e-6, -5e-6}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts generatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, generatedReceipts.into(0)));
        rt.until([&] { return generatedReceipts.calls[0] != 0; });
        const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(generated.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
        auto generatedNative = generated.nativeSource(attributes);
        REQUIRE(generatedNative);
        REQUIRE(generatedNative->sourceDefinition());
        CHECK(generatedNative->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(generatedNative->getData(), cache);

        const Req::ValidateSourceCache validation{cache, definition, {}};
        Receipts validatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId + 1), validation}, Client::Mode::Commit,
            validatedReceipts.into(0)));
        rt.until([&] { return validatedReceipts.calls[0] != 0; });
        const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
        auto admitted = validated.nativeValidatedSource(attributes);
        REQUIRE(admitted);
        REQUIRE(admitted->sourceDefinition());
        CHECK(admitted->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(admitted->getData(), cache);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* layer = new RS_Layer("Offset");
        graphic.addLayer(layer);
        admitted->setLayer(layer);
        graphic.addEntity(admitted.release());
        const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
        for (const auto& lane : lc::test::drawingLanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.isDwg())
                continue;
#endif
            const auto path = directory.file(
                std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
            if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                CHECK(std::any_of(objects.begin(), objects.end(), [](const QJsonValue& object) {
                    return object.toObject().value("entity").toString() == "SPLINE";
                }));
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            LC_OffsetCurve* reopenedOffset = nullptr;
            for (RS_Entity* entity : reopened) {
                if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                    continue;
                REQUIRE(reopenedOffset == nullptr);
                reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            REQUIRE(reopenedOffset);
            REQUIRE(reopenedOffset->sourceDefinition());
            CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) == expectedFingerprint);
            const auto* reopenedParabola = std::get_if<LC_ParabolaData>(
                &reopenedOffset->sourceDefinition()->source.value);
            REQUIRE(reopenedParabola);
            for (std::size_t point = 0; point < candidate->m_controlPoints.size(); ++point)
                CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                          candidate->m_controlPoints[point]) <= fitTolerance);
        }
        requestId += 2;
    }
}

TEST_CASE("Near-parallel endpoint-tangent parabola retains its worker cache across file lanes",
          "[lc-offsetcurve][worker-client][parabola][tangent][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    const QString requestedProfile =
        qEnvironmentVariable("LC_OFFSET_CLIENT_PROFILE");
    const QString retainedOutputPath =
        qEnvironmentVariable("LC_OFFSET_ODA_OUTPUT_DIR");
    const std::filesystem::path retainedOutputDirectory =
        retainedOutputPath.isEmpty()
            ? std::filesystem::path{}
            : std::filesystem::path{retainedOutputPath.toStdString()};
    if (!retainedOutputDirectory.empty()) {
        std::error_code error;
        std::filesystem::create_directories(retainedOutputDirectory, error);
        REQUIRE_FALSE(error);
    }
    lc::test::OutputDirectory directory("offset-parabola-near-parallel-tangents");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const RS_Vector frameTranslation{37.0, -19.0};

#ifdef DWGSUPPORT
    const QString libreDwgReader = lc::test::findDwgReader();
#endif
    qint64 requestId = 1;
    const auto rotate = [](const RS_Vector& point) {
        constexpr double angle = 0.41;
        return RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                         std::sin(angle) * point.x + std::cos(angle) * point.y};
    };
    struct Profile {
        std::string name;
        LC_ParabolaData source;
        double scale = 1.0;
        double curvatureRatio = 0.0;
    };
    std::vector<Profile> profiles;
    const std::array<std::pair<const char*, double>, 10> slopeProfiles{{
        {"0.2", 0.2}, {"1e-4", 1e-4}, {"1e-6", 1e-6}, {"1e-8", 1e-8},
        {"1e-9", 1e-9}, {"1e-10", 1e-10}, {"1e-11", 1e-11},
        {"1e-12", 1e-12}, {"1e-13", 1e-13}, {"1e-14", 1e-14}}};
    for (const auto& [name, tangentSlope] : slopeProfiles) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + frameTranslation,
              rotate({10.0, 0.0}) + frameTranslation}},
            {{rotate({1.0, tangentSlope}), rotate({1.0, -tangentSlope})}})});
    }
    const RS_Vector highOrigin{1e9, -2e9};
    const std::array<std::pair<const char*, double>, 14> highOriginSlopeProfiles{{
        {"high-origin-1e-4", 1e-4},
        {"high-origin-1e-5", 1e-5},
        {"high-origin-1e-6", 1e-6},
        {"high-origin-1e-7", 1e-7},
        {"high-origin-1e-8", 1e-8},
        {"high-origin-5e-9", 5e-9},
        {"high-origin-2e-9", 2e-9},
        {"high-origin-1.5e-9", 1.5e-9},
        {"high-origin-1.25e-9", 1.25e-9},
        {"high-origin-1.125e-9", 1.125e-9},
        {"high-origin-1.10625e-9", 1.10625e-9},
        {"high-origin-1.1046875e-9", 1.1046875e-9},
        {"high-origin-1.1044921875e-9", 1.1044921875e-9},
        {"high-origin-1.1044677734375e-9", 1.1044677734375e-9}}};
    for (const auto& [name, tangentSlope] : highOriginSlopeProfiles) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + highOrigin,
              rotate({10.0, 0.0}) + highOrigin}},
            {{rotate({1.0, tangentSlope}), rotate({1.0, -tangentSlope})}})});
    }
    const std::array<std::pair<const char*, RS_Vector>, 2> translatedOrigins{{
        {"origin-1e6", {1e6, -2e6}}, {"origin-1e8", {1e8, -2e8}}}};
    for (const auto& [name, origin] : translatedOrigins) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin, rotate({10.0, 0.0}) + origin}},
            {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}})});
    }
    profiles.push_back({"large-scale-origin-1e12",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.8, 0.6}), rotate({0.6, -0.8})}}), 1e3});
    profiles.push_back({"steep-asymmetric-backtracking-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({-0.6, 0.8}),
             rotate({0.9, -0.4358898943540673})}}), 1e3});
    profiles.push_back({"mirrored-steep-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.8, -0.6}), rotate({0.6, 0.8})}}), 1e3});
    profiles.push_back({"near-vertical-opposing-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.2, 0.9797958971132712}),
             rotate({0.2, -0.9797958971132712})}}), 1e3});
    const std::array<std::pair<const char*, std::array<RS_Vector, 2>>, 6>
        additionalHighOriginLayouts{{
            {"unequal-steep", {{{0.2, 0.9797958971132712},
                                 {0.9, -0.4358898943540673}}}},
            {"oblique", {{{0.6, 0.8}, {0.9, -0.4358898943540673}}}},
            {"shallow-bend", {{{1.0, 0.2}, {0.7, -0.35}}}},
            {"opposite-bend", {{{1.0, -0.4}, {0.8, 0.25}}}},
            {"backtracking-start", {{{-0.2, 0.9797958971132712},
                                      {0.9, -0.4358898943540673}}}},
            {"backtracking-end", {{{0.9, 0.4358898943540673},
                                    {-0.2, -0.9797958971132712}}}},
        }};
    for (const auto& [name, tangents] : additionalHighOriginLayouts) {
        profiles.push_back({std::string{name} + "-origin-1e12-large",
            LC_ParabolaData::FromEndPointsTangents(
                {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
                  rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
                {{rotate(tangents[0]), rotate(tangents[1])}}), 1e3});
    }
    profiles.push_back({"small-scale-translated-origin",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e3, -2e3},
              rotate({1e-3, 0.0}) + RS_Vector{1e3, -2e3}}},
            {{rotate({1.0, 1e-6}), rotate({1.0, -1e-6})}}), 1e-3});
    profiles.push_back({"large-scale-large-origin",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + highOrigin,
              rotate({1e5, 0.0}) + highOrigin}},
            {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}}), 1e3});
    profiles.push_back({"small-scale-1e-8", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({0.0, 0.0}) + frameTranslation,
          rotate({1e-3, 0.0}) + frameTranslation}},
        {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}}), 1e-4});
    profiles.push_back({"large-scale-1e-14", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({0.0, 0.0}) + frameTranslation,
          rotate({1e5, 0.0}) + frameTranslation}},
        {{rotate({1.0, 1e-14}), rotate({1.0, -1e-14})}}), 1e4});
    profiles.push_back({"asymmetric-tangents", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({7.0, -2.0}) + frameTranslation,
          rotate({-5.0, 0.5}) + frameTranslation}},
        {{rotate({-2.0, 9.25}), rotate({-10.0, -6.75})}})});
    profiles.push_back({"asymmetric-tangents-reversed",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({-5.0, 0.5}) + frameTranslation,
              rotate({7.0, -2.0}) + frameTranslation}},
            {{rotate({10.0, 6.75}), rotate({2.0, -9.25})}})});
    const auto steepAsymmetricProfile = [&](const char* name, const double scale,
                                            const RS_Vector& origin) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin,
              rotate({10.0 * scale, 0.0}) + origin}},
            {{rotate({0.8, 0.6}), rotate({0.6, -0.8})}}), scale};
    };
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-small-scale",
                                               1e-3, {1e3, -2e3}));
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-unit-scale",
                                               1.0, frameTranslation));
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-large-scale",
                                               1e3, highOrigin));
    const auto reversedSteepProfile = [&](const char* name, const double scale,
                                          const RS_Vector& origin,
                                          const RS_Vector& firstTangent,
                                          const RS_Vector& secondTangent) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({10.0 * scale, 0.0}) + origin,
              rotate({0.0, 0.0}) + origin}},
            {{rotate(secondTangent) * -1.0, rotate(firstTangent) * -1.0}}), scale};
    };
    for (const auto& [name, scale, origin] : std::array{
             std::tuple{"steep-asymmetric-mirror-reversed-small", 1e-3, RS_Vector{1e3, -2e3}},
             std::tuple{"steep-asymmetric-mirror-reversed-unit", 1.0, frameTranslation},
             std::tuple{"steep-asymmetric-mirror-reversed-large", 1e3, highOrigin}}) {
        profiles.push_back(reversedSteepProfile(
            name, scale, origin, {0.8, -0.6}, {0.6, 0.8}));
    }
    for (const auto& [name, scale, origin] : std::array{
             std::tuple{"steep-asymmetric-unequal-reversed-small", 1e-3, RS_Vector{1e3, -2e3}},
             std::tuple{"steep-asymmetric-unequal-reversed-unit", 1.0, frameTranslation},
             std::tuple{"steep-asymmetric-unequal-reversed-large", 1e3, highOrigin}}) {
        profiles.push_back(reversedSteepProfile(
            name, scale, origin, {0.2, 0.9797958971132712},
            {0.9, -0.4358898943540673}));
    }
    const auto extremeMagnitudeProfile = [&](const char* name, const double scale,
                                             const RS_Vector& origin) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin,
              rotate({10.0 * scale, 0.0}) + origin}},
            {{rotate({8e-151, 6e-151}), rotate({6e149, -8e149})}}), scale};
    };
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-small", 1e-3,
        {1e3, -2e3}));
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-unit", 1.0,
        frameTranslation));
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-large", 1e3,
        highOrigin));
    const auto addCurvatureProfiles = [&](
        const char* layoutName, const RS_Vector& firstTangent,
        const RS_Vector& secondTangent,
        const std::initializer_list<double>& ratios = {0.1, 0.5, 0.9}) {
        struct CurvatureFrame {
            const char* name;
            double scale;
            RS_Vector origin;
        };
        const std::array<CurvatureFrame, 3> curvatureFrames{{
            {"small", 1e-3, {1e3, -2e3}},
            {"unit", 1.0, frameTranslation},
            {"large", 1e3, highOrigin}}};
        for (const CurvatureFrame& frame : curvatureFrames) {
            const std::array<LC_ParabolaData, 2> sources{{
                LC_ParabolaData::FromEndPointsTangents(
                    {{rotate({0.0, 0.0}) + frame.origin,
                      rotate({10.0 * frame.scale, 0.0}) + frame.origin}},
                    {{rotate(firstTangent), rotate(secondTangent)}}),
                LC_ParabolaData::FromEndPointsTangents(
                    {{rotate({10.0 * frame.scale, 0.0}) + frame.origin,
                      rotate({0.0, 0.0}) + frame.origin}},
                    {{rotate(secondTangent) * -1.0,
                      rotate(firstTangent) * -1.0}})}};
            for (const auto& [traversal, source] : std::array{
                     std::pair{"forward", sources[0]},
                     std::pair{"reversed", sources[1]}}) {
                REQUIRE(source.isValid());
                const double vertexRadius =
                    2.0 * source.m_focus.distanceTo(source.m_vertex);
                REQUIRE(std::isfinite(vertexRadius));
                REQUIRE(vertexRadius > 0.0);
                for (const double curvatureRatio : ratios) {
                    const std::string name = std::string{"curvature-"} +
                        traversal + "-" + layoutName + "-" + frame.name +
                        "-ratio-" + std::to_string(curvatureRatio);
                    profiles.push_back({name, source, frame.scale, curvatureRatio});
                }
            }
        }
    };
    addCurvatureProfiles("steep", {0.8, 0.6}, {0.6, -0.8});
    addCurvatureProfiles("mirror", {0.8, -0.6}, {0.6, 0.8});
    addCurvatureProfiles("unequal", {0.2, 0.9797958971132712},
                         {0.9, -0.4358898943540673});
    addCurvatureProfiles("oblique", {0.6, 0.8},
                         {0.9, -0.4358898943540673});
    addCurvatureProfiles("shallow-bend", {1.0, 0.2}, {0.7, -0.35});
    addCurvatureProfiles("near-vertical",
                         {0.2, 0.9797958971132712},
                         {0.2, -0.9797958971132712});
    addCurvatureProfiles("opposite-bend", {1.0, -0.4}, {0.8, 0.25});
    addCurvatureProfiles("backtracking-start",
                         {-0.2, 0.9797958971132712},
                         {0.9, -0.4358898943540673},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("strong-backtracking-start", {-0.6, 0.8},
                         {0.9, -0.4358898943540673},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("backtracking-end", {0.9, 0.4358898943540673},
                         {-0.2, -0.9797958971132712},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("magnitude-ratio", {8e-151, 6e-151},
                         {6e149, -8e149});
    profiles.push_back({"mirrored-tangents",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + frameTranslation,
              rotate({10.0, 0.0}) + frameTranslation}},
            {{rotate({1.0, -0.2}), rotate({1.0, 0.2})}})});
    profiles.push_back({"tiny-tangent-vectors",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e-150, 9.25e-150}),
              rotate({-10e-150, -6.75e-150})}})});
    profiles.push_back({"huge-tangent-vectors",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e150, 9.25e150}),
              rotate({-10e150, -6.75e150})}})});
    profiles.push_back({"first-tangent-tiny-second-huge",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e-150, 9.25e-150}),
              rotate({-10e150, -6.75e150})}})});
    profiles.push_back({"first-tangent-huge-second-tiny",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e150, 9.25e150}),
              rotate({-10e-150, -6.75e-150})}})});
    std::size_t executedProfiles = 0;
    for (const Profile& profile : profiles) {
        if (!requestedProfile.isEmpty() &&
            QString::fromStdString(profile.name) != requestedProfile)
            continue;
        ++executedProfiles;
        CAPTURE(profile.name);
        const LC_ParabolaData& source = profile.source;
        REQUIRE(source.isValid());
        for (const double signedUnitDistance : {0.5, -0.5}) {
            const double signedDistance = profile.curvatureRatio > 0.0
                ? (signedUnitDistance > 0.0 ? 1.0 : -1.0) *
                      profile.curvatureRatio *
                      2.0 * source.m_focus.distanceTo(source.m_vertex)
                : signedUnitDistance * profile.scale;
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{source}, signedDistance,
                1e-4 * profile.scale, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            INFO("engineStatus=" << (result.engineStatus
                                         ? static_cast<int>(*result.engineStatus)
                                         : -1)
                 << " refusal=" << static_cast<int>(result.refusal)
                 << " ordinaryStatus=" << static_cast<int>(result.ordinaryStatus)
                 << " samples=" << result.sampleUnits
                 << " attemptedPieces=" << result.attemptedOutputUsage.cubicPieces
                 << " attemptedEntities=" << result.attemptedOutputUsage.outputEntities
                 << " attemptedDeep=" << result.attemptedOutputUsage.deepEntities);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
            auto generatedNative = generated.nativeSource(attributes);
            REQUIRE(generatedNative);
            REQUIRE(generatedNative->sourceDefinition());
            CHECK(generatedNative->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            exactCache(generatedNative->getData(), cache);
            if (profile.name.rfind("steep-asymmetric-", 0) == 0 ||
                profile.name.rfind("curvature-", 0) == 0) {
                const std::array<RS_Vector, 2> endpoints{
                    source.m_controlPoints.front(), source.m_controlPoints.back()};
                const std::array<RS_Vector, 2> tangents{
                    source.m_controlPoints[1] - source.m_controlPoints[0],
                    source.m_controlPoints[2] - source.m_controlPoints[1]};
                std::array<RS_Vector, 2> expectedOffsetEndpoints;
                for (std::size_t i = 0; i < endpoints.size(); ++i) {
                    const RS_Vector unitTangent = tangents[i].normalized();
                    const RS_Vector leftNormal{-unitTangent.y, unitTangent.x};
                    expectedOffsetEndpoints[i] = endpoints[i] +
                        leftNormal * signedDistance;
                }
                const std::array<RS_Vector, 2> actualOffsetEndpoints{
                    generatedNative->getStartpoint(), generatedNative->getEndpoint()};
                const double coordinateMagnitude = std::max({
                    std::abs(endpoints[0].x), std::abs(endpoints[0].y),
                    std::abs(endpoints[1].x), std::abs(endpoints[1].y),
                    std::abs(signedDistance), 1.0});
                const double endpointTolerance = std::max(
                    1e-4 * profile.scale,
                    128.0 * std::numeric_limits<double>::epsilon() * coordinateMagnitude);
                const double forwardError =
                    actualOffsetEndpoints[0].distanceTo(expectedOffsetEndpoints[0]) +
                    actualOffsetEndpoints[1].distanceTo(expectedOffsetEndpoints[1]);
                const double reverseError =
                    actualOffsetEndpoints[0].distanceTo(expectedOffsetEndpoints[1]) +
                    actualOffsetEndpoints[1].distanceTo(expectedOffsetEndpoints[0]);
                CHECK(std::min(forwardError, reverseError) <= 2.0 * endpointTolerance);
            }

            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
                Client::Mode::Commit, validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->sourceDefinition());
            CHECK(admitted->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            exactCache(admitted->getData(), cache);

            RS_Graphic drawing;
            drawing.initForNewDocument();
            auto* layer = new RS_Layer("Offset");
            drawing.addLayer(layer);
            admitted->setLayer(layer);
            drawing.addEntity(admitted.release());
            const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
            for (const auto& lane : lc::test::drawingLanes) {
#ifndef DWGSUPPORT
                if (lane.isDwg())
                    continue;
#endif
                CAPTURE(lane.extension);
                const auto path = directory.file(
                    std::to_string(requestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(drawing, path, lane.format));
                if (!retainedOutputDirectory.empty() &&
                    (lane.isDwg())) {
                    std::error_code error;
                    std::filesystem::copy_file(
                        path, retainedOutputDirectory / path.filename(),
                        std::filesystem::copy_options::overwrite_existing, error);
                    REQUIRE_FALSE(error);
                }
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                    const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                    const bool hasTypedSourceEed = std::any_of(
                        objects.begin(), objects.end(), [](const QJsonValue& objectValue) {
                            const QJsonObject object = objectValue.toObject();
                            if (object.value("entity").toString() != "SPLINE") return false;
                            bool hasOffsetApp = false;
                            bool hasTypedSourceTag = false;
                            const QJsonArray eed = object.value("eed").toArray();
                            for (const QJsonValue& recordValue : eed) {
                                const QString value = recordValue.toObject().value("value").toString();
                                hasOffsetApp = hasOffsetApp || value == "LC_OFFSET_CURVE";
                                hasTypedSourceTag = hasTypedSourceTag || value == "TYPED_SOURCE";
                            }
                            return hasOffsetApp && hasTypedSourceTag;
                        });
                    CHECK(hasTypedSourceEed);
                }
#endif
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                LC_OffsetCurve* reopenedOffset = nullptr;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                }
                REQUIRE(reopenedOffset);
                REQUIRE(reopenedOffset->sourceDefinition());
                CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
                CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                      expectedFingerprint);
                const auto* reopenedSource = std::get_if<LC_ParabolaData>(
                    &reopenedOffset->sourceDefinition()->source.value);
                REQUIRE(reopenedSource);
                double sourceMagnitude = 1.0;
                for (const RS_Vector& point : source.m_controlPoints)
                    sourceMagnitude = std::max({sourceMagnitude, std::abs(point.x), std::abs(point.y)});
                const double sourceTolerance = std::max(
                    2e-14, 8.0 * std::numeric_limits<double>::epsilon() * sourceMagnitude);
                for (std::size_t i = 0; i < source.m_controlPoints.size(); ++i)
                    CHECK(reopenedSource->m_controlPoints[i].distanceTo(
                              source.m_controlPoints[i]) < sourceTolerance);
            }
            requestId += 2;
        }
    }
    if (!requestedProfile.isEmpty()) CHECK(executedProfiles == 1);
}

TEST_CASE("Every balanced parabola sample permutation survives worker cache validation",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][permutation][persistence][parabola-permutation-persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-permutation-persistence");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr std::array<std::array<double, 4>, 4> layouts{{
        {{0.1, 0.3, 0.7, 0.9}},
        {{0.05, 0.2, 0.65, 0.95}},
        {{0.02, 0.31, 0.68, 0.98}},
        {{0.1, 0.45, 0.46, 0.9}},
    }};
    constexpr std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
    constexpr double scale = 1e-1;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e6, -2e6};
    const auto mapPoint = [&](RS_Vector point) {
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        return mapPoint(controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                        controls[2] * (t * t));
    };
    std::array<RS_Vector, 3> independent;
    std::transform(independentParameters.begin(), independentParameters.end(),
                   independent.begin(), pointAt);
    const double worldMagnitude = std::max(std::abs(translation.x), std::abs(translation.y));
    const double fitTolerance = std::max(
        scale * 1e-7,
        256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
#ifdef DWGSUPPORT
    const QString libreDwgReader = lc::test::findDwgReader();
#endif

    qint64 requestId = 1;
    for (const auto& parameters : layouts) {
        CAPTURE(parameters);
        std::array<RS_Vector, 4> samples;
        std::transform(parameters.begin(), parameters.end(), samples.begin(), pointAt);
        std::array<std::size_t, 4> order{{0, 1, 2, 3}};
        do {
            CAPTURE(order, angle, translation);
            std::vector<RS_Vector> orderedSamples;
            for (const std::size_t index : order)
                orderedSamples.push_back(samples[index]);
            const auto candidates = LC_ParabolaData::From4Points(orderedSamples);
            const auto candidate = std::find_if(
                candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData &value) {
                  if (!value.isValid())
                    return false;
                  const auto fits = [&](const RS_Vector &point) {
                    return value.fromX(value.findX(point)).distanceTo(point) <=
                           fitTolerance;
                  };
                  return std::all_of(samples.begin(), samples.end(), fits) &&
                         std::all_of(independent.begin(), independent.end(),
                                     fits);
                });
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
              CAPTURE(signedDistance);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4,
                  false};
              Receipts generatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generatedReceipts.into(0)));
              rt.until([&] { return generatedReceipts.calls[0] != 0; });
              const auto &generated =
                  completed(generatedReceipts.at(0), requestId, 7);
              const auto &result =
                  std::get<Reply::Native>(generated.reply().result);
              REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
              RS_SplineData cache;
              REQUIRE(
                  LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
              auto native = generated.nativeSource(attributes);
              REQUIRE(native);
              REQUIRE(native->sourceDefinition());
              CHECK(native->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(native->getData(), cache);

              Receipts validatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId + 1),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validatedReceipts.into(0)));
              rt.until([&] { return validatedReceipts.calls[0] != 0; });
              const auto &validated =
                  completed(validatedReceipts.at(0), requestId + 1, 8);
              auto admitted = validated.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());
              CHECK(admitted->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(admitted->getData(), cache);

              RS_Graphic graphic;
              graphic.initForNewDocument();
              auto *layer = new RS_Layer("Offset");
              graphic.addLayer(layer);
              admitted->setLayer(layer);
              graphic.addEntity(admitted.release());
              const auto expectedFingerprint =
                  RS_Spline::geometryFingerprint(cache);
              for (const auto& lane : lc::test::drawingLanes) {
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.isDwg())
                  continue;
#endif
                const auto path = directory.file(std::to_string(requestId) +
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
                  CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                        LC_OffsetSourceGeometry::Kind::Parabola);
                  CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                        signedDistance);
                  CHECK(RS_Spline::geometryFingerprint(
                            reopenedOffset->getData()) == expectedFingerprint);
                  const auto *reopenedParabola = std::get_if<LC_ParabolaData>(
                      &reopenedOffset->sourceDefinition()->source.value);
                  REQUIRE(reopenedParabola);
                  for (std::size_t point = 0;
                       point < candidate->m_controlPoints.size(); ++point)
                    CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                              candidate->m_controlPoints[point]) <=
                          fitTolerance);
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
                        bool hasOffsetApp = false;
                        bool hasTypedSourceTag = false;
                        for (const QJsonValue &recordValue :
                             object.value("eed").toArray()) {
                          const QString value =
                              recordValue.toObject().value("value").toString();
                          hasOffsetApp =
                              hasOffsetApp || value == "LC_OFFSET_CURVE";
                          hasTypedSourceTag =
                              hasTypedSourceTag || value == "TYPED_SOURCE";
                        }
                        return hasOffsetApp && hasTypedSourceTag;
                      }));
                }
#endif
              }
              requestId += 2;
            }
        } while (std::next_permutation(order.begin(), order.end()));
    }
}

TEST_CASE("Every interior parabola sample permutation survives the worker "
          "profile and scale matrix",
          "[lc-offsetcurve][worker-client][parabola][from-four-points]["
          "permutation][matrix][parabola-profile-matrix]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  auto &rt = runtime();
  OwnedClient owned{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

  const std::array<std::array<RS_Vector, 3>, 3> controlProfiles{{
      {{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}},
      {{{-80.0, 40.0}, {15.0, -35.0}, {110.0, 75.0}}},
      {{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}},
  }};
  constexpr std::array<std::array<double, 4>, 4> layouts{{
      {{0.1, 0.3, 0.7, 0.9}},
      {{0.05, 0.2, 0.65, 0.95}},
      {{0.02, 0.31, 0.68, 0.98}},
      {{0.1, 0.45, 0.46, 0.9}},
  }};
  constexpr std::array<double, 4> scales{{1e-3, 1e-2, 1e-1, 1.0}};
  constexpr std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
  constexpr double angle = 0.6435011087932844;
  const std::array<RS_Vector, 2> translations{{{1e6, -2e6}, {1e9, -2e9}}};

  qint64 requestId = 100000;
  for (std::size_t translationIndex = 0; translationIndex < translations.size();
       ++translationIndex) {
    const RS_Vector translation = translations[translationIndex];
    const auto mapPoint = [&](RS_Vector point, const double scale) {
      point *= scale;
      point.rotate(angle);
      return point + translation;
    };
    for (std::size_t profileIndex = 0; profileIndex < controlProfiles.size();
         ++profileIndex) {
      const auto &controls = controlProfiles[profileIndex];
      for (const double scale : scales) {
        CAPTURE(profileIndex, scale, angle, translation);
        const auto pointAt = [&](const double t) {
          const double mt = 1.0 - t;
          return mapPoint(controls[0] * (mt * mt) +
                              controls[1] * (2.0 * mt * t) +
                              controls[2] * (t * t),
                          scale);
        };
        std::array<RS_Vector, 3> independent;
        std::transform(independentParameters.begin(),
                       independentParameters.end(), independent.begin(),
                       pointAt);
        const double worldMagnitude =
            std::max(std::abs(translation.x), std::abs(translation.y));
        const double fitTolerance = std::max(
            scale * 1e-7,
            256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);

        for (std::size_t layoutIndex = 0; layoutIndex < layouts.size();
             ++layoutIndex) {
          const auto &parameters = layouts[layoutIndex];
          CAPTURE(parameters);
          std::array<RS_Vector, 4> samples;
          std::transform(parameters.begin(), parameters.end(), samples.begin(),
                         pointAt);
          std::array<std::size_t, 4> order{{0, 1, 2, 3}};
          const bool allPermutations =
              translationIndex == 0 ||
              (profileIndex == 2 && scale == 1.0 && layoutIndex == 0);
          do {
            CAPTURE(order);
            std::vector<RS_Vector> orderedSamples;
            for (const std::size_t index : order)
              orderedSamples.push_back(samples[index]);
            const auto candidates =
                LC_ParabolaData::From4Points(orderedSamples);
            const auto candidate = std::find_if(
                candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData &value) {
                  if (!value.isValid())
                    return false;
                  const auto fits = [&](const RS_Vector &point) {
                    return value.fromX(value.findX(point)).distanceTo(point) <=
                           fitTolerance;
                  };
                  return std::all_of(samples.begin(), samples.end(), fits) &&
                         std::all_of(independent.begin(), independent.end(),
                                     fits);
                });
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
              CAPTURE(signedDistance);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4,
                  false};
              Receipts generatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generatedReceipts.into(0)));
              rt.until([&] { return generatedReceipts.calls[0] != 0; });
              const auto &generated =
                  completed(generatedReceipts.at(0), requestId, 7);
              const auto &result =
                  std::get<Reply::Native>(generated.reply().result);
              REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
              RS_SplineData cache;
              REQUIRE(
                  LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
              CAPTURE(result.refusal, result.ordinaryStatus, result.engineRuns);
              auto native = generated.nativeSource(attributes);
              if (!native) {
                CHECK(translationIndex == 1);
                CHECK(result.refusal ==
                      LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                CHECK(result.engineRuns == 1);
                requestId += 2;
                continue;
              }
              REQUIRE(native);
              REQUIRE(native->sourceDefinition());
              CHECK(native->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(native->getData(), cache);

              Receipts validatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId + 1),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validatedReceipts.into(0)));
              rt.until([&] { return validatedReceipts.calls[0] != 0; });
              const auto &validated =
                  completed(validatedReceipts.at(0), requestId + 1, 8);
              auto admitted = validated.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());
              CHECK(admitted->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(admitted->getData(), cache);
              requestId += 2;
            }
          } while (allPermutations &&
                   std::next_permutation(order.begin(), order.end()));
        }
      }
    }
  }
}

namespace {
struct ParabolaProfileFrame {
    std::size_t profile;
    double scale;
    double angle;
    RS_Vector translation;
    bool includePersistence{true};
    bool denseEndLayoutOnly{false};
    std::array<double, 4> clusteredLayout{{0.0, 0.98, 0.999, 1.0}};
};

const std::array<ParabolaProfileFrame, 34>& fourPointParabolaFrames() {
    static const std::array<ParabolaProfileFrame, 34> frames{{
        {0, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {0, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {0, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {1, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {1, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {1, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {2, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {2, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {2, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {2, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}},
        {2, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {2, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e9, -2e9}, true, true,
            {{0.1, 0.3, 0.7, 0.9}}},
    }};
    return frames;
}

void checkFourPointParabolaMatrix(lc::test::OutputDirectory* directory) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<std::array<RS_Vector, 3>, 3> controlProfiles{{
        {{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}},
        {{{-80.0, 40.0}, {15.0, -35.0}, {110.0, 75.0}}},
        {{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}},
    }};
    const std::array<std::array<double, 4>, 3> layouts{{
        {{0.0, 0.001, 0.02, 1.0}},
        {{0.0, 0.9, 0.99, 1.0}},
        {{0.0, 0.98, 0.999, 1.0}},
    }};
#ifdef DWGSUPPORT
    const QString libreDwgReader = directory ? lc::test::findDwgReader() : QString{};
#endif

    qint64 requestId = 1;
    for (const auto& frame : fourPointParabolaFrames()) {
        if (directory && !frame.includePersistence)
            continue;
        const std::size_t profileIndex = frame.profile;
        const double scale = frame.scale;
        CAPTURE(profileIndex, scale, frame.angle, frame.translation);
        const auto& controls = controlProfiles[profileIndex];
        const auto transform = [&](const RS_Vector& point) {
            RS_Vector mapped = point * scale;
            mapped.rotate(frame.angle);
            return mapped + frame.translation;
        };
        const auto pointAt = [&](const double t) {
            const double mt = 1.0 - t;
            return transform(controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                             controls[2] * (t * t));
        };
        const std::array<RS_Vector, 3> independent{{pointAt(0.15), pointAt(0.5), pointAt(0.85)}};
        const double worldMagnitude = std::max({std::abs(frame.translation.x),
                                                std::abs(frame.translation.y), scale});
        const double fitTolerance = std::max(
            scale * 1e-7, 256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
        auto frameLayouts = std::vector<std::array<double, 4>>(layouts.begin(), layouts.end());
        if (frame.denseEndLayoutOnly)
            frameLayouts = {frame.clusteredLayout};
        if (frame.denseEndLayoutOnly && frame.clusteredLayout[1] == 0.98) {
            frameLayouts.push_back({{0.05, 0.2, 0.65, 0.95}});
            frameLayouts.push_back({{0.1, 0.3, 0.7, 0.9}});
            if (!directory) {
                frameLayouts.push_back({{0.02, 0.31, 0.68, 0.98}});
                frameLayouts.push_back({{0.1, 0.45, 0.46, 0.9}});
            }
        }
        if (!frame.denseEndLayoutOnly && (scale == 1e-6 || scale == 1.0 || scale == 1e6))
            frameLayouts.push_back({{0.0, 0.95, 0.995, 1.0}});
        for (const auto& layout : frameLayouts) {
            CAPTURE(layout);
            std::vector<RS_Vector> samples;
            for (const double t : layout)
                samples.push_back(pointAt(t));
            if (layout[0] == 0.1 && layout[1] == 0.3 &&
                layout[2] == 0.7 && layout[3] == 0.9)
                std::reverse(samples.begin(), samples.end());
            const auto candidates = LC_ParabolaData::From4Points(samples);
            auto candidate = std::find_if(candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData& value) {
                    if (!value.isValid())
                        return false;
                    const auto matches = [&](const RS_Vector& point) {
                        return value.fromX(value.findX(point)).distanceTo(point) <= fitTolerance;
                    };
                    return std::all_of(samples.begin(), samples.end(), matches) &&
                           std::all_of(independent.begin(), independent.end(), matches);
                });
            if (candidate == candidates.end() &&
                frame.angle == 0.6435011087932844 &&
                frame.translation.x == 1e6 && frame.translation.y == -2e6 &&
                layout[1] >= 0.95) {
                CHECK(candidate == candidates.end());
                candidate = std::find_if(candidates.begin(), candidates.end(),
                    [&](const LC_ParabolaData& value) {
                        if (!value.isValid())
                            return false;
                        return std::all_of(samples.begin(), samples.end(),
                            [&](const RS_Vector& point) {
                                return value.fromX(value.findX(point)).distanceTo(point) <=
                                       fitTolerance;
                            });
                    });
            }
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
                CAPTURE(signedDistance);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
                Receipts generatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId), Req::GenerateSource{definition, {}}},
                    Client::Mode::Commit, generatedReceipts.into(0)));
                rt.until([&] { return generatedReceipts.calls[0] != 0; });
                const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
                const auto& result = std::get<Reply::Native>(generated.reply().result);
                REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
                auto native = generated.nativeSource(attributes);
                REQUIRE(native);
                REQUIRE(native->sourceDefinition());
                CHECK(native->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                exactCache(native->getData(), cache);

                if (!directory) {
                    Receipts validatedReceipts;
                    REQUIRE(owned.get().submit(
                        {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
                        Client::Mode::Commit, validatedReceipts.into(0)));
                    rt.until([&] { return validatedReceipts.calls[0] != 0; });
                    const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
                    auto admitted = validated.nativeValidatedSource(attributes);
                    REQUIRE(admitted);
                    REQUIRE(admitted->sourceDefinition());
                    CHECK(admitted->sourceDefinition()->source.kind() ==
                          LC_OffsetSourceGeometry::Kind::Parabola);
                    exactCache(admitted->getData(), cache);
                    requestId += 2;
                    continue;
                }

                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                native->setLayer(layer);
                graphic.addEntity(native.release());
                const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
                for (const auto& lane : lc::test::drawingLanes) {
                    CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                    if (lane.isDwg())
                        continue;
#endif
                    const auto path = directory->file(
                        std::to_string(requestId) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                    for (int pass = 0; pass < 2; ++pass) {
                        RS_Graphic reopened;
                        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                        LC_OffsetCurve* reopenedOffset = nullptr;
                        for (RS_Entity* entity : reopened) {
                            if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                                continue;
                            REQUIRE(reopenedOffset == nullptr);
                            reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                        }
                        REQUIRE(reopenedOffset);
                        REQUIRE(reopenedOffset->sourceDefinition());
                        CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                              LC_OffsetSourceGeometry::Kind::Parabola);
                        CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
                        CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                              expectedFingerprint);
                        const auto* reopenedParabola = std::get_if<LC_ParabolaData>(
                            &reopenedOffset->sourceDefinition()->source.value);
                        REQUIRE(reopenedParabola);
                        for (std::size_t point = 0; point < candidate->m_controlPoints.size(); ++point)
                            CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                                      candidate->m_controlPoints[point]) <= fitTolerance);
                        if (pass == 0)
                            REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
                    }
#ifdef DWGSUPPORT
                    if (!libreDwgReader.isEmpty() && lane.isDwg()) {
                        const QJsonArray objects = lc::test::readDwgObjects(libreDwgReader, path);
                        CHECK(std::any_of(objects.begin(), objects.end(), [](const QJsonValue& object) {
                            return object.toObject().value("entity").toString() == "SPLINE";
                        }));
                    }
#endif
                }
                requestId += 2;
            }
        }
    }
}
} // namespace

TEST_CASE("Four-point parabola reconstruction matrix survives worker cache validation",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][matrix]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    checkFourPointParabolaMatrix(nullptr);
}

TEST_CASE("High-origin small-scale four-point parabola survives worker and file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][high-origin][small-scale][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-high-origin-small-scale");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-3;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e6, -2e6};
    const double worldMagnitude = std::max(std::abs(translation.x),
                                           std::abs(translation.y));
    const double fitTolerance = std::max(scale * 1e-7,
        256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
    const double independentTolerance = 2.0 * fitTolerance;
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        RS_Vector point = controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                          controls[2] * (t * t);
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const std::array<double, 4> sampleParameters{{0.05, 0.2, 0.65, 0.95}};
    std::vector<RS_Vector> samples;
    for (const double t : sampleParameters)
        samples.push_back(pointAt(t));
    const std::array<RS_Vector, 3> independent{{pointAt(0.15), pointAt(0.5), pointAt(0.85)}};
    const auto candidates = LC_ParabolaData::From4Points(samples);
    const auto candidate = std::find_if(
        candidates.cbegin(), candidates.cend(), [&](const LC_ParabolaData& value) {
            if (!value.isValid())
                return false;
            const auto errorAt = [&](const RS_Vector& point) {
                return value.fromX(value.findX(point)).distanceTo(point);
            };
            return std::all_of(samples.cbegin(), samples.cend(), [&](const RS_Vector& point) {
                       return errorAt(point) <= fitTolerance;
                   }) &&
                   std::all_of(independent.cbegin(), independent.cend(),
                       [&](const RS_Vector& point) {
                           return errorAt(point) <= independentTolerance;
                       });
        });
    REQUIRE(candidate != candidates.cend());

    qint64 requestId = 1;
    for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
        CAPTURE(signedDistance, fitTolerance);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts generatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, generatedReceipts.into(0)));
        rt.until([&] { return generatedReceipts.calls[0] != 0; });
        const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
        const auto& generatedResult = std::get<Reply::Native>(generated.reply().result);
        REQUIRE(generatedResult.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generatedResult.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generatedResult.ordinary, cache));
        auto native = generated.nativeSource(attributes);
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(native->getData(), cache);

        Receipts validatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
            Client::Mode::Commit, validatedReceipts.into(0)));
        rt.until([&] { return validatedReceipts.calls[0] != 0; });
        const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
        auto admitted = validated.nativeValidatedSource(attributes);
        REQUIRE(admitted);
        REQUIRE(admitted->sourceDefinition());
        CHECK(admitted->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(admitted->getData(), cache);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        admitted->setLayer(graphic.getActiveLayer());
        graphic.addEntity(admitted.release());
        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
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
                LC_OffsetCurve* reopenedOffset = nullptr;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                }
                REQUIRE(reopenedOffset);
                REQUIRE(reopenedOffset->sourceDefinition());
                const auto& reopenedDefinition = *reopenedOffset->sourceDefinition();
                CHECK(reopenedDefinition.source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                CHECK(reopenedDefinition.signedDistance == signedDistance);
                CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) == fingerprint);
                const auto* reopenedParabola =
                    std::get_if<LC_ParabolaData>(&reopenedDefinition.source.value);
                REQUIRE(reopenedParabola);
                for (std::size_t i = 0; i < candidate->m_controlPoints.size(); ++i)
                    CHECK(reopenedParabola->m_controlPoints[i].distanceTo(
                              candidate->m_controlPoints[i]) <= independentTolerance);
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        requestId += 2;
    }
}

TEST_CASE("High-origin small-scale parabola worker refuses cache promotion",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][high-origin][cache-refusal]") {
    lc::test::QuietLog quiet;
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-3;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e12, -2e12};
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        RS_Vector point = controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                          controls[2] * (t * t);
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const std::array<double, 4> sampleParameters{{0.05, 0.2, 0.65, 0.95}};
    std::vector<RS_Vector> samples;
    for (const double t : sampleParameters)
        samples.push_back(pointAt(t));
    const auto candidates = LC_ParabolaData::From4Points(samples);
    const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
        [&](const LC_ParabolaData& value) {
            if (!value.isValid()) return false;
            return std::all_of(samples.cbegin(), samples.cend(), [&](const RS_Vector& point) {
                return value.fromX(value.findX(point)).distanceTo(point) < 0.01;
            });
        });
    REQUIRE(candidate != candidates.cend());

    qint64 requestId = 1;
    for (const double signedDistance : {0.005, -0.005}) {
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts receipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& generated = std::get<Reply::Native>(completion.reply().result);
        CHECK(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        CHECK_FALSE(generated.curve);
        CHECK_FALSE(generated.changed);
        REQUIRE_FALSE(generated.ordinary.empty());
        RS_SplineData cache;
        CHECK(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        RS_Spline checked{nullptr, cache};
        CHECK(checked.validate());
        auto sourceEntity = definition.source.makeEntity();
        REQUIRE(sourceEntity);
        CHECK_FALSE(LC_OffsetWorkerTolerance::directOptions(definition, *sourceEntity).has_value());
        const auto* worldParabola = std::get_if<LC_ParabolaData>(&definition.source.value);
        REQUIRE(worldParabola);
        auto localPoints = worldParabola->m_controlPoints;
        const RS_Vector localOrigin = localPoints.front();
        for (RS_Vector& point : localPoints) point -= localOrigin;
        const LC_ParabolaData localParabolaData{localPoints};
        LC_Parabola localParabola{nullptr, localParabolaData};
        const LC_OffsetSourceDefinition localDefinition{
            LC_OffsetSourceGeometry{localParabolaData}, signedDistance, 1e-4, false};
        CHECK(LC_OffsetWorkerTolerance::directOptions(localDefinition, localParabola).has_value());
        CHECK_FALSE(completion.nativeSource(attributes));
        requestId++;
    }
}

TEST_CASE("Four-point parabola matrix retains typed sources across file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][matrix][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-matrix-persistence");
    checkFourPointParabolaMatrix(&directory);
}
