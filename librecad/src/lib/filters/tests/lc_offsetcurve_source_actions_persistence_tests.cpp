/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Offset source actions persist through files: updates, restores, transforms and replacements.

#include "lc_offsetcurve_source_actions_persistence_fixture.h"

TEST_CASE("I UI registered source actions persist updated native and restored ellipse through R2018",
          "[lc-offsetcurve][i-ui][persistence][dxf][dwg]") {
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    const auto format = GENERATE(RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG2018;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(20, 20, 30.);
    Context context;
    context.setDocumentAndView(&graphic, &view);
    auto* curve = native(graphic);
    auto* layer = new RS_Layer("I_UI_SOURCE_ACTIONS");
    graphic.addLayer(layer);
    curve->setLayer(layer);
    const RS_Pen pen(RS_Color(17, 31, 47), RS2::Width11, RS2::SolidLine);
    curve->setPen(pen);
    const auto before = curve->definition();
    auto expected = before;
    expected.basis.center = {4, 8};
    expected.basis.ratio = .8;
    auto* source = new RS_Ellipse(&graphic, expected.basis);
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    if (!curve->isSelected()) graphic.select(QList<RS_Entity*>{curve}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    const auto fingerprint = RS_Spline::geometryFingerprint(curve->getData());
    const auto count = graphic.count();
    for (unsigned i = 0; i < 3; ++i) mouse(*update, view, {5, 8}, false);
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == fingerprint);
    CHECK(graphic.count() == count);
    {
        struct Cursor {
            Cursor() { QApplication::setOverrideCursor(Qt::CrossCursor); }
            ~Cursor() { QApplication::restoreOverrideCursor(); }
        } cursor;
        mouse(*update, view, {5, 8}, true);
        REQUIRE(QApplication::overrideCursor());
        CHECK(QApplication::overrideCursor()->shape() == Qt::CrossCursor);
    }
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    lc::test::awaitUpdate(*updateAction);
    CHECK(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(curve->isDeleted());
    auto* updated = onlyNative(graphic);
    certified(*updated);
    basisEquals(updated->definition().basis, expected.basis);
    expected = updated->definition();
    // Removing the picked source must not affect the value-owned native basis.
    REQUIRE(graphic.removeEntity(source));
    if (!updated->isSelected()) graphic.select(QList<RS_Entity*>{updated}, true);
    auto restore = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveRestoreOriginal, &context);
    REQUIRE(restore);
    restore->init(0);
    auto* restoreAction = dynamic_cast<LC_ActionOffsetCurveRestoreOriginal*>(restore.get());
    REQUIRE(restoreAction);
    CHECK(restoreAction->lastReport().restored == 1);
    CHECK(restoreAction->lastReport().refused == 0);
    CHECK_FALSE(updated->isDeleted());

    const auto saveOpen = [&](const QString& stem, int ellipses) {
        const QString file = directory.filePath(stem + (dwg ? ".dwg" : ".dxf"));
        const auto path = std::filesystem::path(file.toStdString());
        const auto cache = RS_Spline::geometryFingerprint(updated->getData());
        const auto members = graphic.count();
        REQUIRE(lc::test::exportDrawing(graphic, path, format));
        CHECK(RS_Spline::geometryFingerprint(updated->getData()) == cache);
        CHECK(graphic.count() == members);
        basisEquals(updated->definition().basis, expected.basis);
        QFile bytes(file);
        REQUIRE(bytes.open(QIODevice::ReadOnly));
        const auto header = bytes.read(dwg ? 6 : bytes.size());
        if (dwg) CHECK(header == "AC1032");
        else { CHECK(header.contains("$ACADVER")); CHECK(header.contains("AC1032")); }
        RS_Graphic loaded;
        REQUIRE(lc::test::importDrawing(loaded, path, format));
        reopened(loaded, expected, ellipses, pen, layer->getName());
    };
    saveOpen("updated-and-restored", 1);
    REQUIRE(graphic.undo()); // only Restore Original
    CHECK_FALSE(updated->isDeleted());
    basisEquals(updated->definition().basis, expected.basis);
    saveOpen("updated-with-restoration-undone", 0);
    REQUIRE(graphic.redo());
    saveOpen("updated-with-restoration-redone", 1);
    REQUIRE(graphic.undo());
    REQUIRE(graphic.undo()); // Update from Source is a separate single step
    CHECK_FALSE(curve->isDeleted());
    CHECK(updated->isDeleted());
    basisEquals(curve->definition().basis, before.basis);
    CHECK_FALSE(graphic.undo());
}

TEST_CASE("C3c macOS fixture writer emits the R2018 editable ellipse carrier",
          "[lc-offsetcurve][c3c-fixture-writer]") {
    REQUIRE(lc::test::application());
    if (QSysInfo::kernelType() != QStringLiteral("darwin"))
        SKIP("the committed C3c fixture is authored on macOS");
    const QString output = qEnvironmentVariable("LIBRECAD_C3C_FIXTURE_OUTPUT");
    if (output.isEmpty()) SKIP("set LIBRECAD_C3C_FIXTURE_OUTPUT to intentionally generate the fixture");

    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* curve = native(graphic);
    auto* layer = new RS_Layer("C3C_SOURCE");
    graphic.addLayer(layer);
    curve->setLayer(layer);
    curve->setPen(RS_Pen(RS_Color(17, 31, 47), RS2::Width11, RS2::SolidLine));

    const auto path = std::filesystem::path(output.toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
    QFile file(output);
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    CHECK(bytes.contains("$ACADVER"));
    CHECK(bytes.contains("AC1032"));
    CHECK(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).size() == 32);
}

TEST_CASE("C3c macOS-authored carrier survives read edit undo redo and file reopen",
          "[lc-offsetcurve][c3c][platform-fixture]") {
    REQUIRE(lc::test::application());
    const auto fixture = std::filesystem::path(__FILE__).parent_path() /
        "testdata" / "offsetcurve_cache_repro" / "offset-ellipse-source-action-r2018.dxf";
    QFile input(lc::test::toQString(fixture));
    REQUIRE(input.open(QIODevice::ReadOnly));
    const QByteArray inputBytes = input.readAll();
    const QString inputSha = QString::fromLatin1(
        QCryptographicHash::hash(inputBytes, QCryptographicHash::Sha256).toHex());
    input.close();
    CHECK(inputBytes.size() == 19781);
    CHECK(inputSha == QStringLiteral("435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22"));

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    const auto inputPath = std::filesystem::path(input.fileName().toStdString());
    REQUIRE(lc::test::importDrawing(graphic, inputPath, RS2::FormatDXFRW2018));
    graphic.onLoadingCompleted();
    auto* curve = onlyNative(graphic);
    certified(*curve);
    REQUIRE(curve->hasEditableDefinition());
    const auto expected = curve->definition();
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(curve->getData());
    CHECK(QString::number(cacheFingerprint, 16) == QStringLiteral("7a35cffa0c8578d7"));
    REQUIRE(curve->getLayer(true));
    const QString layerName = curve->getLayer(true)->getName();
    const RS_Pen pen = curve->getPen(true);
    const QString codeSha = qEnvironmentVariable("GITHUB_SHA");
    QJsonArray saves;

    const auto saveOpen = [&](const QString& stem, int ellipses) {
        const QString outputPath = directory.filePath(stem + QStringLiteral(".dxf"));
        const auto path = std::filesystem::path(outputPath.toStdString());
        REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
        CHECK(RS_Spline::geometryFingerprint(curve->getData()) == cacheFingerprint);
        QFile output(outputPath);
        REQUIRE(output.open(QIODevice::ReadOnly));
        const QByteArray bytes = output.readAll();
        const QString outputSha = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());

        RS_Graphic loaded;
        loaded.initForNewDocument();
        REQUIRE(lc::test::importDrawing(loaded, path, RS2::FormatDXFRW2018));
        loaded.onLoadingCompleted();
        auto* reopenedCurve = onlyNative(loaded);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) == cacheFingerprint);
        reopened(loaded, expected, ellipses, pen, layerName);

        QJsonObject save;
        save.insert(QStringLiteral("state"), stem);
        save.insert(QStringLiteral("sha256"), outputSha);
        save.insert(QStringLiteral("native_cache_fingerprint"),
                    QString::number(cacheFingerprint, 16));
        save.insert(QStringLiteral("native_outcome"), QStringLiteral("native editable"));
        save.insert(QStringLiteral("ellipse_count_after_reopen"), ellipses);
        saves.append(save);
    };

    saveOpen(QStringLiteral("macos-input-no-edit"), 0);
    if (!curve->isSelected()) graphic.select(QList<RS_Entity*>{curve}, true);
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    Context context;
    context.setDocumentAndView(&graphic, &view);
    auto restore = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveRestoreOriginal, &context);
    REQUIRE(restore);
    restore->init(0);
    auto* restoreAction = dynamic_cast<LC_ActionOffsetCurveRestoreOriginal*>(restore.get());
    REQUIRE(restoreAction);
    CHECK(restoreAction->lastReport().restored == 1);
    CHECK(restoreAction->lastReport().refused == 0);
    saveOpen(QStringLiteral("after-restore"), 1);

    REQUIRE(graphic.undo());
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == cacheFingerprint);
    saveOpen(QStringLiteral("after-undo"), 0);
    REQUIRE(graphic.redo());
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == cacheFingerprint);
    saveOpen(QStringLiteral("after-redo"), 1);

    const QString receiptPath = qEnvironmentVariable("LIBRECAD_C3C_RECEIPT");
    if (!receiptPath.isEmpty()) {
        QJsonObject receipt;
        receipt.insert(QStringLiteral("candidate_sha"), codeSha);
        receipt.insert(QStringLiteral("platform"), QSysInfo::productType());
        receipt.insert(QStringLiteral("architecture"), QSysInfo::currentCpuArchitecture());
        receipt.insert(QStringLiteral("input_sha256"), inputSha);
        receipt.insert(QStringLiteral("input_bytes"), static_cast<int>(inputBytes.size()));
        receipt.insert(QStringLiteral("native_cache_fingerprint"),
                       QString::number(cacheFingerprint, 16));
        QJsonObject geometry;
        geometry.insert(QStringLiteral("center_x"), expected.basis.center.x);
        geometry.insert(QStringLiteral("center_y"), expected.basis.center.y);
        geometry.insert(QStringLiteral("major_x"), expected.basis.majorP.x);
        geometry.insert(QStringLiteral("major_y"), expected.basis.majorP.y);
        geometry.insert(QStringLiteral("ratio"), expected.basis.ratio);
        geometry.insert(QStringLiteral("start_angle"), expected.basis.angle1);
        geometry.insert(QStringLiteral("end_angle"), expected.basis.angle2);
        geometry.insert(QStringLiteral("distance"), expected.distance);
        geometry.insert(QStringLiteral("toward_center"), expected.towardCentre);
        geometry.insert(QStringLiteral("cache_reversed"), expected.cacheReversed);
        geometry.insert(QStringLiteral("relative_tolerance"), expected.relTolerance);
        receipt.insert(QStringLiteral("definition_geometry"), geometry);
        QJsonObject attributes;
        attributes.insert(QStringLiteral("layer"), layerName);
        const RS_Color color = pen.getColor();
        attributes.insert(QStringLiteral("color_rgb"), QJsonArray{color.red(), color.green(), color.blue()});
        attributes.insert(QStringLiteral("color_flags"), static_cast<int>(color.getFlags()));
        attributes.insert(QStringLiteral("line_width"), static_cast<int>(pen.getWidth()));
        attributes.insert(QStringLiteral("line_type"), static_cast<int>(pen.getLineType()));
        receipt.insert(QStringLiteral("attributes"), attributes);
        receipt.insert(QStringLiteral("states"), saves);
        QFile receiptFile(receiptPath);
        REQUIRE(receiptFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        REQUIRE(receiptFile.write(QJsonDocument(receipt).toJson(QJsonDocument::Indented)) > 0);
    }
}

