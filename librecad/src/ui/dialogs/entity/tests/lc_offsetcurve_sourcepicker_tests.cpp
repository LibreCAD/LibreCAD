/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Offset source candidates, family filtering and file round trips.

#include "lc_offsetcurve_propertiesdialog_fixture.h"

TEST_CASE("Source picker excludes the edited offset but retains other offsets",
          "[gui][dialog][offsetcurve][source][self-source]") {
    for (bool incremental : {false, true}) for (bool cloneMode : {false, true}) {
        CAPTURE(incremental, cloneMode);
        Fixture f; requireNativeHelper();
        auto first = makeArc(f.graphic), second = makeArc(f.graphic);
        auto* edited = first.release();
        auto* other = second.release();
        f.graphic.addEntity(edited);
        f.graphic.addEntity(other);
        if (incremental) for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
        const Snapshot before(*edited);
        std::unique_ptr<LC_OffsetCurve> clone;
        std::unique_ptr<NativeWidget> standalone;
        std::unique_ptr<LC_DlgEntityProperties> dialog;
        NativeWidget* widget = nullptr;
        if (cloneMode) {
            clone.reset(static_cast<LC_OffsetCurve*>(edited->clone()));
            dialog = std::make_unique<LC_DlgEntityProperties>(nullptr, f.view.getViewPort(), clone.get(),
                Input::NOTNEEDED, QString{}, 0, 0, std::function<bool()>{}, edited->getId());
            widget = dialog->findChild<NativeWidget*>();
        } else {
            standalone = std::make_unique<NativeWidget>();
            widget = standalone.get();
            widget->setGraphicViewport(f.view.getViewPort());
            widget->setEntity(edited);
        }
        REQUIRE(widget);
        auto* type = widget->findChild<QComboBox*>("cbSourceType");
        auto* source = widget->findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
        if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
        CHECK(source->findData(QVariant::fromValue<qulonglong>(edited->getId())) < 0);
        CHECK(source->findData(QVariant::fromValue<qulonglong>(other->getId())) >= 0);
        source->addItem(QStringLiteral("Injected self"), QVariant::fromValue<qulonglong>(edited->getId()));
        source->setCurrentIndex(source->count() - 1);
        CHECK(widget->editAttemptCount() == 0);
        if (cloneMode) {
            const int otherIndex = source->findData(QVariant::fromValue<qulonglong>(other->getId()));
            REQUIRE(otherIndex >= 0);
            source->setCurrentIndex(otherIndex);
            REQUIRE(widget->isPreparing());
            const bool settled = pollEventsUntil([&] { return !widget->isPreparing(); },
                static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
            INFO("Worker refusal: " << widget->findChild<QLabel*>("lRefusal")->text().toStdString());
            REQUIRE(settled);
            REQUIRE(widget->lastEditResult()); REQUIRE(*widget->lastEditResult());
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Spline);
            if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
            CHECK(source->currentData().toULongLong() == other->getId());
        }
        before.exact(*edited);
        widget->setEntity(nullptr);
    }
}

TEST_CASE("Modify properties excludes its document original from source choices",
          "[gui][dialog][offsetcurve][source][self-source][action]") {
    for (bool incremental : {false, true}) {
        CAPTURE(incremental);
        ActionFixture f;
        auto other = makeArc(f.graphic);
        auto* otherEntity = other.release();
        f.graphic.addEntity(otherEntity);
        if (incremental) for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
        const Snapshot before(*f.original);
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
            auto& widget = native(dialog);
            auto* type = widget.findChild<QComboBox*>("cbSourceType");
            auto* source = widget.findChild<QComboBox*>("cbSource");
            REQUIRE(type); REQUIRE(source);
            type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
            if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
            CHECK(source->findData(QVariant::fromValue<qulonglong>(f.original->getId())) < 0);
            CHECK(source->findData(QVariant::fromValue<qulonglong>(otherEntity->getId())) >= 0);
            CHECK(widget.editAttemptCount() == 0);
            button(dialog, QDialogButtonBox::Cancel);
        });
        before.exact(*f.original);
    }
}

TEST_CASE("Modify properties publishes another offset source with undo and redo",
          "[gui][dialog][offsetcurve][source][self-source][action][undo]") {
    ActionFixture f; requireNativeHelper();
    auto replacement = makeArc(f.graphic);
    auto* other = replacement.release();
    f.graphic.addEntity(other);
    const Snapshot before(*f.original), otherBefore(*other);
    const auto otherGeometry = LC_OffsetSourceGeometry::capture(*other);
    REQUIRE(otherGeometry);
    const auto encoded = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*otherGeometry);
    REQUIRE(encoded);
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
        auto& widget = native(dialog);
        auto* type = widget.findChild<QComboBox*>("cbSourceType");
        auto* source = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
        CHECK(source->findData(QVariant::fromValue<qulonglong>(f.original->getId())) < 0);
        const int index = source->findData(QVariant::fromValue<qulonglong>(other->getId()));
        REQUIRE(index >= 0);
        source->setCurrentIndex(index);
        REQUIRE(widget.isPreparing());
        const bool settled = pollEventsUntil([&] { return !widget.isPreparing(); },
            static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
        INFO("Worker refusal: " << widget.findChild<QLabel*>("lRefusal")->text().toStdString());
        REQUIRE(settled);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        REQUIRE(widget.editedEntity()->sourceDefinition());
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  widget.editedEntity()->sourceDefinition()->source) == encoded);
        before.exact(*f.original);
        otherBefore.exact(*other);
        button(dialog, QDialogButtonBox::Ok);
    });
    LC_OffsetCurve* committed = nullptr;
    for (auto* entity : f.graphic) {
        if (!entity->isDeleted() && entity != other && entity->rtti() == RS2::EntityOffsetCurve) {
            REQUIRE(committed == nullptr);
            committed = static_cast<LC_OffsetCurve*>(entity);
        }
    }
    REQUIRE(committed); CHECK(committed != f.original);
    REQUIRE(committed->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(committed->sourceDefinition()->source) == encoded);
    CHECK(f.graphic.countUndoCycles() == 1);
    otherBefore.exact(*other);
    REQUIRE(f.graphic.undo()); CHECK_FALSE(f.original->isDeleted()); CHECK(committed->isDeleted());
    before.geometry(*f.original, false); otherBefore.exact(*other);
    REQUIRE(f.graphic.redo()); CHECK(f.original->isDeleted()); CHECK_FALSE(committed->isDeleted());
    REQUIRE(committed->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(committed->sourceDefinition()->source) == encoded);
    otherBefore.exact(*other);
}

