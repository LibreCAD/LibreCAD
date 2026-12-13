/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trims of typed offset sources through document actions and file lanes: hyperbolas, rational splines and polylines.

#include "lc_offsetcurve_source_actions_persistence_fixture.h"

TEST_CASE("bounded hyperbola source trims through document actions and file lanes",
          "[lc-offsetcurve][source-action][hyperbola][trim-action][persistence]"
          "[offset-trim-profile-hyperbola]") {
    const bool leftBranch = GENERATE(false, true);
    const bool reversedParameters = GENERATE(false, true);
    const bool veryHighOrigin = qEnvironmentVariableIsSet("LC_OFFSET_HYPERBOLA_VERY_HIGH_ORIGIN");
    const bool trimTwo = veryHighOrigin || qEnvironmentVariableIsSet("LC_OFFSET_HYPERBOLA_TRIM_TWO");
    const bool highOrigin = veryHighOrigin ||
        qEnvironmentVariableIsSet("LC_OFFSET_HYPERBOLA_HIGH_ORIGIN");
    const double ratio = veryHighOrigin ? GENERATE(0.25, 0.5, 0.75) : GENERATE(0.25, 0.75);
    double sourceScale = veryHighOrigin ? 1e6 : 1e5;
    if (!highOrigin) sourceScale = GENERATE(0.25, 1.0, 4.0);
    const double signedDistance = GENERATE(-0.25, 0.25) * sourceScale;
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const std::array formats{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018};
    const int formatIndex = static_cast<int>(
        std::find(formats.begin(), formats.end(), format) - formats.begin());
    const int profileIndex = (leftBranch ? 10 : 0) +
        (reversedParameters ? 5 : 0) + formatIndex;
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_HYPERBOLA_PROFILE");
    bool profileValid = true;
    const int requestedProfile = pinProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_HYPERBOLA_PROFILE", &profileValid)
        : 0;
    if (pinProfile && profileValid && requestedProfile >= 0 && requestedProfile < 20 &&
        profileIndex != requestedProfile) return;
    REQUIRE(profileValid);
    REQUIRE((!pinProfile || (requestedProfile >= 0 && requestedProfile < 20)));
    CAPTURE(profileIndex);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    const RS_Vector origin = veryHighOrigin ? RS_Vector{1e13, -2e13}
        : highOrigin ? RS_Vector{1e12, -2e12} : RS_Vector{0, 0};
    CAPTURE(highOrigin, leftBranch, reversedParameters, ratio, sourceScale, signedDistance,
            static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const double zoom = 20.0 / sourceScale;
    view.getViewPort()->setOffsetAndFactor(
        qRound(200.0 - origin.x * zoom), qRound(200.0 - origin.y * zoom), zoom);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic, std::abs(signedDistance), signedDistance < 0.0,
                          veryHighOrigin);
    const RS_Vector majorAxis{std::cos(0.37), std::sin(0.37)};
    const LC_OffsetSourceGeometry expectedSource{LC_HyperbolaData{
        origin, majorAxis * (8.0 * sourceScale), ratio,
        reversedParameters ? 1.1 : -0.9, reversedParameters ? -0.9 : 1.1,
        leftBranch}};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = dynamic_cast<LC_Hyperbola*>(sourceOwner.get());
    REQUIRE(source);
    source->setLayer(graphic.findLayer("0"));
    const RS_Vector sourcePick = source->getPrimaryVertex();
    REQUIRE(sourcePick.valid);
    graphic.addEntity(source);
    sourceOwner.release();
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(expectedSource);
    REQUIRE(expectedEncoding);

    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::BoundedHyperbola);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    CHECK(target->isDeleted());

    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::BoundedHyperbola);
    CHECK(replacement->sourceDefinition()->signedDistance == signedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source) == expectedEncoding);
    const auto cacheBeforeTrim = RS_Spline::geometryFingerprint(replacement->getData());

    const RS_Vector minorAxis{-majorAxis.y, majorAxis.x};
    const RS_Vector cutterCenter = origin +
        majorAxis * (leftBranch ? -9.5 : 9.5) * sourceScale;
    const RS_Vector cutterHalfLength = minorAxis * (20.0 * sourceScale);
    auto* cutter = new RS_Line(&graphic, cutterCenter - cutterHalfLength,
                               cutterCenter + cutterHalfLength);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);

    double cacheStart = 0.0;
    double cacheEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
    const RS_Vector targetPick = replacement->getPointAt(cacheStart + 0.5 * (cacheEnd - cacheStart));
    REQUIRE(targetPick.valid);
    const auto prepared = LC_OffsetCacheTrim::prepare(
        replacement->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount,
            prepared.fragments.size());
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount == 2);
    REQUIRE(prepared.fragments.size() == 2);
    std::vector<std::uint64_t> expectedFragments;
    for (const auto& fragment : prepared.fragments)
        expectedFragments.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedFragments.begin(), expectedFragments.end());

    graphic.getSelection()->clear();
    graphic.select(QList<RS_Entity*>{replacement}, true);
    TrimActionProbe trimAction(&context, trimTwo);
    trimAction.init(0);
    mouse(trimAction, view, cutterCenter, true);
    mouse(trimAction, view, targetPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trimAction.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    CHECK_FALSE(trimAction.pending());
    CHECK(replacement->isDeleted());
    CHECK(cutter->isDeleted() == trimTwo);

    const auto collectFragments = [](const RS_Graphic& drawing) {
        std::vector<std::uint64_t> fingerprints;
        for (const auto* entity : drawing) {
            if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            if (spline) fingerprints.push_back(RS_Spline::geometryFingerprint(spline->getData()));
        }
        std::sort(fingerprints.begin(), fingerprints.end());
        return fingerprints;
    };
    CHECK(collectFragments(graphic) == expectedFragments);
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) == cacheBeforeTrim);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    CHECK(cutter->isDeleted() == trimTwo);
    CHECK(collectFragments(graphic) == expectedFragments);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("hyperbola-trim-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    CHECK(collectFragments(reopened) == expectedFragments);
    if (dwg) {
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
        if (!libreDwgReader.isEmpty()) {
            for (const auto* entity : reopened) {
                if (entity->rtti() != RS2::EntitySpline) continue;
                const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                REQUIRE(spline);
                checkLibreDwgSpline(libreDwgReader, output, spline->getData());
                break;
            }
        }
    }
}

TEST_CASE("partial eccentric ellipse source trims through document actions and file lanes",
          "[lc-offsetcurve][source-action][ellipse][partial][trim-action][persistence]") {
    const bool reversed = GENERATE(false, true);
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    CAPTURE(reversed, static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 20.0);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic);
    constexpr double axisAngle = 0.37;
    constexpr double majorRadius = 8.0;
    constexpr double ratio = 0.25;
    const LC_OffsetSourceGeometry expectedSource{RS_EllipseData{
        {0, 0}, {majorRadius * std::cos(axisAngle), majorRadius * std::sin(axisAngle)},
        ratio, reversed ? 1.1 : -1.1, reversed ? -1.1 : 1.1, reversed}};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = dynamic_cast<RS_Ellipse*>(sourceOwner.get());
    REQUIRE(source);
    source->setLayer(graphic.findLayer("0"));
    const RS_Vector sourcePick = source->getMajorPoint();
    REQUIRE(sourcePick.valid);
    graphic.addEntity(source);
    sourceOwner.release();

    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Ellipse);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    CHECK(target->isDeleted());

    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->hasEditableDefinition());
    CHECK(replacement->definition().distance == 0.25);
    const auto& actualBasis = replacement->definition().basis;
    const auto& expectedBasis = source->getData();
    CHECK(actualBasis.center == expectedBasis.center);
    CHECK(actualBasis.majorP == expectedBasis.majorP);
    CHECK(actualBasis.ratio == expectedBasis.ratio);
    CHECK(std::abs(std::remainder(actualBasis.angle1 - expectedBasis.angle1,
                                  2.0 * M_PI)) < 1e-12);
    CHECK(std::abs(std::remainder(actualBasis.angle2 - expectedBasis.angle2,
                                  2.0 * M_PI)) < 1e-12);
    CHECK(actualBasis.reversed == expectedBasis.reversed);
    const auto cacheBeforeTrim = RS_Spline::geometryFingerprint(replacement->getData());

    const RS_Vector majorAxis{std::cos(axisAngle), std::sin(axisAngle)};
    const RS_Vector minorAxis{-majorAxis.y, majorAxis.x};
    const RS_Vector cutterCenter = majorAxis * 7.0;
    const RS_Vector cutterHalfLength = minorAxis * 20.0;
    auto* cutter = new RS_Line(&graphic, cutterCenter - cutterHalfLength,
                               cutterCenter + cutterHalfLength);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);

    double cacheStart = 0.0;
    double cacheEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
    const RS_Vector targetPick = replacement->getPointAt(cacheStart + 0.5 * (cacheEnd - cacheStart));
    REQUIRE(targetPick.valid);
    const auto prepared = LC_OffsetCacheTrim::prepare(
        replacement->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount,
            prepared.fragments.size());
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount == 2);
    REQUIRE(prepared.fragments.size() == 2);
    std::vector<std::uint64_t> expectedFragments;
    for (const auto& fragment : prepared.fragments)
        expectedFragments.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedFragments.begin(), expectedFragments.end());

    graphic.getSelection()->clear();
    graphic.select(QList<RS_Entity*>{replacement}, true);
    TrimActionProbe trimAction(&context);
    trimAction.init(0);
    mouse(trimAction, view, cutterCenter, true);
    mouse(trimAction, view, targetPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trimAction.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    CHECK_FALSE(trimAction.pending());
    CHECK(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());

    const auto collectFragments = [](const RS_Graphic& drawing) {
        std::vector<std::uint64_t> fingerprints;
        for (const auto* entity : drawing) {
            if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            if (spline) fingerprints.push_back(RS_Spline::geometryFingerprint(spline->getData()));
        }
        std::sort(fingerprints.begin(), fingerprints.end());
        return fingerprints;
    };
    CHECK(collectFragments(graphic) == expectedFragments);
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) == cacheBeforeTrim);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    CHECK(collectFragments(graphic) == expectedFragments);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("partial-ellipse-trim-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    CHECK(collectFragments(reopened) == expectedFragments);
    if (dwg) {
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
        if (!libreDwgReader.isEmpty()) {
            for (const auto* entity : reopened) {
                if (entity->rtti() != RS2::EntitySpline) continue;
                const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                REQUIRE(spline);
                checkLibreDwgSpline(libreDwgReader, output, spline->getData());
                break;
            }
        }
    }
}