TEST_CASE("I Update from Source preserves every typed source through five DXF and DWG formats",
          "[lc-offsetcurve][i-ui][persistence][dxf][dwg][typed][matrix]") {
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    const auto kind = GENERATE(SourceKind::Line, SourceKind::Arc, SourceKind::Circle, SourceKind::Ellipse,
        SourceKind::Spline, SourceKind::SplinePoints, SourceKind::Parabola,
        SourceKind::BoundedHyperbola, SourceKind::Polyline);
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
        RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    const QByteArray expectedVersion = (format == RS2::FormatDXFRW14) ? "AC1014" :
        (format == RS2::FormatDXFRW2000 || format == RS2::FormatDWG) ? "AC1015" : "AC1032";
    CAPTURE(static_cast<int>(kind), static_cast<int>(format));

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(20, 20, 30.);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic);
    const auto originalDefinition = target->definition();
    const double expectedSignedDistance = originalDefinition.towardCentre ?
        -originalDefinition.distance : originalDefinition.distance;
    const RS_Pen pen(RS_Color(255, 0, 0), RS2::WidthDefault, RS2::SolidLine);
    target->setPen(pen);
    auto geometry = sourceGeometry(kind);
    REQUIRE(geometry.isWellFormed());
    auto sourceOwner = geometry.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = sourceOwner.get();
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    sourceOwner.release();
    const auto expectedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(expectedSource);

    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(kind);
    const auto pick = sourcePickPoint(kind);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, pick, false);
    const auto fingerprint = RS_Spline::geometryFingerprint(target->getData());
    mouse(*update, view, pick, true);
    lc::test::awaitUpdate(*updateAction);

    const auto& report = updateAction->lastReport();
    INFO("source refusal: " << report.sourceRefusal.toStdString()
         << "; outcome count: " << report.outcomes.size()
         << "; first outcome refusal: " << (report.outcomes.isEmpty()
                 ? std::string{"none"} : report.outcomes.front().refusal.toStdString()));
    CHECK(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(target->isDeleted());
    auto* updated = onlyNative(graphic);
    certified(*updated);
    CHECK(updated->getPen(true) == pen);
    const auto definition = updated->sourceDefinition();
    if (kind == SourceKind::Ellipse) {
        CHECK_FALSE(definition);
        CHECK(updated->definition().distance == originalDefinition.distance);
        basisEquals(updated->definition().basis, std::get<RS_EllipseData>(expectedSource->value));
    } else {
        REQUIRE(definition);
        CHECK(definition->source.kind() == kind);
        CHECK(definition->signedDistance == expectedSignedDistance);
        CHECK(definition->relativeTolerance == originalDefinition.relTolerance);
        CHECK(definition->cacheReversed == originalDefinition.cacheReversed);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(definition->source) ==
              LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedSource));
    }

    const auto file = std::filesystem::path(directory.filePath(
        QStringLiteral("updated-%1").arg(static_cast<int>(kind)) + (dwg ? ".dwg" : ".dxf")).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, file, format));
    QFile bytes(QString::fromStdString(file.string()));
    REQUIRE(bytes.open(QIODevice::ReadOnly));
    const auto header = bytes.read(dwg ? 6 : bytes.size());
    if (dwg) CHECK(header == expectedVersion);
    else { CHECK(header.contains("$ACADVER")); CHECK(header.contains(expectedVersion)); }