TEST_CASE("Exported source-picker drawing reopens with resolvable source candidates",
          "[gui][dialog][offsetcurve][source][visible-fixture]") {
    REQUIRE(lc::test::application() != nullptr);
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory output{"offset-source-picker-visible"};

    Graphic drawing;
    drawing.initForNewDocument();
    const RS_EllipseData sourceData{{0, 0}, {10, 0}, 0.7, 0.1, 1.2, false};
    auto* originalSource = new RS_Ellipse(&drawing, sourceData);
    drawing.addEntity(originalSource);
    RS_Ellipse sourceForOffset{nullptr, sourceData};
    auto created = LC_OffsetCurve::create(sourceForOffset, 0.5, false, {}, 1e-4);
    REQUIRE(created);
    drawing.addEntity(created.entity.release());
    auto* alternateEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{18, 3}, {5, 0}, 0.8, 0.2, 1.4, false});
    drawing.addEntity(alternateEllipse);
    auto* alternateLine = new RS_Line(nullptr, RS_LineData{{-8, -4}, {-2, -4}});
    drawing.addEntity(alternateLine);

    const auto file = output.file("source-picker-visible.dxf");
    REQUIRE(lc::test::exportDrawing(drawing, file, RS2::FormatDXFRW2018));

    Graphic reopened;
    reopened.initForNewDocument();
    REQUIRE(lc::test::importDrawing(reopened, file, RS2::FormatDXFRW2018));
    reopened.onLoadingCompleted();
    LC_OffsetCurve* importedOffset = nullptr;
    RS_Ellipse* importedSource = nullptr;
    RS_Line* importedLine = nullptr;
    for (RS_Entity* entity : reopened) {
        if (entity->isDeleted()) continue;
        if (entity->rtti() == RS2::EntityOffsetCurve) {
            REQUIRE(importedOffset == nullptr);
            importedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
        } else if (auto* ellipse = dynamic_cast<RS_Ellipse*>(entity)) {
            if (ellipse->getData().center == sourceData.center &&
                ellipse->getData().majorP == sourceData.majorP &&
                ellipse->getData().ratio == sourceData.ratio &&
                ellipse->getData().angle1 == sourceData.angle1 &&
                ellipse->getData().angle2 == sourceData.angle2) importedSource = ellipse;
        } else if (auto* line = dynamic_cast<RS_Line*>(entity)) {
            if (line->getStartpoint() == RS_Vector{-8, -4} &&
                line->getEndpoint() == RS_Vector{-2, -4}) importedLine = line;
        }
    }
    REQUIRE(importedOffset);
    REQUIRE(importedSource);
    REQUIRE(importedLine);

    lc::test::TestGraphicView view;
    view.setDocument(&reopened);
    std::unique_ptr<LC_OffsetCurve> editable(
        static_cast<LC_OffsetCurve*>(importedOffset->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(view.getViewPort());
    widget.setEntity(editable.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(sourceBox->currentData().isValid());
    CHECK(sourceBox->currentData().toULongLong() == importedSource->getId());
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(selectSource);
    CHECK(selectSource->isEnabled());

    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    const auto originalCache = RS_Spline::geometryFingerprint(editable->getData());
    const auto originalBasis = editable->definition().basis;
    typeBox->setCurrentIndex(lineType);
    CHECK_FALSE(editable->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) == originalCache);
    CHECK(editable->definition().basis.center == originalBasis.center);
    CHECK(editable->definition().basis.majorP == originalBasis.majorP);
    const int lineIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(importedLine->getId()));
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    awaitPreparation(widget);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    click(*selectSource);
    CHECK(importedLine->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker changes family and replaces the source with a typed curve",
          "[gui][dialog][offsetcurve][source][typed]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    CHECK(typeBox->count() == 10);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    const auto* sourceLine = std::get_if<RS_LineData>(&clone->sourceDefinition()->source.value);
    REQUIRE(sourceLine);
    CHECK(sourceLine->startpoint.x == 0);
    CHECK(sourceLine->startpoint.y == 4);
    CHECK_FALSE(widget.findChild<QLineEdit*>("leCenterX")->isEnabled());
    CHECK(sourceBox->currentData().toULongLong() == line->getId());
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(selectSource);
    click(*selectSource);
    CHECK(line->getFlag(RS2::FlagSelected));

    auto* parabola = new LC_Parabola(nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(parabola);
    const auto parabolaGeometry = LC_OffsetSourceGeometry::capture(*parabola);
    REQUIRE(parabolaGeometry);
    CHECK(parabolaGeometry->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    const int parabolaType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(parabolaType >= 0);
    typeBox->setCurrentIndex(parabolaType);
    int parabolaIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == parabola->getId()) parabolaIndex = i;
    REQUIRE(parabolaIndex >= 0);
    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    click(*selectSource);
    CHECK(parabola->getFlag(RS2::FlagSelected));

    auto* ellipse = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
    f.graphic.addEntity(ellipse);
    const int ellipseType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Ellipse));
    REQUIRE(ellipseType >= 0);
    typeBox->setCurrentIndex(ellipseType);
    int ellipseIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == ellipse->getId()) ellipseIndex = i;
    REQUIRE(ellipseIndex >= 0);
    sourceBox->setCurrentIndex(ellipseIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Ellipse);
}