TEST_CASE("rational high-degree splines trim through document actions and file lanes",
          "[lc-offsetcurve][source-action][spline][high-degree][interior-knot][trim-action][persistence]"
          "[offset-trim-profile-high-degree-spline]") {
    const std::size_t degree = GENERATE(std::size_t{4}, std::size_t{5}, std::size_t{6});
    const std::size_t multiplicityCase = GENERATE(std::size_t{1}, std::size_t{2}, std::size_t{3});
    const std::size_t interiorMultiplicity = multiplicityCase == 3 ? degree - 1 : multiplicityCase;
    const int transformed = GENERATE(0, 1);
    const double signedDistance = GENERATE(-0.02, 0.02);
    const double interiorKnot = GENERATE(0.37, 0.5);
    const bool alternatingWeights = degree == 4 && transformed != 0 &&
                                   interiorMultiplicity == 1 && interiorKnot == 0.37;
    const double frameAngle = transformed ? 0.37 : 0.0;
    const RS_Vector frameOrigin = transformed ? RS_Vector{2.0, -3.0} : RS_Vector{0.0, 0.0};
    const auto mapPoint = [frameAngle, frameOrigin](const RS_Vector& point) {
        const double cosine = std::cos(frameAngle);
        const double sine = std::sin(frameAngle);
        return RS_Vector{cosine * point.x - sine * point.y + frameOrigin.x,
                         sine * point.x + cosine * point.y + frameOrigin.y};
    };
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const std::array formats{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018};
    const int formatIndex = static_cast<int>(
        std::find(formats.begin(), formats.end(), format) - formats.begin());
    const int profileIndex = (static_cast<int>(degree) - 4) * 15 +
        (static_cast<int>(multiplicityCase) - 1) * 5 + formatIndex;
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_HIGH_DEGREE_SPLINE_PROFILE");
    bool profileValid = true;
    const int requestedProfile = pinProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_HIGH_DEGREE_SPLINE_PROFILE", &profileValid)
        : 0;
    const bool trimTwo = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_HIGH_DEGREE_SPLINE_TRIM_TWO");
    REQUIRE((!trimTwo || (pinProfile && profileValid && requestedProfile == 44)));
    if (pinProfile && profileValid && requestedProfile >= 0 && requestedProfile < 45 &&
        profileIndex != requestedProfile) return;
    REQUIRE(profileValid);
    REQUIRE((!pinProfile || (requestedProfile >= 0 && requestedProfile < 45)));
    CAPTURE(profileIndex);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    CAPTURE(degree, interiorMultiplicity, transformed, signedDistance, interiorKnot,
            static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 20.0);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    RS_SplineData splineData;
    splineData.degree = degree;
    splineData.type = RS_SplineData::SplineType::ClampedOpen;
    splineData.savedOpenType = splineData.type;
    const std::size_t controlCount = splineData.degree + interiorMultiplicity + 1;
    for (std::size_t i = 0; i < controlCount; ++i) {
        const double t = double(i) / double(controlCount - 1);
        splineData.controlPoints.push_back(mapPoint(
            RS_Vector{4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t}));
        splineData.weights.push_back(alternatingWeights
                                         ? (i % 2 == 0 ? 0.7 : 1.3)
                                         : 0.75 + 0.5 * t);
    }
    splineData.knotslist.insert(splineData.knotslist.end(), splineData.degree + 1, 0.0);
    splineData.knotslist.insert(splineData.knotslist.end(), interiorMultiplicity, interiorKnot);
    splineData.knotslist.insert(splineData.knotslist.end(), splineData.degree + 1, 1.0);
    const LC_OffsetSourceGeometry expectedSource{splineData};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = dynamic_cast<RS_Spline*>(sourceOwner.get());
    REQUIRE(source);
    REQUIRE(source->validate());
    source->setLayer(graphic.findLayer("0"));
    double sourceStart = 0.0;
    double sourceEnd = 0.0;
    REQUIRE(source->getParameterDomain(sourceStart, sourceEnd));
    const RS_Vector sourcePick = source->getPointAt(sourceStart + 0.5 * (sourceEnd - sourceStart));
    REQUIRE(sourcePick.valid);
    graphic.addEntity(source);
    sourceOwner.release();
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource);
    REQUIRE(expectedEncoding);

    auto* target = native(graphic, std::abs(signedDistance), signedDistance < 0.0);
    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Spline);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    CHECK(target->isDeleted());

    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Spline);
    CHECK(replacement->sourceDefinition()->signedDistance == signedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source) == expectedEncoding);
    CHECK(std::get<RS_SplineData>(replacement->sourceDefinition()->source.value).degree == degree);
    CHECK(std::get<RS_SplineData>(replacement->sourceDefinition()->source.value).knotslist ==
          splineData.knotslist);
    const auto cacheBeforeTrim = RS_Spline::geometryFingerprint(replacement->getData());

    auto* cutter = new RS_Line(&graphic, mapPoint({-10.0, 0.15}), mapPoint({10.0, 0.15}));
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    double cacheStart = 0.0;
    double cacheEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
    const RS_Vector targetPick = replacement->getPointAt(cacheStart + 0.5 * (cacheEnd - cacheStart));
    REQUIRE(targetPick.valid);
    const auto prepared = LC_OffsetCacheTrim::prepare(
        replacement->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount,
            prepared.fragments.size());
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount == 2);
    REQUIRE(prepared.fragments.size() == 2);
    std::vector<std::uint64_t> expectedFragments;
    for (const auto& fragment : prepared.fragments)
        expectedFragments.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedFragments.begin(), expectedFragments.end());

    const RS_Vector cutterPick = mapPoint({-4.0, 0.15});
    RS_Vector expectedLineStart;
    RS_Vector expectedLineEnd;
    if (trimTwo) {
        RS_SplineData lineCache;
        lineCache.degree = 1;
        lineCache.controlPoints = {cutter->getStartpoint(), cutter->getEndpoint()};
        lineCache.knotslist = {0, 0, 1, 1};
        lineCache.weights = {1, 1};
        const auto reverse = LC_OffsetCacheTrim::prepare(lineCache, *replacement, {cutterPick});
        CAPTURE(static_cast<int>(reverse.refusal), reverse.rootCount, reverse.fragments.size());
        REQUIRE(reverse.refusal == LC_OffsetCacheTrim::Refusal::None);
        REQUIRE(reverse.rootCount == 2);
        REQUIRE(reverse.fragments.size() == 1);
        const auto& points = reverse.fragments.front().data.controlPoints;
        REQUIRE(points.size() >= 2);
        expectedLineStart = points.front();
        expectedLineEnd = points.back();
        CHECK(expectedLineEnd.distanceTo(cutter->getEndpoint()) < 1e-9);
    }

    graphic.getSelection()->clear();
    graphic.select(QList<RS_Entity*>{replacement}, true);
    view.getViewPort()->zoomIn(10.0, targetPick);
    TrimActionProbe trimAction(&context, trimTwo);
    trimAction.init(0);
    mouse(trimAction, view, cutterPick, true);
    REQUIRE(trimAction.limit() == cutter);
    mouse(trimAction, view, targetPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trimAction.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    for (const auto& message : context.messages)
        UNSCOPED_INFO(message.toStdString());
    CHECK_FALSE(trimAction.pending());
    CHECK(replacement->isDeleted());
    CHECK(cutter->isDeleted() == trimTwo);
    CHECK_FALSE(source->isDeleted());

    const auto sourceFingerprint = RS_Spline::geometryFingerprint(splineData);
    const auto collectFragments = [sourceFingerprint](const RS_Graphic& drawing) {
        std::vector<std::uint64_t> fingerprints;
        for (const auto* entity : drawing) {
            if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            if (!spline) continue;
            const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
            if (fingerprint != sourceFingerprint) fingerprints.push_back(fingerprint);
        }
        std::sort(fingerprints.begin(), fingerprints.end());
        return fingerprints;
    };
    const auto checkLineFragment = [&](const RS_Graphic& drawing) {
        if (!trimTwo) return;
        std::vector<const RS_Line*> lines;
        for (const auto* entity : drawing) {
            if (entity->isDeleted()) continue;
            CHECK(entity->rtti() != RS2::EntityOffsetCurve);
            if (const auto* line = dynamic_cast<const RS_Line*>(entity)) lines.push_back(line);
        }
        REQUIRE(lines.size() == 1);
        const auto close = [](const RS_Vector& a, const RS_Vector& b) {
            return a.distanceTo(b) <= 2e-10 * std::max({1.0, a.magnitude(), b.magnitude()});
        };
        const auto start = lines.front()->getStartpoint();
        const auto end = lines.front()->getEndpoint();
        CHECK(((close(start, expectedLineStart) && close(end, expectedLineEnd)) ||
               (close(start, expectedLineEnd) && close(end, expectedLineStart))));
    };
    CHECK(collectFragments(graphic) == expectedFragments);
    checkLineFragment(graphic);
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK_FALSE(source->isDeleted());
    CHECK(collectFragments(graphic).empty());
    if (trimTwo) {
        std::size_t liveLines = 0;
        for (const auto* entity : graphic) {
            if (!entity->isDeleted() && entity->rtti() == RS2::EntityLine) ++liveLines;
        }
        CHECK(liveLines == 1);
    }
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) == cacheBeforeTrim);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    CHECK(cutter->isDeleted() == trimTwo);
    CHECK_FALSE(source->isDeleted());
    CHECK(collectFragments(graphic) == expectedFragments);
    checkLineFragment(graphic);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("degree-%1-spline-trim-%2-%3.drawing")
            .arg(static_cast<qulonglong>(degree)).arg(transformed)
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    CHECK(collectFragments(reopened) == expectedFragments);
    checkLineFragment(reopened);
    const auto secondOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("degree-%1-spline-trim-%2-%3-second.drawing")
            .arg(static_cast<qulonglong>(degree)).arg(transformed)
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(reopened, secondOutput, format));
    RS_Graphic reopenedAgain;
    REQUIRE(lc::test::importDrawing(reopenedAgain, secondOutput, format));
    CHECK(collectFragments(reopenedAgain) == expectedFragments);
    checkLineFragment(reopenedAgain);
    if (dwg) {
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
        if (!libreDwgReader.isEmpty()) {
            for (const auto* entity : reopened) {
                if (entity->rtti() != RS2::EntitySpline) continue;
                const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                REQUIRE(spline);
                if (trimTwo && RS_Spline::geometryFingerprint(spline->getData()) == sourceFingerprint)
                    continue;
                checkLibreDwgSpline(libreDwgReader, output, spline->getData());
                break;
            }
        }
    }
}