#ifdef DWGSUPPORT
    if (dwg && !libreDwgReader.isEmpty())
        checkLibreDwgSpline(libreDwgReader, file, updated->getData());
#endif
    CHECK(RS_Spline::geometryFingerprint(updated->getData()) != fingerprint);
    RS_Graphic loaded;
    REQUIRE(lc::test::importDrawing(loaded, file, format));
    auto* reopenedCurve = onlyNative(loaded);
    certified(*reopenedCurve);
    CHECK(reopenedCurve->getPen(true) == pen);
    const auto reopenedDefinition = reopenedCurve->sourceDefinition();
    if (kind == SourceKind::Ellipse) {
        CHECK_FALSE(reopenedDefinition);
        CHECK(reopenedCurve->definition().distance == originalDefinition.distance);
        basisEquals(reopenedCurve->definition().basis, std::get<RS_EllipseData>(expectedSource->value));
    } else {
        REQUIRE(reopenedDefinition);
        CHECK(reopenedDefinition->source.kind() == kind);
        CHECK(reopenedDefinition->signedDistance == expectedSignedDistance);
        CHECK(reopenedDefinition->relativeTolerance == originalDefinition.relTolerance);
        CHECK(reopenedDefinition->cacheReversed == originalDefinition.cacheReversed);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(reopenedDefinition->source) ==
              LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedSource));
    }
}

TEST_CASE("I transformed near-boundary fit-point source persists as an editable offset",
          "[lc-offsetcurve][i-ui][persistence][dxf][dwg][typed][fit-points][conditioning]") {
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
        RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const std::size_t transformIndex = GENERATE(std::size_t{0}, std::size_t{1}, std::size_t{2});
    const std::size_t profileIndex = GENERATE(std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{3},
        std::size_t{4}, std::size_t{5}, std::size_t{6}, std::size_t{7}, std::size_t{8}, std::size_t{9});
    const bool closed = (profileIndex >= 4 && profileIndex <= 7) || profileIndex == 9;
    const bool towardCentre = GENERATE(false, true);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const std::array<double, 3> scales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> origins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    const double scale = scales[transformIndex];
    const RS_Vector origin = origins[transformIndex] * scale;
    const bool reflected = transformIndex == 2;
    const double zoom = 30.0 / scale;
    view.getViewPort()->setOffsetAndFactor(qRound(200.0 - origin.x * zoom),
                                          qRound(200.0 - origin.y * zoom), zoom);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    const double gap = profileIndex < 4 ? 2e-4
        : profileIndex < 8 ? 2e-3
        : closed ? 5.1e-4 : 5.1e-5;
    const double distanceScale = profileIndex < 4 ? .002
        : profileIndex < 8 ? .02
        : closed ? .2 : .02;
    const double distance = distanceScale * scale;
    auto* target = native(graphic, distance, towardCentre);
    target->setLayer(graphic.findLayer("0"));
    const RS_Pen pen(RS_Color(255, 0, 0), RS2::WidthDefault, RS2::SolidLine);
    target->setPen(pen);
    const auto expectedDistance = target->definition().towardCentre
        ? -target->definition().distance : target->definition().distance;

    LC_SplinePointsData data{closed, false};
    data.fitTolerance = 1e-8 * scale;
    if (profileIndex == 0)
        data.splinePoints = {{0, 0}, {gap, 0}, {1, 1}, {2, 0}, {3, 1}};
    else if (profileIndex == 1 || profileIndex == 3)
        data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
    else if (profileIndex == 2)
        data.splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + gap, 1}};
    else if (profileIndex == 4)
        data.splinePoints = {{0, 0}, {gap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    else if (profileIndex == 5)
        data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    else if (profileIndex == 6)
        data.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + gap, 8}, {4, 13}, {-3, 8}};
    else if (profileIndex == 7)
        data.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, gap}};
    else if (closed)
        data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    else
        data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
    if (profileIndex == 3) std::reverse(data.splinePoints.begin(), data.splinePoints.end());
    for (RS_Vector& point : data.splinePoints) {
        point.x = origin.x + scale * point.x;
        point.y = origin.y + scale * (reflected ? -point.y : point.y);
    }
    const LC_OffsetSourceGeometry expectedSource{data};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = sourceOwner.get();
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    sourceOwner.release();
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedSource);
    REQUIRE(expectedEncoding);

    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::SplinePoints);
    const RS_Vector pick = data.splinePoints[2];
    CAPTURE(format, profileIndex, closed, towardCentre, scale, origin.x, origin.y, reflected,
            gap, distance, pick.x, pick.y);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, pick, false);
    mouse(*update, view, pick, true);
    lc::test::awaitUpdate(*updateAction);
    CHECK(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(target->isDeleted());

    auto* updated = onlyNative(graphic);
    certified(*updated);
    REQUIRE(updated->hasGeneralizedSourceDefinition());
    REQUIRE(updated->sourceDefinition());
    CHECK(updated->sourceDefinition()->source.kind() == SourceKind::SplinePoints);
    CHECK(updated->sourceDefinition()->signedDistance == expectedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(updated->sourceDefinition()->source) ==
          expectedEncoding);
    CHECK(updated->getPen(true) == pen);

    const QString file = directory.filePath(QStringLiteral("fit-point-%1").arg(static_cast<int>(format)) +
                                             (dwg ? ".dwg" : ".dxf"));
    const auto path = std::filesystem::path(file.toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, path, format));
#ifdef DWGSUPPORT
    if (dwg && !libreDwgReader.isEmpty())
        checkLibreDwgSpline(libreDwgReader, path, updated->getData());
#endif
    RS_Graphic reopenedGraphic;
    REQUIRE(lc::test::importDrawing(reopenedGraphic, path, format));
    auto* reopenedCurve = onlyNative(reopenedGraphic);
    certified(*reopenedCurve);
    REQUIRE(reopenedCurve->hasGeneralizedSourceDefinition());
    REQUIRE(reopenedCurve->sourceDefinition());
    CHECK(reopenedCurve->sourceDefinition()->source.kind() == SourceKind::SplinePoints);
    CHECK(reopenedCurve->sourceDefinition()->signedDistance == expectedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(reopenedCurve->sourceDefinition()->source) ==
          expectedEncoding);
    CHECK(reopenedCurve->getPen(true) == pen);
    CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
          RS_Spline::geometryFingerprint(updated->getData()));
}