TEST_CASE("Source picker scan baseline with large same-kind payloads",
          "[gui][dialog][offsetcurve][source][offset-picker-benchmark][.slow]") {
    Fixture f;
    constexpr int candidateCount = 1024;
    constexpr int controlsPerCandidate = 256;
    f.graphic.setAutoUpdateBorders(false);
    LC_SplinePointsData sourceData{false, false};
    sourceData.useControlPoints = true;
    sourceData.controlPoints = {{0, 0}, {1, 2}, {2, 0}};
    auto* source = new LC_SplinePoints(nullptr, std::move(sourceData));
    f.graphic.addEntity(source);
    for (int candidate = 0; candidate < candidateCount; ++candidate) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints.reserve(controlsPerCandidate);
        for (int control = 0; control < controlsPerCandidate; ++control) {
            const double x = static_cast<double>(control) / controlsPerCandidate + candidate * 2.0;
            const double y = std::sin(static_cast<double>(control) * 0.1) + candidate;
            data.controlPoints.emplace_back(x, y);
        }
        f.graphic.addEntity(new LC_SplinePoints(nullptr, std::move(data)));
    }
    f.graphic.setAutoUpdateBorders(true);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    const int splinePointsKind = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsKind >= 0);

    QElapsedTimer elapsed;
    elapsed.start();
    typeBox->setCurrentIndex(splinePointsKind);
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
    const qint64 elapsedNanoseconds = elapsed.nsecsElapsed();
    INFO("Incremental type-filter refresh for " << candidateCount << " candidates x "
         << controlsPerCandidate << " control points: " << elapsedNanoseconds / 1.0e6 << " ms");
    CHECK(sourceBox->count() == candidateCount + 2);
    const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(source->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::SplinePoints);

    auto* highlightTimer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(highlightTimer);
    auto* highlightSliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(highlightSliceTimer);
    QElapsedTimer highlightElapsed;
    highlightElapsed.start();
    REQUIRE(QMetaObject::invokeMethod(highlightTimer, "timeout", Qt::DirectConnection));
    CHECK(highlightSliceTimer->isActive());
    REQUIRE(pollEventsUntil([&] { return !highlightSliceTimer->isActive(); }));
    const qint64 highlightNanoseconds = highlightElapsed.nsecsElapsed();
    INFO("Incremental live-highlight validation for " << candidateCount << " same-kind candidates x "
         << controlsPerCandidate << " control points: " << highlightNanoseconds / 1.0e6 << " ms");
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay);
    CHECK(overlay->getEntityList().size() == 1);
}

TEST_CASE("Source chooser reports the embedded source state in all-types scans",
          "[gui][dialog][offsetcurve][source][incremental]") {
    for (const bool ambiguous : {false, true}) {
        CAPTURE(ambiguous);
        Fixture f;
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{0, 40}, {1, 40}}));
        if (ambiguous) {
            f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
            f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
        }
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        const Snapshot before(*clone);
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(clone.get());
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        auto* select = widget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        REQUIRE(select);
        const int allTypes = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Invalid));
        REQUIRE(allTypes >= 0);
        typeBox->setCurrentIndex(allTypes);
        const QString expected = ambiguous ? QStringLiteral("Embedded source (ambiguous)")
                                           : QStringLiteral("Embedded source (not found)");
        CHECK(sourceBox->currentText() == expected);
        CHECK_FALSE(sourceBox->currentData().isValid());
        CHECK_FALSE(select->isEnabled());

        for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Point(nullptr, RS_Vector{double(i), 1000}));
        typeBox->setCurrentIndex(typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Line)));
        typeBox->setCurrentIndex(allTypes);
        REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
        CHECK(sourceBox->currentText() == expected);
        CHECK_FALSE(sourceBox->currentData().isValid());
        CHECK_FALSE(select->isEnabled());
        before.geometry(*clone);
    }
}

TEST_CASE("Large source chooser scans incrementally and discards superseded family results",
          "[gui][dialog][offsetcurve][source][incremental][large-list]") {
    Fixture f;
    auto* parabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{0, 2}, RS_Vector{1, 0}, RS_Vector{2, 2}}});
    REQUIRE(parabola->getData().isValid());
    f.graphic.addEntity(parabola);
    RS_Line* lineCandidate = nullptr;
    for (int i = 0; i < 300; ++i) {
        auto* line = new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}});
        if (i == 0) lineCandidate = line;
        f.graphic.addEntity(line);
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceChoiceSliceTimer");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);

    const Snapshot before(*clone);
    const int lineKind = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    const int parabolaKind = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(lineKind >= 0);
    REQUIRE(parabolaKind >= 0);
    typeBox->setCurrentIndex(lineKind);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->count() == 1);
    CHECK(sourceBox->currentText().contains("Scanning"));
    REQUIRE(sliceTimer->isActive());
    REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->count() == 1);

    CHECK(typeBox->isEnabled());
    typeBox->setCurrentIndex(parabolaKind);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->currentText().contains("Scanning"));
    auto* secondParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{10, 2}, RS_Vector{11, 0}, RS_Vector{12, 2}}});
    f.graphic.addEntity(secondParabola);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(parabola->getId())) >= 0 && sourceBox->findData(
            QVariant::fromValue<qulonglong>(secondParabola->getId())) >= 0;
    }));
    CHECK(sourceBox->count() == 3);
    CHECK(typeBox->isEnabled());
    auto* thirdParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{20, 2}, RS_Vector{21, 0}, RS_Vector{22, 2}}});
    f.graphic.addEntity(thirdParabola);
    auto* highlightTimer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(highlightTimer);
    REQUIRE(QMetaObject::invokeMethod(highlightTimer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(thirdParabola->getId())) >= 0;
    }));
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->count() == 4);
    widget.hide();
    auto* fourthParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{30, 2}, RS_Vector{31, 0}, RS_Vector{32, 2}}});
    f.graphic.addEntity(fourthParabola);
    widget.show();
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(fourthParabola->getId())) >= 0;
    }));
    CHECK(sourceBox->count() == 5);
    const int parabolaIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(parabolaIndex > 0);
    before.geometry(*clone);

    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);

    const int allTypesIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Invalid));
    REQUIRE(allTypesIndex >= 0);
    typeBox->setCurrentIndex(allTypesIndex);
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(lineCandidate->getId())) >= 0;
    }));
    const int lineSourceIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(lineCandidate->getId()));
    REQUIRE(lineSourceIndex >= 0);
    sourceBox->setCurrentIndex(lineSourceIndex);
    awaitPreparation(widget);
    CHECK(typeBox->currentData().toInt() ==
          static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Line);
}