TEST_CASE("wrapped periodic high-degree splines trim and persist through file lanes",
          "[lc-offsetcurve][source-action][spline][high-degree][periodic][trim-action][persistence]"
          "[offset-trim-profile-periodic-spline]") {
    constexpr int profileCount = 1080;
    const bool hasRequestedProfile =
        qEnvironmentVariableIsSet("LC_OFFSET_TRIM_PERIODIC_SPLINE_PROFILE");
    bool profileValid = true;
    const int profile = hasRequestedProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_PERIODIC_SPLINE_PROFILE", &profileValid)
        : GENERATE(range(0, 1080));
    REQUIRE(profileValid);
    REQUIRE(profile >= 0);
    REQUIRE(profile < profileCount);
    int dimensions = profile;
    const int formatIndex = dimensions % 5; dimensions /= 5;
    const int distanceIndex = dimensions % 2; dimensions /= 2;
    const int transformed = dimensions % 3; dimensions /= 3;
    const int knotProfile = dimensions % 4; dimensions /= 4;
    const int weightProfile = dimensions % 3; dimensions /= 3;
    const std::size_t degree = std::size_t{4} + std::size_t(dimensions);
    const double signedDistance = distanceIndex == 0 ? -0.02 : 0.02;
    const std::array formats{
        RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
        RS2::FormatDXFRW2018, RS2::FormatDWG2018};
    const auto format = formats.at(std::size_t(formatIndex));
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    const double frameAngle = transformed == 1 ? 0.37 : transformed == 2 ? -0.29 : 0.0;
    const RS_Vector frameOrigin = transformed ? RS_Vector{2.0, -3.0} : RS_Vector{0.0, 0.0};
    const auto mapPoint = [frameAngle, frameOrigin, transformed](const RS_Vector& point) {
        const double cosine = std::cos(frameAngle);
        const double sine = std::sin(frameAngle);
        const double reflectedY = transformed == 2 ? -point.y : point.y;
        return RS_Vector{cosine * point.x - sine * reflectedY + frameOrigin.x,
                         sine * point.x + cosine * reflectedY + frameOrigin.y};
    };
    CAPTURE(profile, degree, weightProfile, knotProfile, transformed, signedDistance,
            static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 10.0);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    RS_SplineData splineData;
    splineData.degree = degree;
    splineData.type = RS_SplineData::SplineType::ClampedOpen;
    splineData.savedOpenType = splineData.type;
    const std::size_t interiorKnotCount = knotProfile == 3 ? 4 : 2;
    const std::size_t controlCount = degree + interiorKnotCount + 1;
    for (std::size_t i = 0; i < controlCount; ++i) {
        const double angle = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(controlCount);
        splineData.controlPoints.push_back(mapPoint({10.0 * std::cos(angle), 7.0 * std::sin(angle)}));
        double weight = 1.0;
        if (weightProfile == 1) weight += 0.01 * std::cos(2.0 * angle);
        if (weightProfile == 2) weight += 0.005 * std::cos(angle) + 0.0025 * std::sin(3.0 * angle);
        splineData.weights.push_back(weight);
    }
    splineData.knotslist.insert(splineData.knotslist.end(), degree + 1, 0.0);
    const std::array<double, 4> nonuniformKnots{0.12, 0.31, 0.62, 0.88};
    for (std::size_t i = 1; i <= controlCount - degree - 1; ++i) {
        const double uniformKnot = static_cast<double>(i) /
                                   static_cast<double>(controlCount - degree);
        const double knot = knotProfile == 1 ? 0.37 :
            knotProfile == 2 ? (i == 1 ? 0.23 : 0.68) :
            knotProfile == 3 ? nonuniformKnots[i - 1] : uniformKnot;
        splineData.knotslist.push_back(knot);
    }
    splineData.knotslist.insert(splineData.knotslist.end(), degree + 1, 1.0);
    auto periodicOwner = std::make_unique<RS_Spline>(nullptr, splineData);
    REQUIRE(periodicOwner->validate());
    periodicOwner->setClosed(true);
    REQUIRE(periodicOwner->validate());
    splineData = periodicOwner->getData();
    REQUIRE(splineData.type == RS_SplineData::SplineType::WrappedClosed);
    const LC_OffsetSourceGeometry expectedSource{splineData};
    REQUIRE(expectedSource.isWellFormed());
    auto* source = periodicOwner.get();
    auto* sourceLayer = new RS_Layer("PERIODIC_SOURCE");
    graphic.addLayer(sourceLayer);
    source->setLayer(sourceLayer);
    double sourceStart = 0.0;
    double sourceEnd = 0.0;
    REQUIRE(source->getParameterDomain(sourceStart, sourceEnd));
    const RS_Vector sourcePick = source->getPointAt(sourceStart + 0.25 * (sourceEnd - sourceStart));
    REQUIRE(sourcePick.valid);
    graphic.addEntity(source);
    periodicOwner.release();
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource);
    REQUIRE(expectedEncoding);

    auto* target = native(graphic, std::abs(signedDistance), signedDistance < 0.0);
    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Spline);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    CHECK(target->isDeleted());

    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Spline);
    CHECK(replacement->sourceDefinition()->signedDistance == signedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source) == expectedEncoding);
    CHECK(std::get<RS_SplineData>(replacement->sourceDefinition()->source.value).type ==
          RS_SplineData::SplineType::WrappedClosed);
    sourceLayer->freeze(true);

    if (degree == 4 && weightProfile == 2 && knotProfile > 0 && transformed == 2 &&
        signedDistance > 0.0) {
        double sourceStart = 0.0;
        double sourceEnd = 0.0;
        REQUIRE(source->getParameterDomain(sourceStart, sourceEnd));
        const auto directOffsetPoint = [&](double parameter) -> std::optional<RS_Vector> {
            LC_CurveJet jet;
            const auto side = parameter == sourceEnd ? LC_CurveEvaluationSide::Left
                                                     : LC_CurveEvaluationSide::Right;
            if (!source->tryEvaluateJet(parameter, side, jet))
                return std::nullopt;
            const double speed = jet.first.magnitude();
            if (!std::isfinite(speed) || speed == 0.0) return std::nullopt;
            const RS_Vector normal{-jet.first.y / speed, jet.first.x / speed};
            return jet.point + normal * signedDistance;
        };
        const auto distanceToDirectOffset = [&](const RS_Vector& point) -> double {
            constexpr std::size_t sourceSamples = 4096;
            const double sourceStep = (sourceEnd - sourceStart) / sourceSamples;
            double bestParameter = sourceStart;
            double bestDistanceSquared = INFINITY;
            for (std::size_t sample = 0; sample <= sourceSamples; ++sample) {
                const double parameter = sourceStart + sourceStep * sample;
                const auto candidate = directOffsetPoint(parameter);
                if (!candidate) return INFINITY;
                const double distanceSquared = (*candidate - point).squared();
                if (distanceSquared < bestDistanceSquared) {
                    bestDistanceSquared = distanceSquared;
                    bestParameter = parameter;
                }
            }
            const auto distanceSquared = [&](double parameter) -> double {
                const auto candidate = directOffsetPoint(parameter);
                if (!candidate) return INFINITY;
                return (*candidate - point).squared();
            };
            double lower = std::max(sourceStart, bestParameter - sourceStep);
            double upper = std::min(sourceEnd, bestParameter + sourceStep);
            constexpr double inversePhi = 0.6180339887498948482;
            double left = upper - inversePhi * (upper - lower);
            double right = lower + inversePhi * (upper - lower);
            double leftDistance = distanceSquared(left);
            double rightDistance = distanceSquared(right);
            for (int iteration = 0; iteration < 64; ++iteration) {
                if (leftDistance < rightDistance) {
                    upper = right;
                    right = left;
                    rightDistance = leftDistance;
                    left = upper - inversePhi * (upper - lower);
                    leftDistance = distanceSquared(left);
                } else {
                    lower = left;
                    left = right;
                    leftDistance = rightDistance;
                    right = lower + inversePhi * (upper - lower);
                    rightDistance = distanceSquared(right);
                }
            }
            return std::sqrt(std::min({bestDistanceSquared, leftDistance, rightDistance}));
        };
        REQUIRE(directOffsetPoint(sourceStart + 0.5 * (sourceEnd - sourceStart)));
        double cacheStart = 0.0;
        double cacheEnd = 0.0;
        REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
        const double oracleTolerance = std::min(replacement->checkedWorldTolerance(),
                                                0.1 * signedDistance);
        double maximumError = 0.0;
        for (std::size_t sample = 0; sample <= 64; ++sample) {
            const double parameter = cacheStart + (cacheEnd - cacheStart) *
                (double(sample) / 64.0);
            const RS_Vector cachePoint = replacement->getPointAt(parameter);
            REQUIRE(cachePoint.valid);
            const double error = distanceToDirectOffset(cachePoint);
            maximumError = std::max(maximumError, error);
            CAPTURE(sample, error, maximumError, oracleTolerance, signedDistance);
            CHECK(error < oracleTolerance);
        }
    }

    double cacheStart = 0.0;
    double cacheEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
    const RS_Vector targetPick = replacement->getPointAt(cacheStart + 0.31 * (cacheEnd - cacheStart));
    REQUIRE(targetPick.valid);
    auto* cutter = new RS_Line(&graphic, mapPoint({-20.0, 0.0}), mapPoint({20.0, 0.0}));
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    const auto cacheBeforeTrim = RS_Spline::geometryFingerprint(replacement->getData());
    const auto prepared = LC_OffsetCacheTrim::prepare(replacement->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount, prepared.fragments.size());
    CAPTURE(prepared.work.inputSpans, prepared.work.inputRecords, prepared.work.rootRecords,
            prepared.work.kernelItems, prepared.work.kernelComparisons, prepared.work.outputSpans,
            prepared.work.outputControls, prepared.work.outputKnots);
    CAPTURE(prepared.work.intersections.candidateBoxPairs, prepared.work.intersections.refinementBoxPairs,
            prepared.work.intersections.certificateBoxPairs, prepared.work.intersections.totalBoxPairs,
            prepared.work.intersections.generatedLeaves, prepared.work.intersections.generatedItems,
            prepared.work.intersections.deepestPreparation, prepared.work.intersections.deepestPairRefinement,
            prepared.work.intersections.deepestOrderingRefinement, prepared.work.intersections.deepestRootRefinement,
            prepared.work.intersections.orderingComparisons,
            prepared.work.intersections.validationSegmentVisits, prepared.work.intersections.validationNextCalls,
            prepared.work.intersections.orientedProjectionExclusions, prepared.work.intersections.bvhUnanchoredPairs,
            prepared.work.intersections.bvhDisjointPairs, prepared.work.intersections.bvhMonotonePathPrunes,
            prepared.work.intersections.bvhLeafCandidates, prepared.work.intersections.bvhExpandedPairs,
            prepared.work.intersections.bvhInterruptedPairs);
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount == 2);
    REQUIRE(prepared.fragments.size() == 1);
    std::vector<std::uint64_t> expectedFragments;
    for (const auto& fragment : prepared.fragments)
        expectedFragments.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedFragments.begin(), expectedFragments.end());

    graphic.getSelection()->clear();
    graphic.select(QList<RS_Entity*>{replacement}, true);
    view.getViewPort()->zoomIn(10.0, targetPick);
    TrimActionProbe trimAction(&context);
    trimAction.init(0);
    mouse(trimAction, view, mapPoint({-15.0, 0.0}), true);
    REQUIRE(trimAction.limit() == cutter);
    mouse(trimAction, view, targetPick, true);
    REQUIRE(trimAction.target() == replacement);
    REQUIRE(trimAction.pending());
    QElapsedTimer trimWait;
    trimWait.start();
    while (trimAction.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    for (const auto& message : context.messages)
        UNSCOPED_INFO(message.toStdString());
    CHECK_FALSE(trimAction.pending());
    CHECK(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());

    const auto collectFragments = [&expectedFragments](const RS_Graphic& drawing) {
        std::vector<std::uint64_t> fingerprints;
        for (const auto* entity : drawing) {
            if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            if (!spline) continue;
            const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
            if (std::find(expectedFragments.begin(), expectedFragments.end(), fingerprint) !=
                expectedFragments.end()) fingerprints.push_back(fingerprint);
        }
        std::sort(fingerprints.begin(), fingerprints.end());
        return fingerprints;
    };
    CHECK(collectFragments(graphic) == expectedFragments);
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    CHECK(collectFragments(graphic) == expectedFragments);
    sourceLayer->freeze(false);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("periodic-degree-%1-trim-%2-%3-%4.drawing")
            .arg(static_cast<qulonglong>(degree)).arg(knotProfile).arg(transformed)
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    CHECK(collectFragments(reopened) == expectedFragments);
    const auto secondOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("periodic-degree-%1-trim-%2-%3-%4-second.drawing")
            .arg(static_cast<qulonglong>(degree)).arg(knotProfile).arg(transformed)
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(reopened, secondOutput, format));
    RS_Graphic reopenedAgain;
    REQUIRE(lc::test::importDrawing(reopenedAgain, secondOutput, format));
    CHECK(collectFragments(reopenedAgain) == expectedFragments);
    if (dwg) {
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
        if (!libreDwgReader.isEmpty()) {
            bool checkedTrimFragment = false;
            for (const auto* entity : reopened) {
                if (entity->rtti() != RS2::EntitySpline) continue;
                const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                REQUIRE(spline);
                const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
                if (std::find(expectedFragments.begin(), expectedFragments.end(), fingerprint) ==
                    expectedFragments.end()) continue;
                checkLibreDwgSpline(libreDwgReader, output, spline->getData());
                checkedTrimFragment = true;
                break;
            }
            CHECK(checkedTrimFragment);
        }
    }
}