TEST_CASE("I thin hyperbola cusp-boundary source persists as an editable offset",
          "[lc-offsetcurve][i-ui][persistence][dxf][dwg][typed][hyperbola][cusp]") {
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    const double ratio = GENERATE(.05, .2);
    const bool oppositeBranch = GENERATE(false, true);
    const bool reverseBounds = GENERATE(false, true);
    const bool towardCentre = GENERATE(false, true);
    const double fraction = GENERATE(.5, 1.0, 1.5);
    const std::size_t transformIndex = GENERATE(std::size_t{0}, std::size_t{1}, std::size_t{2});
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
        RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const std::array<double, 3> scales{{1e-3, 1.0, 1e4}};
    const std::array<RS_Vector, 3> origins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    const double scale = scales[transformIndex];
    const RS_Vector origin = origins[transformIndex] * scale;
    const double zoom = 30.0 / scale;
    view.getViewPort()->setOffsetAndFactor(qRound(200.0 - origin.x * zoom),
                                          qRound(200.0 - origin.y * zoom), zoom);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    constexpr double semiMajor = 10.0;
    constexpr double axisAngle = .37;
    const double vertexRadius = semiMajor * scale * ratio * ratio;
    const double distance = fraction * vertexRadius;
    const LC_HyperbolaData data{origin,
        {semiMajor * scale * std::cos(axisAngle), semiMajor * scale * std::sin(axisAngle)},
        ratio, reverseBounds ? .4 : -.4, reverseBounds ? -.4 : .4, oppositeBranch};
    LC_Hyperbola hyperbola(nullptr, data);
    REQUIRE(hyperbola.isValid());
    const auto expectedSource = LC_OffsetSourceGeometry::capture(hyperbola);
    REQUIRE(expectedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedSource);
    REQUIRE(expectedEncoding);

    auto* target = native(graphic, distance, towardCentre);
    target->setLayer(graphic.findLayer("0"));
    const RS_Pen pen(RS_Color(255, 0, 0), RS2::WidthDefault, RS2::SolidLine);
    target->setPen(pen);
    const double expectedDistance = towardCentre ? -distance : distance;

    auto sourceOwner = expectedSource->makeEntity();
    REQUIRE(sourceOwner);
    auto* source = sourceOwner.get();
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    sourceOwner.release();
    const auto picked = dynamic_cast<const LC_Hyperbola*>(source);
    REQUIRE(picked);
    const RS_Vector pick = picked->getPrimaryVertex();
    REQUIRE(pick.valid);

    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::BoundedHyperbola);
    CAPTURE(ratio, oppositeBranch, reverseBounds, towardCentre, fraction, format, transformIndex,
            scale, origin.x, origin.y, vertexRadius, distance, pick.x, pick.y);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, pick, false);
    mouse(*update, view, pick, true);
    lc::test::awaitUpdate(*updateAction);
    CHECK(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(target->isDeleted());

    auto* updated = onlyNative(graphic);
    certified(*updated);
    REQUIRE(updated->hasGeneralizedSourceDefinition());
    REQUIRE(updated->sourceDefinition());
    CHECK(updated->sourceDefinition()->source.kind() == SourceKind::BoundedHyperbola);
    CHECK(updated->sourceDefinition()->signedDistance == expectedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(updated->sourceDefinition()->source) ==
          expectedEncoding);
    CHECK(updated->getPen(true) == pen);

    const QString file = directory.filePath(QStringLiteral("hyperbola-%1").arg(static_cast<int>(format)) +
                                             (dwg ? ".dwg" : ".dxf"));
    const auto path = std::filesystem::path(file.toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, path, format));
#ifdef DWGSUPPORT
    if (dwg && !libreDwgReader.isEmpty())
        checkLibreDwgSpline(libreDwgReader, path, updated->getData());
#endif
    RS_Graphic reopenedGraphic;
    REQUIRE(lc::test::importDrawing(reopenedGraphic, path, format));
    auto* reopenedCurve = onlyNative(reopenedGraphic);
    certified(*reopenedCurve);
    REQUIRE(reopenedCurve->hasGeneralizedSourceDefinition());
    REQUIRE(reopenedCurve->sourceDefinition());
    CHECK(reopenedCurve->sourceDefinition()->source.kind() == SourceKind::BoundedHyperbola);
    CHECK(reopenedCurve->sourceDefinition()->signedDistance == expectedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(reopenedCurve->sourceDefinition()->source) ==
          expectedEncoding);
    CHECK(reopenedCurve->getPen(true) == pen);
    CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
          RS_Spline::geometryFingerprint(updated->getData()));
}