TEST_CASE("Large source chooser filters every supported family incrementally",
          "[gui][dialog][offsetcurve][source][incremental][family-matrix]") {
    using Kind = LC_OffsetSourceGeometry::Kind;
    const auto geometryFor = [](const Kind kind) {
        switch (kind) {
        case Kind::Line: return LC_OffsetSourceGeometry{RS_LineData{{-4, 0}, {4, 0}}};
        case Kind::Arc: return LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 4, .2, 1.4, false}};
        case Kind::Circle: return LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 4}};
        case Kind::Ellipse: return LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .7, 0, 0, false}};
        case Kind::Spline: {
            RS_SplineData data{2, false};
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::SplinePoints: {
            LC_SplinePointsData data{false, false};
            data.useControlPoints = true;
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::Parabola:
            return LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}}};
        case Kind::BoundedHyperbola:
            return LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .5, -.4, .4}};
        case Kind::Polyline:
            return LC_OffsetSourceGeometry{LC_OffsetPolylineData{{-4, 0}, {4, 0}, false,
                {RS_LineData{{-4, 0}, {0, 2}}, RS_LineData{{0, 2}, {4, 0}}}}};
        case Kind::Invalid: break;
        }
        return LC_OffsetSourceGeometry{RS_LineData{}};
    };

    Fixture f;
    f.graphic.setAutoUpdateBorders(false);
    std::vector<std::pair<qulonglong, Kind>> expectedCandidates;
    for (int i = 0; i < 300; ++i) {
        auto* line = new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}});
        f.graphic.addEntity(line);
        expectedCandidates.emplace_back(static_cast<qulonglong>(line->getId()), Kind::Line);
    }
    for (const Kind kind : LC_OffsetSourceGeometry::SupportedKinds) {
        if (kind == Kind::Line) continue;
        auto geometry = geometryFor(kind);
        REQUIRE(geometry.isWellFormed());
        auto entity = geometry.makeEntity();
        REQUIRE(entity);
        auto* raw = entity.get();
        f.graphic.addEntity(raw);
        expectedCandidates.emplace_back(static_cast<qulonglong>(raw->getId()), kind);
        entity.release();
    }
    f.graphic.setAutoUpdateBorders(true);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);
    const Snapshot before(*clone);

    for (const Kind kind : LC_OffsetSourceGeometry::SupportedKinds) {
        CAPTURE(static_cast<int>(kind));
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        CHECK_FALSE(sourceBox->isEnabled());
        CHECK(sourceBox->currentText().contains("Scanning"));
        REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
        CHECK(typeBox->isEnabled());
        CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        std::vector<qulonglong> expectedIds;
        for (const auto& [id, candidateKind] : expectedCandidates)
            if (candidateKind == kind) expectedIds.push_back(id);
        REQUIRE_FALSE(expectedIds.empty());
        CHECK(visibleIds == expectedIds);
    }
    before.geometry(*clone);
}

TEST_CASE("Source matching maximum encodable single-entity benchmark",
          "[gui][dialog][offsetcurve][source][offset-picker-entity-bound][.slow]") {
    constexpr std::size_t controlCap = LC_OffsetWorkerRequest::Values::MaximumSourceControlPoints;
    constexpr std::size_t fitCap = LC_OffsetWorkerRequest::Values::MaximumSourceFitPoints;
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints.reserve(controlCap);
    data.splinePoints.reserve(fitCap);
    for (std::size_t i = 0; i < controlCap; ++i) {
        const double x = static_cast<double>(i) * .01;
        const double y = std::sin(static_cast<double>(i) * .013);
        data.controlPoints.emplace_back(x, y);
    }
    for (std::size_t i = 0; i < fitCap; ++i) {
        const double x = static_cast<double>(i) * .04;
        data.splinePoints.emplace_back(x, std::sin(static_cast<double>(i) * .052) + .5);
    }
    LC_SplinePoints entity(nullptr, std::move(data));
    QElapsedTimer elapsed;
    elapsed.start();
    const auto captured = LC_OffsetSourceGeometry::capture(entity);
    const auto encoded = captured
        ? LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*captured) : std::nullopt;
    const qint64 elapsedNanoseconds = elapsed.nsecsElapsed();
    REQUIRE(captured);
    REQUIRE(captured->isWellFormed());
    REQUIRE(encoded);
    INFO("Maximum encodable spline-points capture plus CBOR encoding (" << controlCap
         << " control and " << fitCap << " fit points): "
         << elapsedNanoseconds / 1.0e6 << " ms");
    CHECK(captured->kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(std::get<LC_SplinePointsData>(captured->value).controlPoints.size() == controlCap);
    CHECK(std::get<LC_SplinePointsData>(captured->value).splinePoints.size() == fitCap);
}