TEST_CASE("I trim one closed convex polyline cache component and retain the rest",
          "[lc-offsetcurve][polyline][closed][trim-action][multi-component]") {
    const int profile = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18);
    const double quarterArcBulge = std::tan(M_PI / 8.0);
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool profilePinned = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_POLYLINE_PROFILE");
    const int requestedProfile = qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CLOSED_POLYLINE_PROFILE");
    const bool formatPinned = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_POLYLINE_FORMAT");
    const int requestedFormat = qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CLOSED_POLYLINE_FORMAT");
    const std::array<const char*, 19> profileNames{{
        "square", "rounded", "unequal-radii", "all-arc-circle-ccw", "all-arc-circle-cw",
        "all-arc-circle-cw-centerline-audit", "all-arc-circle-cw-rotated-translated",
        "all-arc-circle-ccw-rotated-translated", "all-arc-circle-cw-large-scale-translated",
        "unequal-radii-rounded-rotated-translated",
        "unequal-radii-rounded-rotated-inward",
        "unequal-radii-rounded-rotated-translated-inward",
        "unequal-radii-rounded-rotated-large-origin-inward",
        "equal-radius-rounded-rectangle-inward",
        "equal-radius-rounded-rectangle-outward",
        "equal-radius-rounded-rectangle-rotated-translated-inward",
        "equal-radius-rounded-rectangle-rotated-translated-outward",
        "equal-radius-rounded-rectangle-rotated-billion-origin-inward",
        "equal-radius-rounded-rectangle-rotated-billion-origin-outward"}};
    CAPTURE(profileNames[static_cast<std::size_t>(profile)], static_cast<int>(format));
    REQUIRE_FALSE((profilePinned && (requestedProfile < 0 || requestedProfile >= 19)));
    REQUIRE_FALSE((formatPinned && requestedFormat != RS2::FormatDXFRW14 &&
        requestedFormat != RS2::FormatDXFRW2000 && requestedFormat != RS2::FormatDWG &&
        requestedFormat != RS2::FormatDXFRW2018 && requestedFormat != RS2::FormatDWG2018));
    if ((profilePinned && profile != requestedProfile) ||
        (formatPinned && static_cast<int>(format) != requestedFormat)) return;
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 30.);
    const RS_Vector transformedCenter = profile == 8 || profile == 12 || profile == 17 || profile == 18
        ? RS_Vector{1e9, -1e9}
        : profile == 10 ? RS_Vector{0, 0}
        : profile == 15 || profile == 16 ? RS_Vector{123.25, -2000.5}
                                         : RS_Vector{1e6, -1e6};
    const double transformedRadius = profile == 8 ? 2000. : 2.;
    constexpr double transformedAngle = .37;
    const RS_Vector transformedXAxis{std::cos(transformedAngle), std::sin(transformedAngle)};
    const RS_Vector transformedYAxis{-transformedXAxis.y, transformedXAxis.x};
    constexpr double transformedCutterAngle = .61;
    const RS_Vector transformedCutterAxis{std::cos(transformedCutterAngle), std::sin(transformedCutterAngle)};
    const auto transformLocal = [&](const RS_Vector& point) {
        return transformedCenter + transformedXAxis * point.x + transformedYAxis * point.y;
    };
    if (profile == 6 || profile == 7)
        view.getViewPort()->setOffsetAndFactor(qRound(200. - transformedCenter.x * 30.),
                                              qRound(200. - transformedCenter.y * 30.), 30.);
    else if (profile == 8)
        view.getViewPort()->setOffsetAndFactor(qRound(200. - transformedCenter.x * .001),
                                              qRound(200. - transformedCenter.y * .001), .001);
    else if (profile == 12)
        view.getViewPort()->setOffsetAndFactor(qRound(200. - transformedCenter.x * 2.),
                                              qRound(200. - transformedCenter.y * 2.), 2.);
    else if (profile == 17 || profile == 18)
        view.getViewPort()->setOffsetAndFactor(qRound(200. - transformedCenter.x),
                                              qRound(200. - transformedCenter.y), 1.);
    else if (profile == 9 || profile == 10 || profile == 11 || profile == 12 || profile == 15 || profile == 16)
        view.getViewPort()->setOffsetAndFactor(qRound(200. - transformedCenter.x * 10.),
                                              qRound(200. - transformedCenter.y * 10.), 10.);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic, profile >= 13 ? .2 : .25,
                          profile == 10 || profile == 11 || profile == 12 || profile == 14 || profile == 16 ||
                              profile == 17);
    auto sourceOwner = std::make_unique<RS_Polyline>(&graphic);
    RS_Vector sourcePick{5, 0};
    double cutterX = 5.0;
    if (profile == 1) {
        sourceOwner->addVertex({1, 0});
        sourceOwner->addVertex({9, 0}, quarterArcBulge);
        sourceOwner->addVertex({10, 1});
        sourceOwner->addVertex({10, 9}, quarterArcBulge);
        sourceOwner->addVertex({9, 10});
        sourceOwner->addVertex({1, 10}, quarterArcBulge);
        sourceOwner->addVertex({0, 9});
        sourceOwner->addVertex({0, 1}, quarterArcBulge);
    } else if (profile == 2) {
        sourcePick = {7, 0};
        cutterX = 7.0;
        sourceOwner->addVertex({1, 0});
        sourceOwner->addVertex({12, 0}, quarterArcBulge);
        sourceOwner->addVertex({14, 2});
        sourceOwner->addVertex({14, 8.25}, quarterArcBulge);
        sourceOwner->addVertex({13.25, 9});
        sourceOwner->addVertex({1.5, 9}, quarterArcBulge);
        sourceOwner->addVertex({0, 7.5});
        sourceOwner->addVertex({0, 1}, quarterArcBulge);
    } else if (profile == 3) {
        sourcePick = {2, 0};
        cutterX = 0.0;
        sourceOwner->addVertex({2, 0}, quarterArcBulge);
        sourceOwner->addVertex({0, 2}, quarterArcBulge);
        sourceOwner->addVertex({-2, 0}, quarterArcBulge);
        sourceOwner->addVertex({0, -2}, quarterArcBulge);
    } else if (profile == 4 || profile == 5) {
        sourcePick = {2, 0};
        cutterX = profile == 4 ? 0.25 : 0.0;
        sourceOwner->addVertex({2, 0}, -quarterArcBulge);
        sourceOwner->addVertex({0, -2}, -quarterArcBulge);
        sourceOwner->addVertex({-2, 0}, -quarterArcBulge);
        sourceOwner->addVertex({0, 2}, -quarterArcBulge);
    } else if (profile == 6 || profile == 8) {
        sourcePick = transformedCenter + transformedXAxis * transformedRadius;
        sourceOwner->addVertex(sourcePick, -quarterArcBulge);
        sourceOwner->addVertex(transformedCenter - transformedYAxis * transformedRadius, -quarterArcBulge);
        sourceOwner->addVertex(transformedCenter - transformedXAxis * transformedRadius, -quarterArcBulge);
        sourceOwner->addVertex(transformedCenter + transformedYAxis * transformedRadius, -quarterArcBulge);
    } else if (profile == 7) {
        sourcePick = transformedCenter + transformedXAxis * transformedRadius;
        sourceOwner->addVertex(sourcePick, quarterArcBulge);
        sourceOwner->addVertex(transformedCenter + transformedYAxis * transformedRadius, quarterArcBulge);
        sourceOwner->addVertex(transformedCenter - transformedXAxis * transformedRadius, quarterArcBulge);
        sourceOwner->addVertex(transformedCenter - transformedYAxis * transformedRadius, quarterArcBulge);
    } else if (profile == 9 || profile == 10 || profile == 11 || profile == 12) {
        sourcePick = transformLocal({7, 0});
        for (const RS_Vector point : {RS_Vector{1, 0}, RS_Vector{12, 0}, RS_Vector{14, 2},
                RS_Vector{14, 8.25}, RS_Vector{13.25, 9}, RS_Vector{1.5, 9},
                RS_Vector{0, 7.5}, RS_Vector{0, 1}})
            sourceOwner->addVertex(transformLocal(point), quarterArcBulge);
    } else if (profile >= 13 && profile <= 18) {
        sourcePick = (profile == 15 || profile == 16 || profile == 17 || profile == 18)
            ? transformLocal({2, 0}) : RS_Vector{2, 0};
        cutterX = 2.5;
        const auto addVertex = [&](const RS_Vector& point, double bulge = 0.) {
            sourceOwner->addVertex(profile >= 15 ? transformLocal(point) : point, bulge);
        };
        addVertex({0, 1}, quarterArcBulge);
        addVertex({1, 0});
        addVertex({3, 0}, quarterArcBulge);
        addVertex({4, 1});
        addVertex({4, 3}, quarterArcBulge);
        addVertex({3, 4});
        addVertex({1, 4}, quarterArcBulge);
        addVertex({0, 3});
    } else {
        sourceOwner->addVertex({0, 0});
        sourceOwner->addVertex({10, 0});
        sourceOwner->addVertex({10, 10});
        sourceOwner->addVertex({0, 10});
    }
    sourceOwner->setClosed(true);
    sourceOwner->endPolyline();
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();
    graphic.select(QList<RS_Entity*>{target}, true);

    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Polyline);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    QStringList updateOutcomes;
    for (const auto& outcome : updateAction->lastReport().outcomes) {
        updateOutcomes << QStringLiteral("target=%1 refusal=%2 exactWorkerWorkKnown=%3")
            .arg(qulonglong(outcome.targetId)).arg(outcome.refusal)
            .arg(outcome.exactWorkerWorkKnown ? QStringLiteral("true") : QStringLiteral("false"));
    }
    INFO("Update from Source report: updated=" << updateAction->lastReport().updated
         << " unchanged=" << updateAction->lastReport().unchanged
         << " refused=" << updateAction->lastReport().refused
         << " sourceRefusal=" << updateAction->lastReport().sourceRefusal.toStdString()
         << " outcomes=" << updateOutcomes.join(QStringLiteral("; ")).toStdString());
    REQUIRE(updateAction->lastReport().updated == 1);
    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->sourceDefinition());
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source));
    if (profile == 9 || profile == 10 || profile == 11 || profile == 12 || profile == 13 || profile == 14 ||
        profile == 15 || profile == 16 || profile == 17 || profile == 18) {
        const double signedDistance = replacement->sourceDefinition()->signedDistance;
        double cacheStart = 0., cacheEnd = 0.;
        REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
        const std::size_t sampleCount = std::max<std::size_t>(16384,
            std::min<std::size_t>(65536, std::size_t(replacement->count()) * 128));
        const auto distanceToCache = [&](const RS_Vector& point) {
            const auto distanceSquared = [&](const double parameter) {
                const RS_Vector evaluated = replacement->getPointAt(parameter);
                return evaluated.valid ? (evaluated - point).squared() : INFINITY;
            };
            double bestParameter = cacheStart;
            double bestDistanceSquared = INFINITY;
            for (std::size_t sample = 0; sample <= sampleCount; ++sample) {
                const double parameter = cacheStart + (cacheEnd - cacheStart) *
                    (double(sample) / double(sampleCount));
                const double candidate = distanceSquared(parameter);
                if (candidate < bestDistanceSquared) {
                    bestDistanceSquared = candidate;
                    bestParameter = parameter;
                }
            }
            const double step = (cacheEnd - cacheStart) / double(sampleCount);
            double lower = std::max(cacheStart, bestParameter - step);
            double upper = std::min(cacheEnd, bestParameter + step);
            constexpr double inversePhi = 0.6180339887498948482;
            double left = upper - inversePhi * (upper - lower);
            double right = lower + inversePhi * (upper - lower);
            double leftDistance = distanceSquared(left), rightDistance = distanceSquared(right);
            for (int iteration = 0; iteration < 64; ++iteration) {
                if (leftDistance < rightDistance) {
                    upper = right; right = left; rightDistance = leftDistance;
                    left = upper - inversePhi * (upper - lower);
                    leftDistance = distanceSquared(left);
                } else {
                    lower = left; left = right; leftDistance = rightDistance;
                    right = lower + inversePhi * (upper - lower);
                    rightDistance = distanceSquared(right);
                }
            }
            return std::sqrt(std::min({bestDistanceSquared, leftDistance, rightDistance}));
        };
        std::size_t arcsChecked = 0;
        std::size_t arcEndpointsChecked = 0;
        std::size_t linesChecked = 0;
        for (const auto* segment : *source) {
            const auto* arc = dynamic_cast<const RS_Arc*>(segment);
            if (!arc) {
                REQUIRE(dynamic_cast<const RS_Line*>(segment));
                ++linesChecked;
                continue;
            }
            const auto& data = arc->getData();
            const double orientation = data.reversed ? -1. : 1.;
            const double startAngle = data.reversed ? data.angle2 : data.angle1;
            const double middleAngle = startAngle + orientation * data.getAngleLength() * .5;
            const RS_Vector radial = RS_Vector::polar(1., middleAngle);
            const double expectedRadius = data.radius - orientation * signedDistance;
            REQUIRE(expectedRadius > 0.);
            const RS_Vector expected = data.center + radial * expectedRadius;
            const double error = distanceToCache(expected);
            const double oracleTolerance = std::min(replacement->checkedWorldTolerance(),
                .1 * std::abs(signedDistance));
            CAPTURE(arcsChecked, signedDistance, data.radius, expectedRadius, expected, error,
                replacement->checkedWorldTolerance(), oracleTolerance);
            CHECK(error < oracleTolerance);
            ++arcsChecked;

            for (const double fraction : {.25, .75}) {
                const double angle = startAngle + orientation * data.getAngleLength() * fraction;
                const RS_Vector expectedQuarter = data.center +
                    RS_Vector::polar(expectedRadius, angle);
                const double quarterError = distanceToCache(expectedQuarter);
                CAPTURE(fraction, signedDistance, data.radius, expectedRadius, expectedQuarter,
                    quarterError, replacement->checkedWorldTolerance(), oracleTolerance);
                CHECK(quarterError < oracleTolerance);
            }

            const double endAngle = data.reversed ? data.angle1 : data.angle2;
            for (const double angle : {startAngle, endAngle}) {
                const RS_Vector expectedEndpoint = data.center +
                    RS_Vector::polar(expectedRadius, angle);
                const double endpointError = distanceToCache(expectedEndpoint);
                CAPTURE(arcEndpointsChecked, signedDistance, data.radius, expectedRadius,
                    expectedEndpoint, endpointError, replacement->checkedWorldTolerance(),
                    oracleTolerance);
                CHECK(endpointError < oracleTolerance);
                ++arcEndpointsChecked;
            }
        }
        CHECK(arcsChecked == (profile >= 13 ? 4u : 8u));
        CHECK(arcEndpointsChecked == (profile >= 13 ? 8u : 16u));
        CHECK(linesChecked == (profile >= 13 ? 4u : 0u));
    }
    REQUIRE(graphic.removeEntity(source));

    double parameterStart = 0.0;
    double parameterEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(parameterStart, parameterEnd));
    RS_Vector targetPick = replacement->getPointAt(
        parameterStart + ((profile == 10 || profile == 11 || profile == 12) ? .25 : .7) *
            (parameterEnd - parameterStart));
    REQUIRE(targetPick.valid);
    RS_Vector cutterStart{cutterX, -20}, cutterEnd{cutterX, 20};
    if (profile == 6 || profile == 7 || profile == 8) {
        cutterStart = transformedCenter - transformedCutterAxis * (10. * transformedRadius);
        cutterEnd = transformedCenter + transformedCutterAxis * (10. * transformedRadius);
    } else if (profile == 9) {
        cutterStart = transformLocal({7, -20});
        cutterEnd = transformLocal({7, 20});
    } else if (profile == 15 || profile == 16 || profile == 17 || profile == 18) {
        cutterStart = transformLocal({2.5, -20});
        cutterEnd = transformLocal({2.5, 20});
    }
    double inwardCutterX = 10.;
    if (profile == 10 || profile == 11 || profile == 12) {
        cutterStart = transformLocal({inwardCutterX, -30.});
        cutterEnd = transformLocal({inwardCutterX, 30.});
    }
    auto* cutter = new RS_Line(&graphic, cutterStart, cutterEnd);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    if (profile == 5) {
        using Rational = boost::multiprecision::cpp_rational;
        LC_OffsetCheckLimits limits;
        geo::WorkBudget budget{limits};
        const auto layout = geo::inspectCacheLayout(replacement->getData(), budget);
        REQUIRE(layout.status == geo::CacheLayoutStatus::Ok);
        std::size_t certifiedCrossings = 0;
        for (const auto& span : layout.spans) {
            std::array<Rational, 4> signedDistance;
            std::array<Rational, 4> ordinate;
            std::vector<RS_Vector> controls;
            for (std::size_t control = 0; control <= span.degree; ++control) {
                signedDistance[control] = Rational(span.controls[control].x);
                ordinate[control] = Rational(span.controls[control].y);
                controls.emplace_back(span.controls[control].x, span.controls[control].y);
            }
            bool increasing = true, decreasing = true;
            for (std::size_t control = 0; control < span.degree; ++control) {
                const Rational derivative = Rational(span.degree) *
                    (signedDistance[control + 1] - signedDistance[control]);
                increasing = increasing && derivative > 0;
                decreasing = decreasing && derivative < 0;
            }
            const bool crosses = (signedDistance[0] < 0 && signedDistance[span.degree] > 0) ||
                                 (signedDistance[0] > 0 && signedDistance[span.degree] < 0);
            const auto first = signedDistance.begin();
            const auto last = first + static_cast<std::ptrdiff_t>(span.degree + 1);
            const bool sameSide = std::all_of(first, last, [](const Rational& value) { return value > 0; }) ||
                                  std::all_of(first, last, [](const Rational& value) { return value < 0; });
            if (crosses && (increasing || decreasing)) {
                ++certifiedCrossings;
                for (std::size_t control = 0; control <= span.degree; ++control)
                    CHECK((ordinate[control] >= -20 && ordinate[control] <= 20));
                CHECK(LC_OffsetCacheTrim::certifyMonotoneLineRoot(
                    controls, {cutterX, -20}, {cutterX, 20}));
            } else {
                CHECK(sameSide);
                CHECK(LC_OffsetCacheTrim::strictlySeparatedBezierFromLine(
                    controls, {cutterX, -20}, {cutterX, 20}));
            }
        }
        CHECK(certifiedCrossings == 2);
    }
    if (profile == 10 || profile == 11 || profile == 12) {
        std::size_t sampledCrossings = 0;
        std::size_t firstCrossingSample = 4097;
        double minimumAbsDistance = INFINITY;
        double previousDistance = 0.;
        for (std::size_t sample = 0; sample <= 4096; ++sample) {
            const double parameter = parameterStart + (parameterEnd - parameterStart) *
                (double(sample) / 4096.);
            const RS_Vector point = replacement->getPointAt(parameter) - transformedCenter;
            const double distance = point.dotP(transformedXAxis) - inwardCutterX;
            minimumAbsDistance = std::min(minimumAbsDistance, std::abs(distance));
            if (sample && std::signbit(previousDistance) != std::signbit(distance)) {
                ++sampledCrossings;
                firstCrossingSample = std::min(firstCrossingSample, sample);
            }
            previousDistance = distance;
        }
        if (firstCrossingSample < 4097) {
            const std::size_t pickSample = std::min<std::size_t>(4096, firstCrossingSample + 64);
            const double pickParameter = parameterStart + (parameterEnd - parameterStart) *
                (double(pickSample) / 4096.);
            targetPick = replacement->getPointAt(pickParameter);
        }
        CHECK(sampledCrossings == 2);
        CHECK(minimumAbsDistance < .02);
    }
    const auto kernel = LC_OffsetCacheTrim::prepare(replacement->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(kernel.refusal), kernel.rootCount);
    CAPTURE(kernel.work.intersections.totalBoxPairs, kernel.work.intersections.deepestPairRefinement,
            kernel.work.intersections.deepestRootRefinement, kernel.work.intersections.generatedItems);
    REQUIRE(kernel.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(kernel.fragments.size() == ((profile == 10 || profile == 11 || profile == 12) ? 8 : 1));
    if (profile == 10 || profile == 11 || profile == 12) {
        CHECK(kernel.rootCount == 1);
        REQUIRE(kernel.roots.size() == 1);
        CHECK((kernel.roots.front().proof == LC_IntersectionProof::IntervalUniqueTransverse ||
               kernel.roots.front().proof == LC_IntersectionProof::AnalyticMonotoneTransverse));
    }
    if (profile == 5) {
        CHECK(kernel.rootCount == 2);
        CHECK(std::count_if(kernel.roots.begin(), kernel.roots.end(), [](const auto& root) {
            return root.proof == LC_IntersectionProof::AnalyticMonotoneTransverse;
        }) == 2);
        LC_OffsetWorkerRequest::Request request{{1, 0, 0, 0}, LC_OffsetWorkerRequest::TrimCache{
            replacement->getData(), LC_OffsetWorkerRequest::Segment{{cutterX, -20}, {cutterX, 20}}, {targetPick}, {}}};
        LC_OffsetWorkerResult::Reply reply{request.token, 2, LC_OffsetWorkerResult::Failure::None, kernel};
        const auto encoded = LC_OffsetWorkerResult::encode(reply, request);
        REQUIRE(encoded);
        CHECK(LC_OffsetWorkerResult::decode(*encoded, request));
    }
    if (profile == 6 || profile == 7 || profile == 8 || profile == 9 || profile == 17 || profile == 18) {
        CHECK(kernel.rootCount == 2);
        CHECK(std::count_if(kernel.roots.begin(), kernel.roots.end(), [](const auto& root) {
            return root.proof == LC_IntersectionProof::AnalyticMonotoneTransverse;
        }) == 2);
    }
    const auto expectedOutputCount = kernel.fragments.size();
    std::vector<std::uint64_t> expectedTrimmed;
    for (const auto& fragment : kernel.fragments)
        expectedTrimmed.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedTrimmed.begin(), expectedTrimmed.end());
    const auto undoEpochBefore = graphic.undoStateEpoch();

    TrimActionProbe trim(&context);
    trim.init(0);
    mouse(trim, view, cutterStart, true);
    mouse(trim, view, targetPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trim.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    for (const auto& message : context.messages) UNSCOPED_INFO(message.toStdString());
    CHECK(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    std::size_t nativeCount = 0, splineCount = 0;
    for (const auto* entity : graphic) {
        if (entity->isDeleted()) continue;
        nativeCount += entity->rtti() == RS2::EntityOffsetCurve;
        splineCount += entity->rtti() == RS2::EntitySpline;
    }
    CHECK(nativeCount == 0);
    CHECK(splineCount == expectedOutputCount);
    CHECK(graphic.undoStateEpoch() > undoEpochBefore);
    for (const auto& message : context.messages) CHECK_FALSE(message.contains("nothing changed"));

    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    std::size_t restoredSplines = 0;
    for (const auto* entity : graphic)
        if (!entity->isDeleted() && entity->rtti() == RS2::EntitySpline) ++restoredSplines;
    CHECK(restoredSplines == 0);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    std::size_t redoneSplines = 0;
    for (const auto* entity : graphic)
        if (!entity->isDeleted() && entity->rtti() == RS2::EntitySpline) ++redoneSplines;
    CHECK(redoneSplines == expectedOutputCount);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("closed-polyline-trim-%1-%2.drawing")
            .arg(QString::fromLatin1(profileNames[static_cast<std::size_t>(profile)]))
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    std::vector<std::uint64_t> reopenedTrimmed;
    for (const auto* entity : reopened) {
        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        reopenedTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(reopenedTrimmed.begin(), reopenedTrimmed.end());
    CHECK(reopenedTrimmed == expectedTrimmed);
}

TEST_CASE("Native Trim tangency refusal preserves the curve and undo state",
          "[lc-offsetcurve][trim-action][async][tangency][atomic]") {
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 30.);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic);
    const auto beforeCache = RS_Spline::geometryFingerprint(target->getData());
    const auto beforeDefinition = target->definition();
    double start = 0, end = 0;
    REQUIRE(target->getParameterDomain(start, end));
    LC_CurveJet jet;
    REQUIRE(target->tryEvaluateJet(start + .5 * (end - start),
        LC_CurveEvaluationSide::Interior, jet));
    REQUIRE(jet.first.magnitude() > 0);
    const RS_Vector halfTangent = jet.first / jet.first.magnitude() * 10.0;
    const RS_Vector targetPick = target->getPointAt(start + .25 * (end - start));
    REQUIRE(targetPick.valid);
    auto* cutter = new RS_Line(&graphic, jet.point - halfTangent, jet.point + halfTangent);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);

    const auto direct = LC_OffsetCacheTrim::prepare(target->getData(), *cutter, {targetPick});
    CAPTURE(static_cast<int>(direct.refusal), direct.rootCount);
    REQUIRE(direct.refusal != LC_OffsetCacheTrim::Refusal::None);
    CHECK(direct.fragments.empty());
    CHECK(direct.conicFragments.empty());
    CHECK_FALSE(direct.removed);

    const auto undoEpoch = graphic.undoStateEpoch();
    TrimActionProbe trim(&context);
    trim.init(0);
    mouse(trim, view, jet.point + halfTangent * .75, true);
    mouse(trim, view, targetPick, true);
    REQUIRE(trim.pending());
    QElapsedTimer wait;
    wait.start();
    while (trim.pending() && wait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    CHECK_FALSE(trim.pending());
    CHECK_FALSE(target->isDeleted());
    CHECK(onlyNative(graphic) == target);
    CHECK(RS_Spline::geometryFingerprint(target->getData()) == beforeCache);
    basisEquals(target->definition().basis, beforeDefinition.basis);
    CHECK(target->definition().distance == beforeDefinition.distance);
    CHECK(target->definition().towardCentre == beforeDefinition.towardCentre);
    CHECK(target->definition().relTolerance == beforeDefinition.relTolerance);
    CHECK(target->definition().cacheReversed == beforeDefinition.cacheReversed);
    CHECK(graphic.undoStateEpoch() == undoEpoch);
    CHECK_FALSE(cutter->isDeleted());
    CHECK(graphic.size() == 2);
    REQUIRE_FALSE(context.messages.isEmpty());
    CHECK(context.messages.back().contains("nothing changed"));
}