TEST_CASE("I trimmed every typed source family to plain fragments",
          "[lc-offsetcurve][trim-action][typed-source][all-source-kinds]") {
    const auto kind = GENERATE(SourceKind::Line, SourceKind::Arc, SourceKind::Circle,
        SourceKind::Ellipse, SourceKind::Spline, SourceKind::SplinePoints,
        SourceKind::Parabola, SourceKind::BoundedHyperbola, SourceKind::Polyline);
    const unsigned fitPointVariant = kind == SourceKind::SplinePoints
        ? GENERATE(0u, 1u, 2u, 3u) : 0u;
    const unsigned parabolaVariant = kind == SourceKind::Parabola
        ? GENERATE(0u, 1u, 2u, 3u, 4u, 5u, 6u) : 0u;
    const unsigned parabolaClusterProfile =
        kind == SourceKind::Parabola && parabolaVariant == 6 ? GENERATE(0u, 1u, 2u) : 0u;
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
    CAPTURE(kind);
    CAPTURE(fitPointVariant);
    CAPTURE(parabolaVariant);
    CAPTURE(parabolaClusterProfile);
    CAPTURE(static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    constexpr double fitTransformScale = 0.5;
    constexpr double fitTransformAngle = 0.41;
    const RS_Vector fitTransformOrigin{-18.0, 27.0};
    const double fitZoom = fitPointVariant == 3 ? 15.0 / fitTransformScale : 15.0;
    const RS_Vector viewOrigin = fitPointVariant == 3 ? fitTransformOrigin : RS_Vector{};
    view.getViewPort()->setOffsetAndFactor(qRound(200.0 - viewOrigin.x * fitZoom),
        qRound(200.0 - viewOrigin.y * fitZoom),
        kind == SourceKind::SplinePoints && fitPointVariant != 0 ? fitZoom : 30.);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    constexpr double semiMajor = 10.0;
    constexpr double ratio = .2;
    constexpr double vertexRadius = semiMajor * ratio * ratio;
    const double distance = kind == SourceKind::BoundedHyperbola ? .5 * vertexRadius : .05;
    auto* target = native(graphic, distance);
    LC_OffsetSourceGeometry sourceData = kind == SourceKind::BoundedHyperbola
        ? LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {semiMajor, 0}, ratio, -.4, .4, false}}
        : sourceGeometry(kind);
    if (kind == SourceKind::Parabola && parabolaVariant != 0) {
        std::array<RS_Vector, 3> controls{{{-1.3, 1.0}, {0.25, -0.7}, {1.2, 1.4}}};
        if (parabolaVariant == 6) {
            const std::array<std::array<RS_Vector, 3>, 3> clusteredProfiles{{
                {{{-2.0, 1.0}, {0.0, -1.0}, {2.0, 1.0}}},
                {{{-1.6, 0.8}, {0.3, -0.7}, {2.2, 1.5}}},
                {{{0.0, 0.0}, {1.0, 2.0}, {2.2, 0.4}}},
            }};
            const auto& clusteredControls = clusteredProfiles[parabolaClusterProfile];
            const auto pointAt = [&](const double t) {
                const double mt = 1.0 - t;
                return clusteredControls[0] * (mt * mt) +
                       clusteredControls[1] * (2.0 * mt * t) +
                       clusteredControls[2] * (t * t);
            };
            std::vector<RS_Vector> samples;
            for (const double t : {0.0, 0.95, 0.995, 1.0})
                samples.push_back(pointAt(t));
            const auto candidates = LC_ParabolaData::From4Points(samples);
            const std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
            const auto candidate = std::find_if(candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData& value) {
                    if (!value.isValid()) return false;
                    return std::all_of(independentParameters.begin(), independentParameters.end(),
                        [&](const double t) {
                            const RS_Vector expected = pointAt(t);
                            return value.fromX(value.findX(expected)).distanceTo(expected) < 1e-8;
                        });
                });
            REQUIRE(candidate != candidates.end());
            sourceData = LC_OffsetSourceGeometry{*candidate};
        } else if (parabolaVariant == 2) {
            controls = {{{-1.0, 1.0}, {0.0, -1.0}, {1.0, 1.0}}};
            constexpr double scale = 0.7;
            constexpr double angle = 0.41;
            const double cosine = std::cos(angle);
            const double sine = std::sin(angle);
            const RS_Vector origin{-0.35, 0.2};
            for (RS_Vector& point : controls) {
                const double x = point.x;
                const double y = point.y;
                point = {origin.x + scale * (x * cosine - y * sine),
                         origin.y + scale * (x * sine + y * cosine)};
            }
            std::reverse(controls.begin(), controls.end());
        }
        if (parabolaVariant >= 3) {
            const double slope = parabolaVariant == 3 ? 1e-8
                : parabolaVariant == 4 ? 1e-10 : 1e-14;
            sourceData = LC_OffsetSourceGeometry{LC_ParabolaData::FromEndPointsTangents(
                {{{-5.0, 0.0}, {5.0, 0.0}}}, {{{1.0, slope}, {1.0, -slope}}})};
        } else if (parabolaVariant != 6) {
            sourceData = LC_OffsetSourceGeometry{LC_ParabolaData{controls}};
        }
    }
    if (kind == SourceKind::SplinePoints && fitPointVariant != 0) {
        LC_SplinePointsData fitPoints{true, false};
        const double gap = fitPointVariant == 1 ? 0.0 : 5.1e-4;
        fitPoints.splinePoints = fitPointVariant == 1
            ? std::vector<RS_Vector>{{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}}
            : std::vector<RS_Vector>{{0, 0}, {10, 0}, {10.0 + gap, 0},
                                     {13, 8}, {4, 13}, {-3, 8}};
        if (fitPointVariant == 3) {
            const double cosine = std::cos(fitTransformAngle);
            const double sine = std::sin(fitTransformAngle);
            for (RS_Vector& point : fitPoints.splinePoints) {
                const double x = point.x;
                const double y = -point.y;
                point = {fitTransformOrigin.x + fitTransformScale * (x * cosine - y * sine),
                         fitTransformOrigin.y + fitTransformScale * (x * sine + y * cosine)};
            }
            std::reverse(fitPoints.splinePoints.begin(), fitPoints.splinePoints.end());
            fitPoints.fitTolerance = 1e-4;
        }
        sourceData = LC_OffsetSourceGeometry{std::move(fitPoints)};
    }
    auto sourceOwner = sourceData.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = sourceOwner.get();
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    sourceOwner.release();
    const auto expectedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(expectedSource);
    const auto expectedSourceEncoding =
        LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedSource);
    REQUIRE(expectedSourceEncoding);
    graphic.select(QList<RS_Entity*>{target}, true);

    auto update = LC_ActionsHandlerFactory::createActionInstance(RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(kind);
    RS_Vector sourcePick = kind == SourceKind::BoundedHyperbola
        ? RS_Vector{semiMajor, 0} : sourcePickPoint(kind);
    if (kind == SourceKind::Parabola) {
        const auto* parabola = dynamic_cast<const LC_Parabola*>(source);
        REQUIRE(parabola);
        sourcePick = parabola->getVertex();
    }
    if (kind == SourceKind::SplinePoints && fitPointVariant != 0) {
        double sourceDistance = 0.0;
        RS_Vector pickTarget{10.0, 0.0};
        if (fitPointVariant == 3) {
            const double cosine = std::cos(fitTransformAngle);
            const double sine = std::sin(fitTransformAngle);
            pickTarget = {fitTransformOrigin.x + fitTransformScale * (10.0 * cosine),
                          fitTransformOrigin.y + fitTransformScale * (10.0 * sine)};
        }
        sourcePick = source->getNearestPointOnEntity(pickTarget, true, &sourceDistance);
        REQUIRE(sourcePick.valid);
        CHECK(sourceDistance >= 0.0);
    }
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);
    REQUIRE(updateAction->lastReport().updated == 1);
    auto* nativeCurve = onlyNative(graphic);
    if (kind == SourceKind::Ellipse) {
        REQUIRE(nativeCurve->hasEditableDefinition());
        CHECK_FALSE(nativeCurve->hasGeneralizedSourceDefinition());
    }
    else {
        REQUIRE(nativeCurve->hasGeneralizedSourceDefinition());
        REQUIRE(nativeCurve->sourceDefinition());
        CHECK(nativeCurve->sourceDefinition()->source.kind() == kind);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  nativeCurve->sourceDefinition()->source) == expectedSourceEncoding);
    }
    REQUIRE(graphic.removeEntity(source));

    double parameterStart = 0.0;
    double parameterEnd = 0.0;
    REQUIRE(nativeCurve->getParameterDomain(parameterStart, parameterEnd));
    LC_CurveJet jet;
    const double cutFraction = kind == SourceKind::BoundedHyperbola ? .75 :
        kind == SourceKind::Polyline ? .68 : .5;
    const double targetFraction = kind == SourceKind::Parabola ? .9 :
        kind == SourceKind::Polyline ? .15 : .1;
    const double cutParameter = parameterStart + cutFraction * (parameterEnd - parameterStart);
    REQUIRE(nativeCurve->tryEvaluateJet(cutParameter, LC_CurveEvaluationSide::Interior, jet));
    RS_Vector cutterDirection{-jet.first.y, jet.first.x};
    REQUIRE(cutterDirection.magnitude() > 0.0);
    cutterDirection = cutterDirection / cutterDirection.magnitude();
    if (kind == SourceKind::Circle || kind == SourceKind::Ellipse) {
        RS_Vector tangent = jet.first / jet.first.magnitude();
        cutterDirection += tangent;
        REQUIRE(cutterDirection.magnitude() > 0.0);
        cutterDirection = cutterDirection / cutterDirection.magnitude() * 12.0;
    }
    else if (kind != SourceKind::SplinePoints || fitPointVariant == 0) cutterDirection *= .5;
    RS_Vector cutterStart = jet.point - cutterDirection;
    RS_Vector cutterEnd = jet.point + cutterDirection;
    RS_Vector cutterPick = jet.point + cutterDirection * .75;
    if (kind == SourceKind::SplinePoints && fitPointVariant != 0) {
        cutterStart = {5.0, -5.0};
        cutterEnd = {5.0, 18.0};
        cutterPick = {5.0, 6.5};
        if (fitPointVariant == 3) {
            const double cosine = std::cos(fitTransformAngle);
            const double sine = std::sin(fitTransformAngle);
            const auto transform = [&](const RS_Vector& point) {
                const double y = -point.y;
                return RS_Vector{fitTransformOrigin.x + fitTransformScale * (point.x * cosine - y * sine),
                                 fitTransformOrigin.y + fitTransformScale * (point.x * sine + y * cosine)};
            };
            cutterStart = transform(cutterStart);
            cutterEnd = transform(cutterEnd);
            cutterPick = transform(cutterPick);
        }
    }
    auto* cutter = new RS_Line(&graphic, cutterStart, cutterEnd);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    const RS_Vector targetPick = nativeCurve->getPointAt(
        parameterStart + targetFraction * (parameterEnd - parameterStart));
    REQUIRE(targetPick.valid);
    if (kind == SourceKind::SplinePoints && fitPointVariant != 0) {
        const auto preparedTrim = LC_OffsetCacheTrim::prepare(nativeCurve->getData(), *cutter, {targetPick});
        CAPTURE(fitPointVariant, static_cast<int>(preparedTrim.refusal), preparedTrim.rootCount,
                nativeCurve->getData().m_closedFlag);
        REQUIRE(preparedTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
    }
    TrimActionProbe trim(&context);
    trim.init(0);
    mouse(trim, view, cutterPick, true);
    mouse(trim, view, targetPick, true);
    QElapsedTimer trimWait;
    trimWait.start();
    while (trim.pending() && trimWait.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    CAPTURE(kind);
    CAPTURE(nativeCurve->size());
    for (const auto& message : context.messages) UNSCOPED_INFO(message.toStdString());
    REQUIRE(nativeCurve->isDeleted());
    CHECK(nativeCurve->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    std::vector<const RS_Spline*> fragments;
    for (const auto* entity : graphic) {
        if (!entity || entity->isDeleted() || entity == cutter) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        CHECK(dynamic_cast<const LC_OffsetCurve*>(spline) == nullptr);
        fragments.push_back(spline);
        CHECK(spline->getDrwExtData().empty());
    }
    REQUIRE(fragments.size() == 1);
    const RS_SplineData trimmed = fragments.front()->getData();
    CHECK_FALSE(trimmed.m_closedFlag);
    REQUIRE(graphic.undo());
    CHECK_FALSE(nativeCurve->isDeleted());
    if (kind == SourceKind::Ellipse) CHECK(nativeCurve->hasEditableDefinition());
    else {
        REQUIRE(nativeCurve->hasGeneralizedSourceDefinition());
        REQUIRE(nativeCurve->sourceDefinition());
        CHECK(nativeCurve->sourceDefinition()->source.kind() == kind);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  nativeCurve->sourceDefinition()->source) == expectedSourceEncoding);
    }
    REQUIRE(graphic.redo());
    CHECK(nativeCurve->isDeleted());
    REQUIRE(fragments.size() == 1);
    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("trimmed-source-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    std::vector<const RS_Spline*> reopenedFragments;
    for (const auto* entity : reopened)
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity)) reopenedFragments.push_back(spline);
    REQUIRE(reopenedFragments.size() == 1);
    CHECK(RS_Spline::geometryFingerprint(reopenedFragments.front()->getData()) ==
          RS_Spline::geometryFingerprint(trimmed));
    if (dwg && !libreDwgReader.isEmpty()) checkLibreDwgSpline(libreDwgReader, output, trimmed);
}