TEST_CASE("Native source picker preserves highlighted source across family filters",
          "[gui][dialog][offsetcurve][source][highlight][filter]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    auto* parabola = new LC_Parabola(
        nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(line);
    f.graphic.addEntity(parabola);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();

    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    auto* highlightOverlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    REQUIRE(highlightOverlay);
    CHECK(typeBox->isEnabled());

    const auto checkLineHighlight = [&] {
        REQUIRE(highlightOverlay->getEntityList().size() == 1);
        const auto* highlighted = dynamic_cast<const RS_Line*>(highlightOverlay->getEntityList().front());
        REQUIRE(highlighted);
        CHECK(highlighted->getData().startpoint == line->getData().startpoint);
        CHECK(highlighted->getData().endpoint == line->getData().endpoint);
    };

    const int lineType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    checkLineHighlight();
    click(*selectSource);
    CHECK(line->getFlag(RS2::FlagSelected));

    const auto sourceBefore =
        LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    REQUIRE(sourceBefore);
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    for (const auto kind : LC_OffsetSourceGeometry::SupportedKinds) {
        CAPTURE(static_cast<int>(kind));
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);

        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        checkLineHighlight();
        CHECK(line->getFlag(RS2::FlagSelected));

        std::vector<qulonglong> visibleCandidates;
        for (int i = 0; i < sourceBox->count(); ++i) {
            bool hasEntityId = false;
            const auto id = sourceBox->itemData(i).toULongLong(&hasEntityId);
            if (hasEntityId) visibleCandidates.push_back(id);
        }
        const std::size_t expectedCount =
            kind == LC_OffsetSourceGeometry::Kind::Line ||
                    kind == LC_OffsetSourceGeometry::Kind::Parabola
                ? 1 : 0;
        REQUIRE(visibleCandidates.size() == expectedCount);
        if (kind == LC_OffsetSourceGeometry::Kind::Line)
            CHECK(visibleCandidates.front() == line->getId());
        if (kind == LC_OffsetSourceGeometry::Kind::Parabola)
            CHECK(visibleCandidates.front() == parabola->getId());

        REQUIRE(clone->sourceDefinition());
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                  *clone->sourceDefinition()) == sourceBefore);
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    }

    typeBox->setCurrentIndex(lineType);
    checkLineHighlight();
    CHECK(sourceBox->currentData().toULongLong() == line->getId());
    CHECK(line->getFlag(RS2::FlagSelected));

    const int parabolaType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(parabolaType >= 0);
    typeBox->setCurrentIndex(parabolaType);
    checkLineHighlight();
    const int parabolaIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(parabolaIndex >= 0);
    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    checkLineHighlight();
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Parabola);
    REQUIRE(pollEventsUntil([&] {
        if (highlightOverlay->getEntityList().size() != 1) return false;
        return dynamic_cast<const LC_Parabola*>(
            highlightOverlay->getEntityList().front()) != nullptr;
    }));
    const auto* highlightedParabola = dynamic_cast<const LC_Parabola*>(
        highlightOverlay->getEntityList().front());
    REQUIRE(highlightedParabola);
    for (std::size_t i = 0; i < parabola->getData().m_controlPoints.size(); ++i)
        CHECK(highlightedParabola->getData().m_controlPoints[i].distanceTo(
                  parabola->getData().m_controlPoints[i]) == 0.0);
}