TEST_CASE("Large-origin rounded polyline source updates and persists the editable offset",
          "[lc-offsetcurve][polyline][high-origin][source-update][persistence]") {
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    CAPTURE(static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const double coordinate = GENERATE(1e6, 1e9);
    CAPTURE(coordinate);
    const RS_Vector origin{coordinate, -coordinate};
    const double viewScale = coordinate >= 1e9 ? 1.0 : 10.0;
    constexpr double angle = .37;
    const RS_Vector xAxis{std::cos(angle), std::sin(angle)};
    const RS_Vector yAxis{-xAxis.y, xAxis.x};
    const auto transform = [&](const RS_Vector& point) {
        return origin + xAxis * point.x + yAxis * point.y;
    };
    view.getViewPort()->setOffsetAndFactor(qRound(200. - origin.x * viewScale),
                                          qRound(200. - origin.y * viewScale), viewScale);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic, .2);
    const auto beforeDefinition = target->definition();
    const auto beforeCache = RS_Spline::geometryFingerprint(target->getData());
    graphic.select(QList<RS_Entity*>{target}, true);

    const double quarterArcBulge = std::tan(M_PI / 8.0);
    auto sourceOwner = std::make_unique<RS_Polyline>(&graphic);
    for (const auto& [point, bulge] : std::array<std::pair<RS_Vector, double>, 8>{{
             {{0, 1}, quarterArcBulge}, {{1, 0}, 0.}, {{3, 0}, quarterArcBulge},
             {{4, 1}, 0.}, {{4, 3}, quarterArcBulge}, {{3, 4}, 0.},
             {{1, 4}, quarterArcBulge}, {{0, 3}, 0.}}}) {
        sourceOwner->addVertex(transform(point), bulge);
    }
    sourceOwner->setClosed(true);
    sourceOwner->endPolyline();
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();

    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Polyline);
    const RS_Vector sourcePick = transform({2, 0});
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);

    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(updateAction->lastReport().outcomes.size() == 1);
    REQUIRE(updateAction->lastReport().outcomes.front().edit);
    CHECK(updateAction->lastReport().outcomes.front().edit->refusal == LC_OffsetCurveRefusal::None);
    CHECK(target->isDeleted());
    CHECK_FALSE(source->isDeleted());
    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement);
    CHECK(replacement != target);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->definition().distance == beforeDefinition.distance);
    CHECK(replacement->definition().towardCentre == beforeDefinition.towardCentre);
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) != beforeCache);
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source));

    REQUIRE(graphic.undo());
    CHECK_FALSE(target->isDeleted());
    CHECK(onlyNative(graphic) == target);
    CHECK(RS_Spline::geometryFingerprint(target->getData()) == beforeCache);
    basisEquals(target->definition().basis, beforeDefinition.basis);
    REQUIRE(graphic.redo());
    CHECK(target->isDeleted());
    CHECK(onlyNative(graphic) == replacement);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("large-origin-rounded-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    auto* reopenedNative = onlyNative(reopened);
    REQUIRE(reopenedNative);
    REQUIRE(reopenedNative->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(reopenedNative->getData()) ==
          RS_Spline::geometryFingerprint(replacement->getData()));
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              reopenedNative->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source));
    const auto secondOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("large-origin-rounded-%1-second.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(reopened, secondOutput, format));
    RS_Graphic reopenedAgain;
    REQUIRE(lc::test::importDrawing(reopenedAgain, secondOutput, format));
    auto* reopenedAgainNative = onlyNative(reopenedAgain);
    REQUIRE(reopenedAgainNative);
    REQUIRE(reopenedAgainNative->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(reopenedAgainNative->getData()) ==
          RS_Spline::geometryFingerprint(replacement->getData()));
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              reopenedAgainNative->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              replacement->sourceDefinition()->source));
}