TEST_CASE("I persist closed mixed-bulge polyline updates and trim one cache component",
          "[lc-offsetcurve][source-action][polyline][closed][persistence][trim-action]") {
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
    CAPTURE(static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 30.);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    auto* target = native(graphic);
    const auto originalCache = RS_Spline::geometryFingerprint(target->getData());
    const auto originalDefinition = target->definition();

    auto sourceOwner = std::make_unique<RS_Polyline>(&graphic);
    sourceOwner->addVertex({0, 0}, .2);
    sourceOwner->addVertex({8, 0}, -.2);
    sourceOwner->addVertex({8, 6});
    sourceOwner->addVertex({0, 6});
    sourceOwner->setClosed(true);
    sourceOwner->endPolyline();
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();
    const auto expectedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(expectedSource);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedSource);
    REQUIRE(expectedEncoding);
    graphic.select(QList<RS_Entity*>{target}, true);

    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* updateAction = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(updateAction);
    updateAction->setSourceKind(SourceKind::Polyline);
    double sourceDistance = 0.0;
    const RS_Vector sourcePick = source->getNearestPointOnEntity({4, .8}, true, &sourceDistance);
    REQUIRE(sourcePick.valid);
    CHECK(sourceDistance >= 0.0);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*updateAction);

    REQUIRE(updateAction->lastReport().updated == 1);
    CHECK(updateAction->lastReport().refused == 0);
    REQUIRE(target->isDeleted());
    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->hasGeneralizedSourceDefinition());
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Polyline);
    const auto& polyline = std::get<LC_OffsetPolylineData>(replacement->sourceDefinition()->source.value);
    CHECK(polyline.closed);
    REQUIRE(polyline.segments.size() == 4);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(replacement->sourceDefinition()->source) ==
          expectedEncoding);

    REQUIRE(graphic.undo());
    CHECK_FALSE(target->isDeleted());
    CHECK(onlyNative(graphic) == target);
    CHECK(RS_Spline::geometryFingerprint(target->getData()) == originalCache);
    basisEquals(target->definition().basis, originalDefinition.basis);
    REQUIRE(graphic.redo());
    CHECK(target->isDeleted());
    CHECK(onlyNative(graphic) == replacement);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("closed-polyline-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    auto* reopenedCurve = onlyNative(reopened);
    REQUIRE(reopenedCurve->hasGeneralizedSourceDefinition());
    REQUIRE(reopenedCurve->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(reopenedCurve->sourceDefinition()->source) ==
          expectedEncoding);
    CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
          RS_Spline::geometryFingerprint(replacement->getData()));
    if (dwg && !libreDwgReader.isEmpty()) checkLibreDwgSpline(libreDwgReader, output, reopenedCurve->getData());

    REQUIRE(graphic.removeEntity(source));
    double parameterStart = 0.0;
    double parameterEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(parameterStart, parameterEnd));
    LC_CurveJet jet;
    REQUIRE(replacement->tryEvaluateJet(parameterStart + .2 * (parameterEnd - parameterStart),
        LC_CurveEvaluationSide::Interior, jet));
    RS_Vector cutterDirection{-jet.first.y, jet.first.x};
    REQUIRE(cutterDirection.magnitude() > 0.0);
    cutterDirection = cutterDirection / cutterDirection.magnitude() * 12.0;
    auto* cutter = new RS_Line(&graphic, jet.point - cutterDirection, jet.point + cutterDirection);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    const RS_Vector trimPick = replacement->getPointAt(
        parameterStart + .7 * (parameterEnd - parameterStart));
    REQUIRE(trimPick.valid);
    const auto prepared = LC_OffsetCacheTrim::prepare(replacement->getData(), *cutter, {trimPick});
    CAPTURE(static_cast<int>(prepared.refusal), prepared.rootCount);
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.fragments.size() == 1);
    std::vector<std::uint64_t> expectedTrimmed;
    for (const auto& fragment : prepared.fragments)
        expectedTrimmed.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedTrimmed.begin(), expectedTrimmed.end());
    TrimActionProbe trim(&context);
    trim.init(0);
    const auto preTrimCache = RS_Spline::geometryFingerprint(replacement->getData());
    const auto preTrimSource = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
        *replacement->sourceDefinition());
    REQUIRE(preTrimSource);
    const auto preTrimUndoEpoch = graphic.undoStateEpoch();
    mouse(trim, view, jet.point + cutterDirection * .75, true);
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
    std::vector<std::uint64_t> actualTrimmed;
    for (const auto* entity : graphic) {
        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        actualTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(actualTrimmed.begin(), actualTrimmed.end());
    CHECK(actualTrimmed == expectedTrimmed);
    CHECK(graphic.undoStateEpoch() > preTrimUndoEpoch);
    REQUIRE_FALSE(context.messages.isEmpty());
    CHECK(context.messages.back().contains("Trim converted 1 offset curve(s) to ordinary splines"));
    REQUIRE(graphic.undo());
    CHECK_FALSE(replacement->isDeleted());
    CHECK(onlyNative(graphic) == replacement);
    CHECK(RS_Spline::geometryFingerprint(replacement->getData()) == preTrimCache);
    REQUIRE(replacement->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*replacement->sourceDefinition()) == preTrimSource);
    REQUIRE(graphic.redo());
    CHECK(replacement->isDeleted());
    actualTrimmed.clear();
    for (const auto* entity : graphic) {
        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        actualTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(actualTrimmed.begin(), actualTrimmed.end());
    CHECK(actualTrimmed == expectedTrimmed);

    const auto trimmedOutput = std::filesystem::path(directory.filePath(
        QStringLiteral("closed-polyline-trim-%1.drawing").arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, trimmedOutput, format));
    RS_Graphic trimmedReopened;
    REQUIRE(lc::test::importDrawing(trimmedReopened, trimmedOutput, format));
    std::vector<std::uint64_t> reopenedTrimmed;
    for (const auto* entity : trimmedReopened)
        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            spline && entity->rtti() == RS2::EntitySpline)
            reopenedTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    std::sort(reopenedTrimmed.begin(), reopenedTrimmed.end());
    CHECK(reopenedTrimmed == expectedTrimmed);
}