TEST_CASE("Native source picker filters and replaces every supported source family",
          "[gui][dialog][offsetcurve][source][typed][matrix]") {
    using Kind = LC_OffsetSourceGeometry::Kind;
    const auto geometryFor = [](const Kind kind) {
        switch (kind) {
        case Kind::Line: return LC_OffsetSourceGeometry{RS_LineData{{-4, 0}, {4, 0}}};
        case Kind::Arc: return LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 4, .2, 1.4, false}};
        case Kind::Circle: return LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 4}};
        case Kind::Ellipse: return LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .7, 0, 0, false}};
        case Kind::Spline: {
            RS_SplineData data{2, false};
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::SplinePoints: {
            LC_SplinePointsData data{false, false};
            data.splinePoints = {{-4, 0}, {-2, 3}, {0, -1}, {2, 3}, {4, 0}};
            data.fitTolerance = 1.0e-3;
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::Parabola:
            return LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}}};
        case Kind::BoundedHyperbola:
            return LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .5, -.4, .4}};
        case Kind::Polyline:
            return LC_OffsetSourceGeometry{LC_OffsetPolylineData{{-4, 0}, {4, 0}, false,
                {RS_LineData{{-4, 0}, {0, 2}}, RS_LineData{{0, 2}, {4, 0}}}}};
        case Kind::Invalid: break;
        }
        return LC_OffsetSourceGeometry{RS_LineData{}};
    };

    Fixture f;
    std::array<RS_Entity*, LC_OffsetSourceGeometry::SupportedKinds.size()> candidates{};
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        auto geometry = geometryFor(kind);
        REQUIRE(geometry.isWellFormed());
        auto entity = geometry.makeEntity();
        REQUIRE(entity);
        candidates[i] = entity.get();
        f.graphic.addEntity(entity.release());
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);

    const auto initialCache = RS_Spline::geometryFingerprint(clone->getData());
    std::optional<QCborArray> initialSource;
    if (clone->sourceDefinition())
        initialSource = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE("browse-before-select", static_cast<int>(kind));
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        REQUIRE(visibleIds.size() == 1);
        CHECK(visibleIds.front() == candidates[i]->getId());
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == initialCache);
        if (initialSource) CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                                    *clone->sourceDefinition()) == *initialSource);
        else CHECK_FALSE(clone->sourceDefinition());
    }

    widget.show();
    QApplication::processEvents();
    auto* highlightOverlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(highlightOverlay);
    std::optional<LC_OffsetSourceGeometry> previousHighlightedGeometry;
    if (highlightOverlay->getEntityList().size() == 1)
        previousHighlightedGeometry = LC_OffsetSourceGeometry::capture(
            *highlightOverlay->getEntityList().front());
    const auto highlightMatches = [&](const LC_OffsetSourceGeometry& expected) {
        if (highlightOverlay->getEntityList().size() != 1) return false;
        const auto actual = LC_OffsetSourceGeometry::capture(
            *highlightOverlay->getEntityList().front());
        const auto expectedEncoding =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(expected);
        const auto actualEncoding = actual
            ? LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*actual) : std::nullopt;
        return expectedEncoding && actualEncoding && *expectedEncoding == *actualEncoding;
    };

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE(static_cast<int>(kind));
        const auto expectedGeometry = LC_OffsetSourceGeometry::capture(*candidates[i]);
        REQUIRE(expectedGeometry);
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        if (previousHighlightedGeometry)
            CHECK(highlightMatches(*previousHighlightedGeometry));

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        REQUIRE(visibleIds.size() == 1);
        CHECK(visibleIds.front() == candidates[i]->getId());

        std::optional<QCborArray> sourceBefore;
        if (clone->sourceDefinition())
            sourceBefore = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
        const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
        sourceBox->setCurrentIndex(sourceBox->findData(QVariant::fromValue<qulonglong>(candidates[i]->getId())));
        REQUIRE(widget.isPreparing());
        CHECK_FALSE(typeBox->isEnabled());
        CHECK_FALSE(sourceBox->isEnabled());
        if (previousHighlightedGeometry)
            CHECK(highlightMatches(*previousHighlightedGeometry));
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
        if (sourceBefore) CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                                    *clone->sourceDefinition()) == *sourceBefore);
        else CHECK_FALSE(clone->sourceDefinition());
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        const bool highlightUpdated =
            pollEventsUntil([&] { return highlightMatches(*expectedGeometry); });
        REQUIRE(highlightUpdated);
        previousHighlightedGeometry = *expectedGeometry;
        if (kind == Kind::Ellipse) {
            CHECK_FALSE(clone->sourceDefinition());
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                      LC_OffsetSourceGeometry{clone->definition().basis}) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedGeometry));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == kind);
        }
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) != cacheBefore);
        CHECK(typeBox->isEnabled());
        CHECK(sourceBox->isEnabled());
    }

    const int allTypesIndex = typeBox->findData(
        static_cast<int>(Kind::Invalid));
    REQUIRE(allTypesIndex >= 0);
    std::vector<std::unique_ptr<LC_OffsetCurve>> externalFixtureCarriers;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE("select-from-all-types", static_cast<int>(kind));
        typeBox->setCurrentIndex(allTypesIndex);
        CHECK(typeBox->currentData().toInt() == static_cast<int>(Kind::Invalid));
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(candidates[i]->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));
        REQUIRE(clone->sourceDefinition());
        CHECK(clone->sourceDefinition()->source.kind() == kind);
        auto* carrier = static_cast<LC_OffsetCurve*>(clone->clone());
        REQUIRE(carrier);
        carrier->setSourceHandle(0);
        REQUIRE(carrier->setOwnedExtensions(0x10, {
            {1000, QStringLiteral("owned")}, {1010, RS_Vector{3, 4}},
            {1040, .125}, {1070, std::int16_t{7}}, {1071, std::int32_t{123456}}}));
        externalFixtureCarriers.emplace_back(carrier);
    }

    lc::test::OutputDirectory output{"offset-source-picker-all-families"};
    const auto fixturePath = output.file("offset-source-picker-all-families.dxf");
    for (auto& carrier : externalFixtureCarriers) {
        REQUIRE(carrier);
        f.graphic.addEntity(carrier.release());
    }
    REQUIRE(lc::test::exportDrawing(f.graphic, fixturePath, RS2::FormatDXFRW2018));

    Graphic reopened;
    reopened.initForNewDocument();
    REQUIRE(lc::test::importDrawing(reopened, fixturePath, RS2::FormatDXFRW2018));
    reopened.onLoadingCompleted();
    const auto verifyFamilies = [&](const Graphic& drawing) {
        std::array<bool, LC_OffsetSourceGeometry::SupportedKinds.size()> importedKinds{};
        std::size_t importedCarriers = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset) continue;
            REQUIRE(offset->sourceDefinition());
            const Kind kind = offset->sourceDefinition()->source.kind();
            const auto kindIt = std::find(LC_OffsetSourceGeometry::SupportedKinds.begin(),
                                          LC_OffsetSourceGeometry::SupportedKinds.end(), kind);
            REQUIRE(kindIt != LC_OffsetSourceGeometry::SupportedKinds.end());
            const auto kindIndex = static_cast<std::size_t>(std::distance(
                LC_OffsetSourceGeometry::SupportedKinds.begin(), kindIt));
            CHECK_FALSE(importedKinds[kindIndex]);
            importedKinds[kindIndex] = true;
            const auto expectedGeometry = LC_OffsetSourceGeometry::capture(*candidates[kindIndex]);
            REQUIRE(expectedGeometry);
            const auto actual = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                offset->sourceDefinition()->source);
            const auto expected = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                *expectedGeometry);
            INFO("round-trip source kind: " << static_cast<int>(kind));
            REQUIRE(actual);
            CHECK(actual == expected);
            ++importedCarriers;
        }
        CHECK(importedCarriers == LC_OffsetSourceGeometry::SupportedKinds.size());
        CHECK(std::all_of(importedKinds.begin(), importedKinds.end(), [](bool imported) {
            return imported;
        }));
    };
    verifyFamilies(reopened);

    const QString fixtureDirectory = qEnvironmentVariable("LIBRECAD_DWG_FIXTURE_DIR");
    std::filesystem::path retainedDirectory;
    if (!fixtureDirectory.isEmpty()) {
        retainedDirectory = std::filesystem::path(fixtureDirectory.toStdWString());
        std::error_code error;
        std::filesystem::create_directories(retainedDirectory, error);
        REQUIRE_FALSE(error);
        std::filesystem::copy_file(fixturePath,
            retainedDirectory / "offset-source-picker-all-families.dxf",
            std::filesystem::copy_options::overwrite_existing, error);
        REQUIRE_FALSE(error);
    }
    const std::array<std::pair<RS2::FormatType, const char*>, 7> dxfLanes{{
        {RS2::FormatDXFRW14, "offset-source-picker-all-families-r14.dxf"},
        {RS2::FormatDXFRW2000, "offset-source-picker-all-families-r2000.dxf"},
        {RS2::FormatDXFRW2004, "offset-source-picker-all-families-r2004.dxf"},
        {RS2::FormatDXFRW, "offset-source-picker-all-families-r2007.dxf"},
        {RS2::FormatDXFRW2010, "offset-source-picker-all-families-r2010.dxf"},
        {RS2::FormatDXFRW2013, "offset-source-picker-all-families-r2013.dxf"},
        {RS2::FormatDXFRW2018, "offset-source-picker-all-families-r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto dxfPath = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(reopened, dxfPath, format));
        Graphic dxfReopened;
        dxfReopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(dxfReopened, dxfPath, format));
        dxfReopened.onLoadingCompleted();
        verifyFamilies(dxfReopened);
        if (!retainedDirectory.empty()) {
            std::error_code error;
            std::filesystem::copy_file(dxfPath, retainedDirectory / fileName,
                std::filesystem::copy_options::overwrite_existing, error);
            REQUIRE_FALSE(error);
        }
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 6> dwgLanes{{
        {RS2::FormatDWG, "offset-source-picker-all-families-r2000.dwg"},
        {RS2::FormatDWG2004, "offset-source-picker-all-families-r2004.dwg"},
        {RS2::FormatDWG2007, "offset-source-picker-all-families-r2007.dwg"},
        {RS2::FormatDWG2010, "offset-source-picker-all-families-r2010.dwg"},
        {RS2::FormatDWG2013, "offset-source-picker-all-families-r2013.dwg"},
        {RS2::FormatDWG2018, "offset-source-picker-all-families-r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto dwgPath = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(reopened, dwgPath, format));
        checkLibreDwgSourceKinds(dwgPath);
        Graphic dwgReopened;
        dwgReopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(dwgReopened, dwgPath, format));
        dwgReopened.onLoadingCompleted();
        verifyFamilies(dwgReopened);
        if (!retainedDirectory.empty()) {
            std::error_code error;
            std::filesystem::copy_file(dwgPath, retainedDirectory / fileName,
                std::filesystem::copy_options::overwrite_existing, error);
            REQUIRE_FALSE(error);
        }
    }
#endif
}

TEST_CASE("Rational, high-degree, and periodic spline sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][rational-nurbs]") {
    RS_SplineData quarterCircle{2, false};
    quarterCircle.controlPoints = {{4, 0}, {4, 4}, {0, 4}};
    quarterCircle.knotslist = {0, 0, 0, 1, 1, 1};
    quarterCircle.weights = {1, std::sqrt(.5), 1};
    RS_SplineData nonuniformCubic{3, false};
    nonuniformCubic.controlPoints = {{-4, 0}, {-3, 4}, {0, -4}, {3, 4}, {4, 0}};
    nonuniformCubic.knotslist = {0, 0, 0, 0, .35, 1, 1, 1, 1};
    nonuniformCubic.weights = {1, .6, 1.4, .75, 1};
    const auto multiSpanRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t count = degree + 4;
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(count - 1);
            data.controlPoints.emplace_back(8.0 * t,
                2.5 * t * (1.0 - t) * (1.0 + 0.15 * (2.0 * t - 1.0)));
            data.weights.push_back(0.6 + 0.9 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {0.35, 0.65, 0.65});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto periodicHighDegreeSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t controls = degree + 3;
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) /
                                 static_cast<double>(controls);
            data.controlPoints.emplace_back(10.0 * std::cos(angle),
                                            7.0 * std::sin(angle));
        }
        data.weights.assign(controls, 1.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        RS_Spline spline{nullptr, data};
        spline.setClosed(true);
        REQUIRE(spline.validate());
        return spline.getData();
    };
    const auto periodicRationalSpline = [] {
        constexpr std::size_t degree = 3;
        constexpr std::size_t controls = 6;
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        constexpr std::array<double, controls> weights{0.6, 1.4, 0.8, 1.8, 0.9, 1.2};
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) /
                                 static_cast<double>(controls);
            data.controlPoints.emplace_back(8.0 * std::cos(angle),
                                            5.0 * std::sin(angle));
            data.weights.push_back(weights[i]);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        RS_Spline spline{nullptr, data};
        spline.setClosed(true);
        REQUIRE(spline.validate());
        return spline.getData();
    };
    const auto highDegree = multiSpanRationalSpline(4);
    const auto periodic = periodicHighDegreeSpline(4);
    const auto periodicRational = periodicRationalSpline();
    REQUIRE(highDegree.degree == 4);
    REQUIRE(periodic.degree == 4);
    REQUIRE(periodic.isClosed());
    REQUIRE(periodicRational.degree == 3);
    REQUIRE(periodicRational.isClosed());
    REQUIRE(std::any_of(periodicRational.weights.begin(), periodicRational.weights.end(),
                        [](double weight) { return weight != 1.0; }));
    const std::array<LC_OffsetSourceGeometry, 5> profiles{{
        LC_OffsetSourceGeometry{quarterCircle},
        LC_OffsetSourceGeometry{nonuniformCubic},
        LC_OffsetSourceGeometry{highDegree},
        LC_OffsetSourceGeometry{periodic},
        LC_OffsetSourceGeometry{periodicRational}}};
    std::vector<QCborArray> expectedEncodings;
    for (const auto& profile : profiles) {
        REQUIRE(profile.isWellFormed());
        const auto encoded =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(profile);
        REQUIRE(encoded);
        expectedEncodings.push_back(*encoded);
    }

    Fixture f;
    std::vector<std::unique_ptr<LC_OffsetCurve>> carriers;
    for (const auto& profile : profiles) {
        auto source = profile.makeEntity();
        REQUIRE(source);
        RS_Entity* sourceEntity = source.get();
        f.graphic.addEntity(source.release());

        auto carrier = std::unique_ptr<LC_OffsetCurve>(
            static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(carrier.get());
        widget.show();
        QApplication::processEvents();
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        const int splineType = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
        REQUIRE(splineType >= 0);
        typeBox->setCurrentIndex(splineType);
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(sourceEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        checkSourceGenerationWorkerStages(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        REQUIRE(carrier->sourceDefinition());
        CHECK(carrier->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Spline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  carrier->sourceDefinition()->source) == expectedEncodings[carriers.size()]);
        carrier->setSourceHandle(0);
        carriers.push_back(std::move(carrier));
    }
    for (auto& carrier : carriers) f.graphic.addEntity(carrier.release());

    const auto verifyRationalSources = [&](const Graphic& drawing) {
        std::vector<bool> matched(expectedEncodings.size(), false);
        std::size_t splineSources = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset || !offset->sourceDefinition() ||
                offset->sourceDefinition()->source.kind() !=
                    LC_OffsetSourceGeometry::Kind::Spline)
                continue;
            const auto actual = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                offset->sourceDefinition()->source);
            REQUIRE(actual);
            const auto found = std::find(expectedEncodings.begin(), expectedEncodings.end(),
                                         *actual);
            REQUIRE(found != expectedEncodings.end());
            const auto index = static_cast<std::size_t>(
                std::distance(expectedEncodings.begin(), found));
            CHECK_FALSE(matched[index]);
            matched[index] = true;
            ++splineSources;
        }
        CHECK(splineSources == expectedEncodings.size());
        CHECK(std::all_of(matched.begin(), matched.end(), [](bool value) { return value; }));
    };

    lc::test::OutputDirectory output{"offset-rational-spline-source"};
    const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDXFRW2018, "r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyRationalSources(reopened);
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDWG2018, "r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Spline,
                                 expectedEncodings.size());
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyRationalSources(reopened);
    }