TEST_CASE("High-origin concave polyline source updates and persists the editable offset",
          "[lc-offsetcurve][polyline][concave][high-origin][source-update][persistence]") {
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const double coordinate = GENERATE(1e6, 1e9);
    const double angle = GENERATE(0.0, 0.37);
    CAPTURE(static_cast<int>(format), coordinate, angle);
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const RS_Vector origin{coordinate, -coordinate};
    const double viewScale = coordinate >= 1e9 ? 1.0 : 10.0;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const auto transform = [&](const RS_Vector& point) {
        return origin + RS_Vector{cosine * point.x - sine * point.y,
                                  sine * point.x + cosine * point.y};
    };
    view.getViewPort()->setOffsetAndFactor(qRound(200. - origin.x * viewScale),
                                          qRound(200. - origin.y * viewScale), viewScale);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic, .5);
    const auto beforeDefinition = target->definition();
    const auto beforeCache = RS_Spline::geometryFingerprint(target->getData());
    graphic.select(QList<RS_Entity*>{target}, true);

    auto sourceOwner = std::make_unique<RS_Polyline>(&graphic);
    for (const RS_Vector& point : std::vector<RS_Vector>{{0, 0}, {8, 0}, {8, 8}, {6, 8},
                                                        {6, 2}, {2, 2}, {2, 8}, {0, 8}}) {
        sourceOwner->addVertex(transform(point));
    }
    sourceOwner->setClosed(true);
    sourceOwner->endPolyline();
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();

    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Polyline);
    const RS_Vector sourcePick = transform({4, 0});
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);

    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(updateAction->lastReport().outcomes.size() == 1);
    REQUIRE(updateAction->lastReport().outcomes.front().edit);
    CHECK(updateAction->lastReport().outcomes.front().edit->refusal == LC_OffsetCurveRefusal::None);
    CHECK(target->isDeleted());
    CHECK_FALSE(source->isDeleted());
    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement);
    certified(*replacement);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Polyline);
    CHECK(replacement->definition().distance == beforeDefinition.distance);
    CHECK(replacement->definition().towardCentre == beforeDefinition.towardCentre);
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) != beforeCache);
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource);
    REQUIRE(expectedEncoding);
    CHECK(expectedEncoding == LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                                  replacement->sourceDefinition()->source));

    REQUIRE(graphic.undo());
    CHECK_FALSE(target->isDeleted());
    CHECK(onlyNative(graphic) == target);
    CHECK(RS_Spline::geometryFingerprint(target->getData()) == beforeCache);
    basisEquals(target->definition().basis, beforeDefinition.basis);
    REQUIRE(graphic.redo());
    CHECK(target->isDeleted());
    CHECK(onlyNative(graphic) == replacement);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("high-origin-concave-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    auto* reopenedNative = onlyNative(reopened);
    REQUIRE(reopenedNative);
    certified(*reopenedNative);
    REQUIRE(reopenedNative->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(reopenedNative->getData()) ==
          RS_Spline::geometryFingerprint(replacement->getData()));
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              reopenedNative->sourceDefinition()->source) == expectedEncoding);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
    if (dwg && !libreDwgReader.isEmpty())
        checkLibreDwgSpline(libreDwgReader, output, reopenedNative->getData());