TEST_CASE("I replace and persist a reversed rounded polyline source",
          "[lc-offsetcurve][source-action][polyline][reversed][persistence]") {
    const bool reversedTraversal = GENERATE(false, true);
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    CAPTURE(reversedTraversal, static_cast<int>(format));
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    view.getViewPort()->setOffsetAndFactor(200, 200, 30.0);
    Context context;
    context.setDocumentAndView(&graphic, &view);

    const double halfPi = M_PI / 2.0;
    LC_OffsetPolylineData data{
        {1, 0}, {1, 0}, true,
        {RS_LineData{{1, 0}, {12, 0}},
         RS_ArcData{{12, 2}, 2, 3 * halfPi, 2 * M_PI, false},
         RS_LineData{{14, 2}, {14, 8.25}},
         RS_ArcData{{13.25, 8.25}, 0.75, 0, halfPi, false},
         RS_LineData{{13.25, 9}, {1.5, 9}},
         RS_ArcData{{1.5, 7.5}, 1.5, halfPi, M_PI, false},
         RS_LineData{{0, 7.5}, {0, 1}},
         RS_ArcData{{1, 1}, 1, M_PI, 3 * halfPi, false}}};
    if (reversedTraversal) {
        std::vector<LC_OffsetPolylineSegment> reversed;
        reversed.reserve(data.segments.size());
        for (auto it = data.segments.rbegin(); it != data.segments.rend(); ++it) {
            if (const auto* line = std::get_if<RS_LineData>(&*it)) {
                reversed.emplace_back(RS_LineData{line->endpoint, line->startpoint});
            } else {
                auto arc = std::get<RS_ArcData>(*it);
                std::swap(arc.angle1, arc.angle2);
                arc.reversed = !arc.reversed;
                reversed.emplace_back(arc);
            }
        }
        data.segments = std::move(reversed);
        std::swap(data.startpoint, data.endpoint);
    }
    LC_OffsetSourceGeometry expectedSource{data};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    sourceOwner->setLayer(graphic.findLayer("0"));
    auto* source = sourceOwner.get();
    graphic.addEntity(source);
    sourceOwner.release();
    const auto capturedSource = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(capturedSource);
    expectedSource = *capturedSource;
    data = std::get<LC_OffsetPolylineData>(expectedSource.value);
    const auto expectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(expectedSource);
    REQUIRE(expectedEncoding);

    const double signedDistance = reversedTraversal ? -0.25 : 0.25;
    auto* target = native(graphic, .25, reversedTraversal);
    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* action = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(action);
    action->setSourceKind(SourceKind::Polyline);
    double sourceDistance = 0.0;
    const RS_Vector sourcePick = source->getNearestPointOnEntity({6, 0}, true, &sourceDistance);
    REQUIRE(sourcePick.valid);
    for (unsigned i = 0; i < 2; ++i) mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*action);
    REQUIRE(action->lastReport().updated == 1);
    auto* replacement = onlyNative(graphic);
    REQUIRE(replacement->sourceDefinition());
    CHECK(replacement->sourceDefinition()->source.kind() == SourceKind::Polyline);
    CHECK(replacement->sourceDefinition()->signedDistance == signedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
        replacement->sourceDefinition()->source) == expectedEncoding);
    REQUIRE(replacement->isConsistent());
    REQUIRE(graphic.removeEntity(source));

    double cacheStart = 0.0, cacheEnd = 0.0;
    REQUIRE(replacement->getParameterDomain(cacheStart, cacheEnd));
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
                const RS_Vector point = replacement->getPointAt(
                    cacheStart + (cacheEnd - cacheStart) * sample / 8192.0);
                if (!point.valid) break;
                nearest = std::min(nearest, point.distanceTo(expected));
            }
            CAPTURE(reversedTraversal, signedDistance, arc->radius, fraction, nearest);
            CHECK(nearest < 0.02);
        }
    }

    const auto cacheFingerprint = RS_Spline::geometryFingerprint(replacement->getData());
    REQUIRE(graphic.undo());
    CHECK_FALSE(target->isDeleted());
    CHECK(onlyNative(graphic) == target);
    REQUIRE(graphic.redo());
    CHECK(target->isDeleted());
    CHECK(onlyNative(graphic) == replacement);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("reversed-rounded-polyline-%1-%2.drawing")
            .arg(reversedTraversal ? QStringLiteral("reverse") : QStringLiteral("forward"))
            .arg(static_cast<int>(format))).toStdString());
    REQUIRE(lc::test::exportDrawing(graphic, output, format));
    RS_Graphic reopened;
    REQUIRE(lc::test::importDrawing(reopened, output, format));
    auto* reopenedCurve = onlyNative(reopened);
    REQUIRE(reopenedCurve->sourceDefinition());
    CHECK(reopenedCurve->sourceDefinition()->source.kind() == SourceKind::Polyline);
    CHECK(reopenedCurve->sourceDefinition()->signedDistance == signedDistance);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
        reopenedCurve->sourceDefinition()->source) == expectedEncoding);
    CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) == cacheFingerprint);
}