#endif
}

TEST_CASE("Mixed-bulge polyline offset sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][mixed-bulge]") {
    LC_OffsetSourceGeometry expectedGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
        {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}};
    REQUIRE(expectedGeometry.isWellFormed());

    Fixture f;
    auto source = expectedGeometry.makeEntity();
    REQUIRE(source);
    RS_Entity* sourceEntity = source.get();
    const auto canonicalGeometry = LC_OffsetSourceGeometry::capture(*sourceEntity);
    REQUIRE(canonicalGeometry);
    const auto expectedEncoding =
        LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*canonicalGeometry);
    REQUIRE(expectedEncoding);
    f.graphic.addEntity(source.release());
    std::unique_ptr<LC_OffsetCurve> carrier(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(carrier.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    const int polylineType = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
    REQUIRE(polylineType >= 0);
    typeBox->setCurrentIndex(polylineType);
    const int sourceIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(sourceEntity->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(carrier->sourceDefinition());
    CHECK(carrier->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    const auto selectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
        carrier->sourceDefinition()->source);
    REQUIRE(selectedEncoding);
    CHECK(*selectedEncoding == *expectedEncoding);
    carrier->setSourceHandle(0);
    f.graphic.addEntity(carrier.release());

    const auto verifyMixedPolyline = [&](const Graphic& drawing) {
        std::size_t matches = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset || !offset->sourceDefinition() ||
                offset->sourceDefinition()->source.kind() !=
                    LC_OffsetSourceGeometry::Kind::Polyline)
                continue;
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                      offset->sourceDefinition()->source) == expectedEncoding);
            ++matches;
        }
        CHECK(matches == 1);
    };

    lc::test::OutputDirectory output{"offset-mixed-bulge-polyline-source"};
    const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDXFRW2018, "r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyMixedPolyline(reopened);
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDWG2018, "r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Polyline);
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyMixedPolyline(reopened);
    }