#endif
    const auto secondOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("high-origin-concave-%1-second.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(reopened, secondOutput, format));
    RS_Graphic reopenedAgain;
    REQUIRE(lc::test::importDrawing(reopenedAgain, secondOutput, format));
    auto* reopenedAgainNative = onlyNative(reopenedAgain);
    REQUIRE(reopenedAgainNative);
    certified(*reopenedAgainNative);
    REQUIRE(reopenedAgainNative->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(reopenedAgainNative->getData()) ==
          RS_Spline::geometryFingerprint(replacement->getData()));
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              reopenedAgainNative->sourceDefinition()->source) == expectedEncoding);
}

TEST_CASE("High-origin concave polyline offsets trim and persist ordinary fragments",
          "[lc-offsetcurve][polyline][concave][high-origin][trim-action][persistence][neck-collapse]") {
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const double coordinate = GENERATE(1e6, 1e9);
    const double angle = GENERATE(0.0, 0.37);
    const int scenario = GENERATE(0, 1, 2);
    const bool dumbbell = scenario == 2;
    const double signedDistance = scenario == 0 ? -.5 : (dumbbell ? .6 : .5);
    CAPTURE(static_cast<int>(format), coordinate, angle, scenario, signedDistance);
    if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CONCAVE_REPRO") &&
        (format != RS2::FormatDXFRW14 || coordinate != 1e9 || angle != 0.0 || scenario != 0))
        return;
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const RS_Vector origin{coordinate, -coordinate};
    const double viewScale = coordinate >= 1e9 ? 2.0 : 10.0;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const auto transform = [&](const RS_Vector& point) {
        return origin + RS_Vector{cosine * point.x - sine * point.y,
                                  sine * point.x + cosine * point.y};
    };
    view.getViewPort()->setOffsetAndFactor(qRound(200. - origin.x * viewScale),
                                          qRound(200. - origin.y * viewScale), viewScale);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic, std::abs(signedDistance), signedDistance < 0.0);
    graphic.select(QList<RS_Entity*>{target}, true);
    auto sourceOwner = std::make_unique<RS_Polyline>(&graphic);
    const std::vector<RS_Vector> vertices = dumbbell
        ? std::vector<RS_Vector>{{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5}, {8, 0}, {12, 0},
                                 {12, 4}, {8, 4}, {8, 2.5}, {4, 2.5}, {4, 4}, {0, 4}}
        : std::vector<RS_Vector>{{0, 0}, {8, 0}, {8, 8}, {6, 8}, {6, 2}, {2, 2}, {2, 8}, {0, 8}};
    for (const RS_Vector& point : vertices) {
        sourceOwner->addVertex(transform(point));
    }
    sourceOwner->setClosed(true);
    sourceOwner->endPolyline();
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();

    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Polyline);
    const RS_Vector sourcePick = transform(dumbbell ? RS_Vector{2, 0} : RS_Vector{4, 0});
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    QStringList updateOutcomes;
    for (const auto& outcome : updateAction->lastReport().outcomes) {
        updateOutcomes << QStringLiteral("target=%1 refusal=%2 exactWorkerWorkKnown=%3")
            .arg(qulonglong(outcome.targetId)).arg(outcome.refusal)
            .arg(outcome.exactWorkerWorkKnown ? QStringLiteral("true") : QStringLiteral("false"));
    }
    INFO("Update from Source report: updated=" << updateAction->lastReport().updated
         << " unchanged=" << updateAction->lastReport().unchanged
         << " refused=" << updateAction->lastReport().refused
         << " sourceRefusal=" << updateAction->lastReport().sourceRefusal.toStdString()
         << " outcomes=" << updateOutcomes.join(QStringLiteral("; ")).toStdString());
    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(target->isDeleted());
    auto* replacement = onlyNative(graphic);
    certified(*replacement);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Polyline);
    CHECK(replacement->sourceDefinition()->signedDistance == signedDistance);
    REQUIRE(graphic.removeEntity(source));

    const double cutterY = dumbbell ? 2.0 : 4.0;
    const double cutterEndX = dumbbell ? 13.0 : 9.0;
    auto* cutter = new RS_Line(&graphic, transform({-1.0, cutterY}),
                               transform({cutterEndX, cutterY}));
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    double trimDistance = 0.0;
    const RS_Vector trimPick = replacement->getNearestPointOnEntity(
        transform(dumbbell ? RS_Vector{10, 3} : RS_Vector{7.5, 6}), true, &trimDistance);
    REQUIRE(trimPick.valid);
    const auto prepared = LC_OffsetCacheTrim::prepare(replacement->getData(), *cutter, {trimPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount, prepared.fragments.size(),
            prepared.work.kernelItems, prepared.work.kernelComparisons,
            prepared.work.intersections.totalBoxPairs,
            prepared.work.intersections.generatedLeaves,
            prepared.work.intersections.generatedItems,
            prepared.work.intersections.orderingComparisons, trimDistance);
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount == (dumbbell ? 2u : 4u));
    if (dumbbell) {
        REQUIRE(prepared.fragments.size() >= 2);
    } else if (signedDistance > 0.0) {
        REQUIRE(prepared.fragments.size() == 1);
    } else {
        REQUIRE(prepared.fragments.size() > 1);
    }
    if (dumbbell) {
        const auto distanceToBoundary = [&vertices](const RS_Vector& point) {
            double closest = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i < vertices.size(); ++i) {
                const auto& a = vertices[i];
                const auto& b = vertices[(i + 1) % vertices.size()];
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double length2 = dx * dx + dy * dy;
                const double t = std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dy) /
                                                length2,
                                            0.0, 1.0);
                closest = std::min(closest, std::hypot(point.x - (a.x + t * dx),
                                                       point.y - (a.y + t * dy)));
            }
            return closest;
        };
        const auto insideSource = [&vertices](const RS_Vector& point) {
            bool inside = false;
            for (std::size_t i = 0, j = vertices.size() - 1; i < vertices.size(); j = i++) {
                const auto& a = vertices[i];
                const auto& b = vertices[j];
                if ((a.y > point.y) != (b.y > point.y) &&
                    point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
                    inside = !inside;
            }
            return inside;
        };
        for (const auto& fragment : prepared.fragments) {
            RS_Spline spline(nullptr, fragment.data);
            double first = 0.0, last = 0.0;
            REQUIRE(spline.getParameterDomain(first, last));
            for (int sample = 0; sample <= 64; ++sample) {
                const RS_Vector world = spline.getPointAt(first + (last - first) * sample / 64.0);
                REQUIRE(world.valid);
                const double dx = world.x - origin.x, dy = world.y - origin.y;
                const RS_Vector local{cosine * dx + sine * dy, -sine * dx + cosine * dy};
                CAPTURE(sample, local.x, local.y);
                CHECK(insideSource(local));
                CHECK(distanceToBoundary(local) == Catch::Approx(0.6).margin(0.02));
            }
        }
    }
    std::vector<std::uint64_t> expectedFragments;
    for (const auto& fragment : prepared.fragments)
        expectedFragments.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedFragments.begin(), expectedFragments.end());

    const auto preTrimCache = RS_Spline::geometryFingerprint(replacement->getData());
    const auto preTrimSource = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
        *replacement->sourceDefinition());
    REQUIRE(preTrimSource);

    TrimActionProbe trim(&context);
    trim.init(0);
    mouse(trim, view, transform({-0.5, cutterY}), true);
    mouse(trim, view, trimPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trim.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    for (const auto& message : context.messages) UNSCOPED_INFO(message.toStdString());
    CHECK(replacement->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    const auto activeFragments = [&]() {
        std::vector<std::uint64_t> fingerprints;
        for (const auto* entity : graphic) {
            if (!entity || entity->isDeleted() || entity == cutter || entity == source) continue;
            REQUIRE(entity->rtti() == RS2::EntitySpline);
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            REQUIRE(spline);
            CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(spline));
            fingerprints.push_back(RS_Spline::geometryFingerprint(spline->getData()));
        }
        std::sort(fingerprints.begin(), fingerprints.end());
        return fingerprints;
    };
    CHECK(activeFragments() == expectedFragments);
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    CHECK(onlyNative(graphic) == replacement);
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) == preTrimCache);
    REQUIRE(replacement->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
              *replacement->sourceDefinition()) == preTrimSource);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    CHECK(activeFragments() == expectedFragments);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("high-origin-concave-trim-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    std::vector<std::uint64_t> reopenedFragments;
    for (const auto* entity : reopened) {
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            spline && entity->rtti() == RS2::EntitySpline) {
            CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(spline));
            reopenedFragments.push_back(RS_Spline::geometryFingerprint(spline->getData()));
        }
    }
    std::sort(reopenedFragments.begin(), reopenedFragments.end());
    CHECK(reopenedFragments == expectedFragments);
#ifdef DWGSUPPORT
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
    if (dwg && !libreDwgReader.isEmpty()) {
        for (const auto& entity : prepared.fragments)
            checkLibreDwgSpline(libreDwgReader, output, entity.data);
    }
#endif
    const auto secondOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("high-origin-concave-trim-%1-second.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(reopened, secondOutput, format));
    RS_Graphic reopenedAgain;
    REQUIRE(lc::test::importDrawing(reopenedAgain, secondOutput, format));
    std::vector<std::uint64_t> secondPassFragments;
    for (const auto* entity : reopenedAgain) {
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            spline && entity->rtti() == RS2::EntitySpline)
            secondPassFragments.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(secondPassFragments.begin(), secondPassFragments.end());
    CHECK(secondPassFragments == expectedFragments);
}