TEST_CASE("translated rounded polyline action matches an independent worker request",
          "[lc-offsetcurve][source-action][polyline][large-origin]") {
    const RS_Vector origin = GENERATE(RS_Vector{1e6, -1e6}, RS_Vector{1e9, -1e9});
    const double signedDistance = GENERATE(-.25, .25);
    const bool reversedTraversal = GENERATE(false, true);
    const auto format = GENERATE(RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018);
    const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    CAPTURE(origin.x, origin.y, signedDistance, reversedTraversal, static_cast<int>(format), dwg);
    REQUIRE(lc::test::application());
    lc::test::QuietLog quiet;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    constexpr double angle = .37;
    const double zoom = origin.x > 1e8 ? 2.0 : 10.0;
    view.getViewPort()->setOffsetAndFactor(qRound(200. - origin.x * zoom),
                                          qRound(200. - origin.y * zoom), zoom);
    Context context;
    context.setDocumentAndView(&graphic, &view);
    const auto transform = [&](const RS_Vector point) {
        return origin + RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                                  std::sin(angle) * point.x + std::cos(angle) * point.y};
    };

    LC_OffsetPolylineData data{
        {1, 0}, {1, 0}, true,
        {RS_LineData{{1, 0}, {12, 0}},
         RS_ArcData{{12, 2}, 2, 3 * M_PI / 2, 2 * M_PI, false},
         RS_LineData{{14, 2}, {14, 8.25}},
         RS_ArcData{{13.25, 8.25}, .75, 0, M_PI / 2, false},
         RS_LineData{{13.25, 9}, {1.5, 9}},
         RS_ArcData{{1.5, 7.5}, 1.5, M_PI / 2, M_PI, false},
         RS_LineData{{0, 7.5}, {0, 1}},
         RS_ArcData{{1, 1}, 1, M_PI, 3 * M_PI / 2, false}}};
    if (reversedTraversal) {
        std::reverse(data.segments.begin(), data.segments.end());
        for (auto& segment : data.segments) {
            if (auto* line = std::get_if<RS_LineData>(&segment)) {
                std::swap(line->startpoint, line->endpoint);
            } else {
                auto& arc = std::get<RS_ArcData>(segment);
                std::swap(arc.angle1, arc.angle2);
                arc.reversed = !arc.reversed;
            }
        }
        std::swap(data.startpoint, data.endpoint);
    }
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
    const LC_OffsetSourceGeometry expectedSource{std::move(data)};
    REQUIRE(expectedSource.isWellFormed());
    auto sourceOwner = expectedSource.makeEntity();
    REQUIRE(sourceOwner);
    auto* source = dynamic_cast<RS_Polyline*>(sourceOwner.get());
    REQUIRE(source);
    source->setLayer(graphic.findLayer("0"));
    graphic.addEntity(source);
    sourceOwner.release();
    const RS_Vector sourcePick = source->getNearestPointOnEntity(transform({7, 0}), true);
    REQUIRE(sourcePick.valid);

    auto* target = native(graphic, std::abs(signedDistance), signedDistance < 0.0);
    graphic.select(QList<RS_Entity*>{target}, true);
    auto update = LC_ActionsHandlerFactory::createActionInstance(
        RS2::ActionOffsetCurveUpdateSource, &context);
    REQUIRE(update);
    update->init(0);
    update->setSnapMode(RS_SnapMode{});
    auto* action = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(update.get());
    REQUIRE(action);
    action->setSourceKind(SourceKind::Polyline);
    mouse(*update, view, sourcePick, false);
    mouse(*update, view, sourcePick, true);
    lc::test::awaitUpdate(*action);
    REQUIRE(action->lastReport().updated == 1);
    auto* published = onlyNative(graphic);
    REQUIRE(published->sourceDefinition());
    CHECK(published->sourceDefinition()->signedDistance == signedDistance);
    const auto captured = LC_OffsetSourceGeometry::capture(*source);
    REQUIRE(captured);
    const auto sourceEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*captured);
    REQUIRE(sourceEncoding);
    CHECK(sourceEncoding == LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
        published->sourceDefinition()->source));

    const LC_OffsetWorkerRequest::Request workerRequest{{1, 0, 0, 0},
        LC_OffsetWorkerRequest::GenerateSource{*published->sourceDefinition(), {}}};
    LC_OffsetWorkerClient independentWorker;
    std::optional<LC_OffsetWorkerClient::Outcome> workerOutcome;
    QEventLoop eventLoop;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &eventLoop, &QEventLoop::quit);
    REQUIRE(independentWorker.submit(workerRequest, LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetWorkerClient::Outcome outcome) {
            workerOutcome.emplace(std::move(outcome));
            eventLoop.quit();
        }));
    deadline.start(35000);
    eventLoop.exec();
    REQUIRE(workerOutcome);
    REQUIRE(workerOutcome->status == LC_OffsetWorkerClient::Status::Completed);
    REQUIRE(workerOutcome->completed);
    auto independentlyGenerated = workerOutcome->completed->nativeSource(*published);
    REQUIRE(independentlyGenerated);
    CHECK(RS_Spline::geometryFingerprint(independentlyGenerated->getData()) ==
          RS_Spline::geometryFingerprint(published->getData()));

    const auto& polyline = std::get<LC_OffsetPolylineData>(captured->value);
    double first = 0.0, last = 0.0;
    REQUIRE(published->getParameterDomain(first, last));
    const auto checkNearest = [&](const RS_Vector& expected, const double fraction) {
        double nearest = std::numeric_limits<double>::infinity();
        for (int sample = 0; sample <= 8192; ++sample) {
            const RS_Vector candidate = published->getPointAt(first +
                (last - first) * sample / 8192.0);
            if (candidate.valid) nearest = std::min(nearest, candidate.distanceTo(expected));
        }
        CAPTURE(fraction, expected, nearest);
        CHECK(nearest < .02);
    };
    for (const auto& segment : polyline.segments) {
        if (const auto* line = std::get_if<RS_LineData>(&segment)) {
            const RS_Vector tangent = line->endpoint - line->startpoint;
            REQUIRE(tangent.magnitude() > 0.0);
            const RS_Vector normal{-tangent.y / tangent.magnitude(),
                                   tangent.x / tangent.magnitude()};
            for (const double fraction : {.25, .5, .75}) {
                checkNearest(line->startpoint + tangent * fraction +
                             normal * signedDistance, fraction);
            }
            continue;
        }
        const auto& arc = std::get<RS_ArcData>(segment);
        const double direction = arc.reversed ? -1.0 : 1.0;
        const double radius = arc.radius - direction * signedDistance;
        REQUIRE(radius > 0.0);
        for (const double fraction : {.25, .5, .75}) {
            const double angleAt = arc.angle1 + direction * arc.getAngleLength() * fraction;
            const RS_Vector expected = arc.center + RS_Vector::polar(radius, angleAt);
            checkNearest(expected, fraction);
        }
    }

    REQUIRE(graphic.removeEntity(source));
    const RS_Vector cutterStart = transform({10, -30});
    const RS_Vector cutterEnd = transform({10, 30});
    auto* cutter = new RS_Line(&graphic, cutterStart, cutterEnd);
    cutter->setLayer(graphic.findLayer("0"));
    graphic.addEntity(cutter);
    const RS_Vector targetPick = published->getPointAt(first + .1 * (last - first));
    REQUIRE(targetPick.valid);
    const auto trimKernel = LC_OffsetCacheTrim::prepare(
        published->getData(), *cutter, {targetPick});
    REQUIRE(trimKernel.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(trimKernel.rootCount == 2);
    REQUIRE(trimKernel.fragments.size() == 1);
    std::vector<std::uint64_t> expectedTrimmed;
    for (const auto& fragment : trimKernel.fragments)
        expectedTrimmed.push_back(RS_Spline::geometryFingerprint(fragment.data));
    std::sort(expectedTrimmed.begin(), expectedTrimmed.end());

    graphic.select(QList<RS_Entity*>{published}, true);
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
    CHECK_FALSE(trim.pending());
    CHECK(published->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    std::vector<std::uint64_t> actualTrimmed;
    for (const auto* entity : graphic) {
        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        actualTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(actualTrimmed.begin(), actualTrimmed.end());
    CHECK(actualTrimmed == expectedTrimmed);

    REQUIRE(graphic.undo());
    CHECK_FALSE(published->isDeleted());
    REQUIRE(graphic.redo());
    CHECK(published->isDeleted());
    actualTrimmed.clear();
    for (const auto* entity : graphic) {
        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
        REQUIRE(spline);
        actualTrimmed.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    }
    std::sort(actualTrimmed.begin(), actualTrimmed.end());
    CHECK(actualTrimmed == expectedTrimmed);

    const auto output = std::filesystem::path(directory.filePath(
        QStringLiteral("translated-rounded-trim-%1-%2-%3.drawing")
            .arg(signedDistance < 0.0 ? QStringLiteral("inward") : QStringLiteral("outward"))
            .arg(reversedTraversal ? QStringLiteral("reversed") : QStringLiteral("forward"))
            .arg(static_cast<int>(format)))
            .toStdString());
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
    if (dwg) {
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
        if (!libreDwgReader.isEmpty()) {
            bool checkedTrimFragment = false;
            for (const auto* entity : reopened) {
                if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline) continue;
                const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                REQUIRE(spline);
                const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
                if (std::find(expectedTrimmed.begin(), expectedTrimmed.end(), fingerprint) ==
                    expectedTrimmed.end()) continue;
                checkLibreDwgSpline(libreDwgReader, output, spline->getData());
                checkedTrimFragment = true;
                break;
            }
            CHECK(checkedTrimFragment);
        }
    }
}