#endif
}

TEST_CASE("Closed multi-arc polyline offset sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][closed-polyline]") {
    const auto verifyProfile = [](const LC_OffsetSourceGeometry& geometry,
                                  const std::string& directory) {
        REQUIRE(geometry.isWellFormed());
        Fixture f;
        auto source = geometry.makeEntity();
        REQUIRE(source);
        RS_Entity* sourceEntity = source.get();
        const auto canonicalGeometry = LC_OffsetSourceGeometry::capture(*sourceEntity);
        REQUIRE(canonicalGeometry);
        const auto expectedEncoding =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*canonicalGeometry);
        REQUIRE(expectedEncoding);
        f.graphic.addEntity(source.release());
        std::unique_ptr<LC_OffsetCurve> carrier(
            static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(carrier.get());
        widget.show();
        QApplication::processEvents();
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        const int polylineType = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
        REQUIRE(polylineType >= 0);
        typeBox->setCurrentIndex(polylineType);
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(sourceEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        checkSourceGenerationWorkerStages(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        REQUIRE(carrier->sourceDefinition());
        CHECK(carrier->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Polyline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  carrier->sourceDefinition()->source) == expectedEncoding);
        carrier->setSourceHandle(0);
        f.graphic.addEntity(carrier.release());

        const auto verify = [&](const Graphic& drawing) {
            std::size_t matches = 0;
            for (const RS_Entity* entity : drawing) {
                const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
                if (!offset || !offset->sourceDefinition() ||
                    offset->sourceDefinition()->source.kind() !=
                        LC_OffsetSourceGeometry::Kind::Polyline)
                    continue;
                CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                          offset->sourceDefinition()->source) == expectedEncoding);
                ++matches;
            }
            CHECK(matches == 1);
        };

        lc::test::OutputDirectory output{directory};
        const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
            {RS2::FormatDXFRW14, "r14.dxf"},
            {RS2::FormatDXFRW2000, "r2000.dxf"},
            {RS2::FormatDXFRW2018, "r2018.dxf"}}};
        for (const auto& [format, fileName] : dxfLanes) {
            const auto path = output.file(fileName);
            REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
            Graphic reopened;
            reopened.initForNewDocument();
            REQUIRE(lc::test::importDrawing(reopened, path, format));
            reopened.onLoadingCompleted();
            verify(reopened);
        }
#ifdef DWGSUPPORT
        const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
            {RS2::FormatDWG, "r2000.dwg"},
            {RS2::FormatDWG2018, "r2018.dwg"}}};
        for (const auto& [format, fileName] : dwgLanes) {
            const auto path = output.file(fileName);
            REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
            checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Polyline);
            Graphic reopened;
            reopened.initForNewDocument();
            REQUIRE(lc::test::importDrawing(reopened, path, format));
            reopened.onLoadingCompleted();
            verify(reopened);
        }
#endif
    };

    SECTION("four quarter-circle arcs") {
        LC_OffsetSourceGeometry geometry{LC_OffsetPolylineData{{1, 0}, {1, 0}, true,
            {RS_ArcData{{0, 0}, 1, 0, M_PI_2, false},
             RS_ArcData{{0, 0}, 1, M_PI_2, M_PI, false},
             RS_ArcData{{0, 0}, 1, M_PI, 3 * M_PI_2, false},
             RS_ArcData{{0, 0}, 1, 3 * M_PI_2, 2 * M_PI, false}}}};
        verifyProfile(geometry, "offset-closed-multi-arc-polyline-source");
    }
    SECTION("closed mixed line and bulge segments") {
        RS_Polyline polyline;
        polyline.addVertex({0, 0}, 0.2);
        polyline.addVertex({8, 0}, -0.2);
        polyline.addVertex({8, 6});
        polyline.addVertex({0, 6});
        polyline.setClosed(true);
        polyline.endPolyline();
        const auto geometry = LC_OffsetSourceGeometry::capture(polyline);
        REQUIRE(geometry);
        verifyProfile(*geometry, "offset-closed-mixed-bulge-polyline-source");
    }
    SECTION("closed mixed-bulge profile with a cyclically shifted seam") {
        RS_Polyline polyline;
        polyline.addVertex({8, 0}, -0.2);
        polyline.addVertex({8, 6});
        polyline.addVertex({0, 6});
        polyline.addVertex({0, 0}, 0.2);
        polyline.setClosed(true);
        polyline.endPolyline();
        const auto geometry = LC_OffsetSourceGeometry::capture(polyline);
        REQUIRE(geometry);
        verifyProfile(*geometry, "offset-closed-mixed-bulge-shifted-seam-source");
    }
}
