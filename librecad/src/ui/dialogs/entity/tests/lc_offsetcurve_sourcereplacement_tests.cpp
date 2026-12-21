/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Typed source replacement, source identity and unsupported variants.

#include "lc_offsetcurve_propertiesdialog_fixture.h"

TEST_CASE("Native source picker retains the picked identity for duplicate geometry",
          "[gui][dialog][offsetcurve][source][identity]") {
    Fixture f;
    auto* first = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    auto* second = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());

    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const int lineType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);

    int secondIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == second->getId()) secondIndex = i;
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    awaitPreparation(widget);

    CHECK(sourceBox->currentData().toULongLong() == second->getId());
    click(*selectSource);
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK(second->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker replaces every modeled source family without filter side effects",
          "[gui][dialog][offsetcurve][source][typed][matrix]") {
    Fixture f;
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    const auto highDegreeSpline = [](const std::size_t degree, const int profile = 0) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        if (profile == 2) {
            constexpr std::array<double, 8> yValues{0.0, 1.5, -.4, 2.2, .3, 1.1, -1.0, .5};
            constexpr std::array<double, 8> weights{.7, 1.5, .6, 1.8, .85, 1.3, 2.0, .9};
            for (std::size_t i = 0; i <= degree + 1; ++i) {
                data.controlPoints.emplace_back(8.0 * static_cast<double>(i) + .4 * (i % 2),
                                                10.0 * yValues[i]);
                data.weights.push_back(weights[i]);
            }
        } else {
            const std::size_t last = profile == 1 ? degree + 1 : degree;
            for (std::size_t i = 0; i <= last; ++i) {
                const double t = static_cast<double>(i) / static_cast<double>(last);
                data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
                data.weights.push_back(.75 + .5 * t);
            }
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        if (profile == 1) {
            data.knotslist.push_back(.5);
        } else if (profile == 2) {
            data.knotslist.push_back(degree == 4 ? .3 : .62);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto periodicHighDegreeSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t controls = degree + 3;
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(controls);
            data.controlPoints.emplace_back(10.0 * std::cos(angle), 7.0 * std::sin(angle));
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
    LC_SplinePointsData points{false, false};
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {2, 0}};
    const std::array<RS_Vector, 3> parabolaControls{{{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}}};
    const auto parabolaAt = [&parabolaControls](const double t) {
        const double u = 1.0 - t;
        return parabolaControls[0] * (u * u) + parabolaControls[1] * (2.0 * u * t) +
               parabolaControls[2] * (t * t);
    };
    const auto parabolaCandidates = LC_ParabolaData::From4Points(
        {parabolaAt(0.0), parabolaAt(0.3), parabolaAt(0.7), parabolaAt(1.0)});
    const auto reconstructedParabola = std::find_if(
        parabolaCandidates.begin(), parabolaCandidates.end(),
        [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(reconstructedParabola != parabolaCandidates.end());
    const std::array<LC_OffsetSourceGeometry, 18> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{highDegreeSpline(4)},
        LC_OffsetSourceGeometry{highDegreeSpline(6)},
        LC_OffsetSourceGeometry{highDegreeSpline(4, 1)},
        LC_OffsetSourceGeometry{highDegreeSpline(6, 1)},
        LC_OffsetSourceGeometry{highDegreeSpline(4, 2)},
        LC_OffsetSourceGeometry{highDegreeSpline(6, 2)},
        LC_OffsetSourceGeometry{periodicHighDegreeSpline(4)},
        LC_OffsetSourceGeometry{periodicHighDegreeSpline(6)},
        LC_OffsetSourceGeometry{points},
        LC_OffsetSourceGeometry{fitPoints},
        LC_OffsetSourceGeometry{*reconstructedParabola},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };
    std::array<qulonglong, sources.size()> sourceIds{};
    std::array<RS_Entity*, sources.size()> sourceEntities{};
    for (std::size_t i = 0; i < sources.size(); ++i) {
        auto entity = sources[i].makeEntity();
        REQUIRE(entity);
        auto* raw = entity.get();
        f.graphic.addEntity(raw);
        sourceIds[i] = static_cast<qulonglong>(raw->getId());
        sourceEntities[i] = raw;
        entity.release();
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    CHECK(typeBox->isEnabled());
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);
    for (std::size_t i = 0; i < LC_OffsetSourceGeometry::SupportedKinds.size(); ++i) {
        CHECK(typeBox->itemData(static_cast<int>(i)).toInt() ==
              static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds[i]));
    }

    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        const Snapshot before(*clone);
        const auto kind = sources[i].kind();
        const auto expected = LC_OffsetSourceGeometry::capture(*sourceEntities[i]);
        REQUIRE(expected);
        REQUIRE(expected->kind() == kind);
        CHECK(typeBox->isEnabled());
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(typeBox->isEnabled());
        before.geometry(*clone);
        CHECK_FALSE(widget.isPreparing());

        std::size_t matchingFamilyCount = 0;
        for (const auto& candidate : sources)
            if (candidate.kind() == kind) ++matchingFamilyCount;
        std::size_t candidateCount = 0;
        for (int j = 0; j < sourceBox->count(); ++j) {
            bool hasCandidateId = false;
            const auto candidateId = sourceBox->itemData(j).toULongLong(&hasCandidateId);
            if (!hasCandidateId) continue;
            std::size_t candidateIndex = sourceIds.size();
            for (std::size_t k = 0; k < sourceIds.size(); ++k)
                if (sourceIds[k] == candidateId) candidateIndex = k;
            REQUIRE(candidateIndex < sourceIds.size());
            const auto candidateGeometry = LC_OffsetSourceGeometry::capture(*sourceEntities[candidateIndex]);
            REQUIRE(candidateGeometry);
            CHECK(candidateGeometry->kind() == kind);
            ++candidateCount;
        }
        CHECK(candidateCount == matchingFamilyCount);

        int entityIndex = -1;
        for (int j = 0; j < sourceBox->count(); ++j) {
            if (sourceBox->itemData(j).toULongLong() == sourceIds[i]) entityIndex = j;
        }
        REQUIRE(entityIndex >= 0);
        sourceBox->setCurrentIndex(entityIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->hasEditableDefinition());
            CHECK_FALSE(clone->sourceDefinition());
            const LC_OffsetSourceGeometry actual{clone->definition().basis};
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(actual) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == kind);
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        }
        CHECK(sourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(selectSource->isEnabled());
        click(*selectSource);
        CHECK(sourceEntities[i]->getFlag(RS2::FlagSelected));

        f.graphic.unselect(sourceEntities[i]);
        NativeWidget reopenedWidget;
        reopenedWidget.setGraphicViewport(f.view.getViewPort());
        reopenedWidget.setEntity(clone.get());
        auto* reopenedTypeBox = reopenedWidget.findChild<QComboBox*>("cbSourceType");
        auto* reopenedSourceBox = reopenedWidget.findChild<QComboBox*>("cbSource");
        auto* reopenedSelectSource = reopenedWidget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(reopenedTypeBox); REQUIRE(reopenedSourceBox); REQUIRE(reopenedSelectSource);
        CHECK(reopenedTypeBox->currentData().toInt() == static_cast<int>(kind));
        CHECK(reopenedSourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(reopenedSelectSource->isEnabled());
        click(*reopenedSelectSource);
        CHECK(sourceEntities[i]->getFlag(RS2::FlagSelected));

        sourceEntities[i]->setFlag(RS2::FlagDeleted);
        NativeWidget lateWidget;
        lateWidget.setGraphicViewport(f.view.getViewPort());
        lateWidget.setEntity(clone.get());
        lateWidget.show();
        QApplication::processEvents();
        auto* lateTimer = lateWidget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* lateSourceBox = lateWidget.findChild<QComboBox*>("cbSource");
        auto* lateSelectSource = lateWidget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(lateTimer); REQUIRE(lateSourceBox); REQUIRE(lateSelectSource);
        REQUIRE(lateTimer->isActive());
        CHECK_FALSE(lateSourceBox->currentData().isValid());
        CHECK_FALSE(lateSelectSource->isEnabled());
        sourceEntities[i]->delFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(lateTimer, "timeout", Qt::DirectConnection));
        CHECK(lateSourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(lateSelectSource->isEnabled());
        lateWidget.hide();
        widget.activateWindow();
        QApplication::processEvents();

        auto* distance = widget.findChild<QLineEdit*>("leDistance");
        REQUIRE(distance);
        CHECK(distance->isEnabled());
        auto* side = widget.findChild<QCheckBox*>("cbTowardCentre");
        REQUIRE(side);
        CHECK(side->isEnabled());
        const bool requestedRightSide = !side->isChecked();
        side->setChecked(requestedRightSide);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->definition().towardCentre == requestedRightSide);
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK((clone->sourceDefinition()->signedDistance < 0) == requestedRightSide);
        }

        submitInput(widget, "leDistance", ".375");
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->definition().distance == Catch::Approx(.375));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(std::abs(clone->sourceDefinition()->signedDistance) == Catch::Approx(.375));
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
            if (kind == LC_OffsetSourceGeometry::Kind::Line) {
                const auto committed = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                    *clone->sourceDefinition());
                submitInput(widget, "leDistance", "-.5");
                CHECK_FALSE(widget.isPreparing());
                CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition()) == committed);
                auto* refusal = widget.findChild<QLabel*>("lRefusal");
                REQUIRE(refusal);
                CHECK(refusal->text().contains(QStringLiteral("positive distance")));
            }
        }
    }
}

TEST_CASE("Incremental source matching preserves uniqueness across all modeled families",
          "[gui][dialog][offsetcurve][source][typed][incremental][matrix]") {
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> geometries{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (const auto& geometry : geometries) {
        CAPTURE(geometry.kind());
        Fixture f;
        auto candidate = geometry.makeEntity();
        REQUIRE(candidate);
        auto* candidateEntity = candidate.get();
        f.graphic.addEntity(candidateEntity);
        candidate.release();
        for (int i = 0; i < 70; ++i) {
            f.graphic.addEntity(new RS_Point(nullptr, RS_Vector{double(i), 1000}));
        }

        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget editWidget;
        editWidget.setGraphicViewport(f.view.getViewPort());
        editWidget.setEntity(clone.get());
        auto* typeBox = editWidget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = editWidget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        typeBox->setCurrentIndex(typeBox->findData(static_cast<int>(geometry.kind())));
        const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(candidateEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(editWidget);
        REQUIRE(editWidget.lastEditResult());
        REQUIRE(*editWidget.lastEditResult());
        editWidget.hide();

        auto duplicate = geometry.makeEntity();
        REQUIRE(duplicate);
        f.graphic.addEntity(duplicate.get());
        duplicate.release();
        NativeWidget scanWidget;
        scanWidget.setGraphicViewport(f.view.getViewPort());
        scanWidget.setEntity(clone.get());
        scanWidget.show();
        auto* scanSourceBox = scanWidget.findChild<QComboBox*>("cbSource");
        auto* sliceTimer = scanWidget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(
            RS2::OverlayGraphics::OffsetSourceHighlights);
        REQUIRE(scanSourceBox);
        REQUIRE(sliceTimer);
        REQUIRE(overlay);
        REQUIRE(sliceTimer->isActive());
        CHECK(scanSourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
        REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
        CHECK(overlay->getEntityList().isEmpty());
        scanWidget.hide();
    }
}

TEST_CASE("Native source replacement covers every ordered family pair",
          "[gui][dialog][offsetcurve][source][typed][family-pairs]") {
    requireNativeHelper();
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> geometries{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (std::size_t origin = 0; origin < geometries.size(); ++origin) {
        CAPTURE(origin);
        Fixture f;
        std::array<qulonglong, geometries.size()> sourceIds{};
        for (std::size_t i = 0; i < geometries.size(); ++i) {
            auto entity = geometries[i].makeEntity();
            REQUIRE(entity);
            auto* raw = entity.get();
            f.graphic.addEntity(raw);
            sourceIds[i] = static_cast<qulonglong>(raw->getId());
            entity.release();
        }
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(clone.get());
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);

        const auto chooseSource = [&](const std::size_t family) {
            const auto kind = geometries[family].kind();
            const int typeIndex = typeBox->findData(static_cast<int>(kind));
            REQUIRE(typeIndex >= 0);
            typeBox->setCurrentIndex(typeIndex);
            const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(sourceIds[family]));
            REQUIRE(sourceIndex >= 0);
            sourceBox->setCurrentIndex(sourceIndex);
            awaitPreparation(widget);
            REQUIRE(widget.lastEditResult());
            REQUIRE(*widget.lastEditResult());
            CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));
            CHECK(sourceBox->currentData().toULongLong() == sourceIds[family]);
            if (clone->sourceDefinition()) {
                CHECK(clone->sourceDefinition()->source.kind() == kind);
            } else {
                CHECK(kind == LC_OffsetSourceGeometry::Kind::Ellipse);
                CHECK(clone->hasEditableDefinition());
            }
        };

        chooseSource(origin);
        for (std::size_t destination = 0; destination < geometries.size(); ++destination) {
            if (destination == origin) continue;
            CAPTURE(destination);
            chooseSource(destination);
        }
    }
}

TEST_CASE("Native source picker explains empty buckets for unsupported curve variants",
          "[gui][dialog][offsetcurve][source][eligibility]") {
    Fixture f;
    RS_SplineData aboveSupportedDegree;
    aboveSupportedDegree.degree = RS_Spline::MaxSupportedDegree + 1;
    aboveSupportedDegree.type = RS_SplineData::SplineType::ClampedOpen;
    aboveSupportedDegree.savedOpenType = aboveSupportedDegree.type;
    for (std::size_t i = 0; i < aboveSupportedDegree.degree + 1; ++i)
        aboveSupportedDegree.controlPoints.emplace_back(static_cast<double>(i), i % 2 ? 1.0 : 0.0);
    aboveSupportedDegree.knotslist.insert(aboveSupportedDegree.knotslist.end(),
        aboveSupportedDegree.degree + 1, 0.0);
    aboveSupportedDegree.knotslist.insert(aboveSupportedDegree.knotslist.end(),
        aboveSupportedDegree.degree + 1, 1.0);
    auto* unsupportedSpline = new RS_Spline(nullptr, aboveSupportedDegree);
    RS_SplineData oversizedWorkerSpline;
    oversizedWorkerSpline.degree = 1;
    oversizedWorkerSpline.type = oversizedWorkerSpline.savedOpenType =
        RS_SplineData::SplineType::ClampedOpen;
    oversizedWorkerSpline.controlPoints.assign(16385, RS_Vector{0, 0});
    oversizedWorkerSpline.knotslist.assign(
        oversizedWorkerSpline.controlPoints.size() + oversizedWorkerSpline.degree + 1, 0.0);
    auto* unsupportedWorkerSpline = new RS_Spline(nullptr, oversizedWorkerSpline);
    auto* unboundedHyperbola = new LC_Hyperbola(nullptr, LC_HyperbolaData{{0, 0}, {2, 0}, .5});
    RS_SplineData constrainedFitSpline{1, false};
    constrainedFitSpline.controlPoints = {{0, 0}, {4, 0}};
    constrainedFitSpline.knotslist = {0, 0, 1, 1};
    constrainedFitSpline.fitPoints = {{0, 0}, {4, 0}};
    constrainedFitSpline.fitTangentsConstrained = true;
    RS_SplineData malformedSplineData{2, false};
    malformedSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    malformedSplineData.knotslist = {0, 0, 0, 1, 1};
    RS_SplineData invalidWeightSplineData{2, false};
    invalidWeightSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    invalidWeightSplineData.knotslist = {0, 0, 0, 1, 1, 1};
    invalidWeightSplineData.weights = {1, 0, 1};
    RS_SplineData unsortedKnotSplineData{2, false};
    unsortedKnotSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    unsortedKnotSplineData.knotslist = {0, 0, 0, 1, 0, 1};
    auto* constrainedFit = new RS_Spline(nullptr, constrainedFitSpline);
    LC_SplinePointsData constrainedPointsData{false, false};
    constrainedPointsData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    constrainedPointsData.fitTangentsConstrained = true;
    LC_SplinePointsData nonplanarPointsData{false, false};
    nonplanarPointsData.useControlPoints = true;
    nonplanarPointsData.controlPoints = {{0, 0}, {1, 1, .25}};
    LC_SplinePointsData degenerateFitPointsData{false, false};
    degenerateFitPointsData.splinePoints = {{0, 0}, {1, 1}};
    degenerateFitPointsData.fitTolerance = 0.0;
    auto* constrainedPoints = new LC_SplinePoints(nullptr, constrainedPointsData);
    auto* nonplanarPoints = new LC_SplinePoints(nullptr, nonplanarPointsData);
    auto* degenerateFitPoints = new LC_SplinePoints(nullptr, degenerateFitPointsData);
    auto* malformedSpline = new RS_Spline(nullptr, malformedSplineData);
    auto* invalidWeightSpline = new RS_Spline(nullptr, invalidWeightSplineData);
    auto* unsortedKnotSpline = new RS_Spline(nullptr, unsortedKnotSplineData);
    auto* selfIntersectingPolyline = new RS_Polyline;
    selfIntersectingPolyline->addVertex({0, 0});
    selfIntersectingPolyline->addVertex({2, 2});
    selfIntersectingPolyline->addVertex({0, 2});
    selfIntersectingPolyline->addVertex({2, 0});
    selfIntersectingPolyline->endPolyline();
    f.graphic.addEntity(selfIntersectingPolyline);
    auto* lossyProjectedPolyline = new RS_Polyline;
    lossyProjectedPolyline->addVertex({0, 0});
    lossyProjectedPolyline->addVertex({2, 0});
    lossyProjectedPolyline->setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS"),
        std::make_shared<DRW_Variant>(1040, .125)});
    auto* projectedEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2}, {3, 1}, .4, 0, 0, false});
    projectedEllipse->setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS"),
        std::make_shared<DRW_Variant>(1070, 0),
        std::make_shared<DRW_Variant>(1010, DRW_Coord{.3, .4, .8660254037844386})});
    auto* nonplanarEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2, .25}, {3, 1}, .4, 0, 1, false});
    auto* degenerateEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2}, {0, 0}, .4, 0, 1, false});
    auto* degenerateLine = new RS_Line(nullptr, RS_LineData{{1, 1}, {1, 1}});
    auto* zeroRadiusArc = new RS_Arc(nullptr, RS_ArcData{{0, 0}, 0, .1, 1, false});
    auto* zeroRadiusCircle = new RS_Circle(nullptr, RS_CircleData{{0, 0}, 0});
    auto* invalidParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{1, 0}, RS_Vector{2, 0}}});
    f.graphic.addEntity(unsupportedSpline);
    f.graphic.addEntity(unsupportedWorkerSpline);
    f.graphic.addEntity(unboundedHyperbola);
    f.graphic.addEntity(constrainedFit);
    f.graphic.addEntity(constrainedPoints);
    f.graphic.addEntity(nonplanarPoints);
    f.graphic.addEntity(degenerateFitPoints);
    f.graphic.addEntity(malformedSpline);
    f.graphic.addEntity(invalidWeightSpline);
    f.graphic.addEntity(unsortedKnotSpline);
    f.graphic.addEntity(lossyProjectedPolyline);
    f.graphic.addEntity(projectedEllipse);
    f.graphic.addEntity(nonplanarEllipse);
    f.graphic.addEntity(degenerateEllipse);
    f.graphic.addEntity(degenerateLine);
    f.graphic.addEntity(zeroRadiusArc);
    f.graphic.addEntity(zeroRadiusCircle);
    f.graphic.addEntity(invalidParabola);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const Snapshot before(*clone);

    for (const auto kind : {LC_OffsetSourceGeometry::Kind::Ellipse,
                            LC_OffsetSourceGeometry::Kind::Spline,
                            LC_OffsetSourceGeometry::Kind::SplinePoints,
                            LC_OffsetSourceGeometry::Kind::Parabola,
                            LC_OffsetSourceGeometry::Kind::BoundedHyperbola,
                            LC_OffsetSourceGeometry::Kind::Line,
                            LC_OffsetSourceGeometry::Kind::Arc,
                            LC_OffsetSourceGeometry::Kind::Circle,
                            LC_OffsetSourceGeometry::Kind::Polyline}) {
        CAPTURE(kind);
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(sourceBox->count() == 1);
        const QString expectedPlaceholder = kind == LC_OffsetSourceGeometry::Kind::Ellipse
            ? QStringLiteral("Embedded source (not found)")
            : QStringLiteral("No supported source entities");
        CHECK(sourceBox->itemText(0) == expectedPlaceholder);
        CHECK_FALSE(sourceBox->itemData(0).isValid());
        CHECK_FALSE(selectSource->isEnabled());
        CHECK_FALSE(unsupportedSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(unboundedHyperbola->getFlag(RS2::FlagSelected));
        CHECK_FALSE(constrainedFit->getFlag(RS2::FlagSelected));
        CHECK_FALSE(constrainedPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(nonplanarPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateFitPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(malformedSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(invalidWeightSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(unsortedKnotSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(selfIntersectingPolyline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(lossyProjectedPolyline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(projectedEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(nonplanarEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateLine->getFlag(RS2::FlagSelected));
        CHECK_FALSE(zeroRadiusArc->getFlag(RS2::FlagSelected));
        CHECK_FALSE(zeroRadiusCircle->getFlag(RS2::FlagSelected));
        CHECK_FALSE(invalidParabola->getFlag(RS2::FlagSelected));
        before.geometry(*clone);
    }
}

TEST_CASE("Native source picker admits only tangent splines matching their exact curve",
          "[gui][dialog][offsetcurve][source][eligibility][tangents]") {
    Fixture f;
    RS_Spline matched{nullptr, RS_SplineData{3, false}};
    REQUIRE(matched.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    CHECK(matched.fitTangentsMatchCurve());
    auto* supported = new RS_Spline(nullptr, matched.getData());

    RS_SplineData rationalData = matched.getData();
    rationalData.weights.assign(rationalData.controlPoints.size(), 1.0);
    rationalData.weights[1] = 0.75;
    rationalData.weights[rationalData.weights.size() - 2] = 0.8;
    rationalData.fitTolerance = 1e-2;
    rationalData.fitPoints.clear();
    RS_Spline rationalEvaluator{nullptr, rationalData};
    double parameterStart = 0.0;
    double parameterEnd = 0.0;
    REQUIRE(rationalEvaluator.getParameterDomain(parameterStart, parameterEnd));
    for (const double fraction : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        const double parameter = parameterStart +
                                 (parameterEnd - parameterStart) * fraction;
        LC_CurveJet jet;
        REQUIRE(rationalEvaluator.tryEvaluateJet(
            parameter, fraction == 1.0 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right, jet));
        rationalData.fitPoints.push_back(jet.point);
    }
    auto* supportedRational = new RS_Spline(nullptr, rationalData);
    REQUIRE(supportedRational->fitTangentsMatchCurve());

    RS_SplineData rationalQuadraticData{2, false};
    rationalQuadraticData.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
    rationalQuadraticData.knotslist = {0, 0, 0, 1, 1, 1};
    rationalQuadraticData.weights = {1.0, 0.7, 1.0};
    rationalQuadraticData.fitTangentsConstrained = true;
    rationalQuadraticData.fitTolerance = 1e-2;
    rationalQuadraticData.fitStartTangent = {2, 3};
    rationalQuadraticData.fitEndTangent = {3, -3};
    RS_Spline rationalQuadraticEvaluator{nullptr, rationalQuadraticData};
    for (const double fraction : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(rationalQuadraticEvaluator.tryEvaluateJet(
            fraction, fraction == 1.0 ? LC_CurveEvaluationSide::Left
                                      : LC_CurveEvaluationSide::Right, jet));
        rationalQuadraticData.fitPoints.push_back(jet.point);
    }
    auto* supportedRationalQuadratic =
        new RS_Spline(nullptr, rationalQuadraticData);
    REQUIRE(supportedRationalQuadratic->fitTangentsMatchCurve());

    RS_SplineData linearTangentData{1, false};
    linearTangentData.controlPoints = {{0, 0}, {4, 0}};
    linearTangentData.knotslist = {0, 0, 1, 1};
    linearTangentData.weights = {1.0, 1.0};
    linearTangentData.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
    linearTangentData.fitTangentsConstrained = true;
    linearTangentData.fitTolerance = 1e-8;
    linearTangentData.fitStartTangent = {1, 0};
    linearTangentData.fitEndTangent = {2, 0};
    auto* supportedLinear = new RS_Spline(nullptr, linearTangentData);
    REQUIRE(supportedLinear->fitTangentsMatchCurve());
    RS_SplineData oneEndedLinearData = linearTangentData;
    oneEndedLinearData.fitEndTangent = {0, 0};
    auto* supportedOneEndedLinear =
        new RS_Spline(nullptr, oneEndedLinearData);
    REQUIRE(supportedOneEndedLinear->fitTangentsMatchCurve());

    LC_SplinePointsData tangentPointsData{false, false};
    tangentPointsData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    LC_SplinePoints tangentPointsEvaluator{nullptr, tangentPointsData};
    LC_CurveJet tangentPointsStart;
    LC_CurveJet tangentPointsEnd;
    REQUIRE(tangentPointsEvaluator.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, tangentPointsStart));
    REQUIRE(tangentPointsEvaluator.tryEvaluateJet(
        static_cast<double>(tangentPointsEvaluator.getSegmentCount()),
        LC_CurveEvaluationSide::Left, tangentPointsEnd));
    tangentPointsData.fitTangentsConstrained = true;
    tangentPointsData.fitTolerance = 1e-7;
    tangentPointsData.fitStartTangent = tangentPointsStart.first;
    tangentPointsData.fitEndTangent = tangentPointsEnd.first;
    auto* supportedTangentPoints =
        new LC_SplinePoints(nullptr, tangentPointsData);
    REQUIRE(supportedTangentPoints->fitTangentsMatchCurve());

    RS_SplineData inconsistent = matched.getData();
    inconsistent.fitPoints[1].y += 1.0;
    auto* refused = new RS_Spline(nullptr, inconsistent);
    f.graphic.addEntity(supported);
    f.graphic.addEntity(supportedRational);
    f.graphic.addEntity(supportedRationalQuadratic);
    f.graphic.addEntity(supportedLinear);
    f.graphic.addEntity(supportedOneEndedLinear);
    f.graphic.addEntity(supportedTangentPoints);
    f.graphic.addEntity(refused);

    std::unique_ptr<LC_OffsetCurve> clone(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone->setDistance(.05));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const Snapshot before(*clone);

    const int splineIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineIndex >= 0);
    typeBox->setCurrentIndex(splineIndex);
    CHECK(sourceBox->count() == 6);
    CHECK(sourceBox->isEnabled());
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supported->getId())) > 0);
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedRational->getId())) > 0);
    const int linearCandidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedLinear->getId()));
    CHECK(linearCandidateIndex > 0);
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedOneEndedLinear->getId())) > 0);
    const int candidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedRationalQuadratic->getId()));
    CHECK(candidateIndex > 0);
    CHECK_FALSE(supported->getFlag(RS2::FlagSelected));
    CHECK_FALSE(supportedRational->getFlag(RS2::FlagSelected));
    CHECK_FALSE(supportedRationalQuadratic->getFlag(RS2::FlagSelected));
    CHECK_FALSE(refused->getFlag(RS2::FlagSelected));
    before.geometry(*clone);

    sourceBox->setCurrentIndex(candidateIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    INFO("edit refusal=" << static_cast<int>(widget.lastEditResult()->refusal)
         << ", worker refusal=" << (widget.lastWorkerResult()
             ? static_cast<int>(widget.lastWorkerResult()->refusal) : -1)
         << ", worker engine=" << (widget.lastWorkerResult() && widget.lastWorkerResult()->engineStatus
             ? static_cast<int>(*widget.lastWorkerResult()->engineStatus) : -1));
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Spline);
    const auto* committed = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committed);
    CHECK(committed->degree == 2);
    CHECK(committed->fitTangentsConstrained);
    CHECK(committed->weights == rationalQuadraticData.weights);
    CHECK(committed->fitStartTangent.distanceTo(
              rationalQuadraticData.fitStartTangent) == 0.0);
    CHECK(committed->fitEndTangent.distanceTo(
              rationalQuadraticData.fitEndTangent) == 0.0);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedRationalQuadratic->getId());

    const int refreshedLinearIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedLinear->getId()));
    REQUIRE(refreshedLinearIndex > 0);
    sourceBox->setCurrentIndex(refreshedLinearIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedLinear = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedLinear);
    CHECK(committedLinear->degree == 1);
    CHECK(committedLinear->fitTangentsConstrained);
    CHECK(committedLinear->fitStartTangent == linearTangentData.fitStartTangent);
    CHECK(committedLinear->fitEndTangent == linearTangentData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() == supportedLinear->getId());

    const int refreshedOneEndedIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedOneEndedLinear->getId()));
    REQUIRE(refreshedOneEndedIndex > 0);
    sourceBox->setCurrentIndex(refreshedOneEndedIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedOneEnded = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedOneEnded);
    CHECK(committedOneEnded->degree == 1);
    CHECK(committedOneEnded->fitTangentsConstrained);
    CHECK(committedOneEnded->fitStartTangent ==
          oneEndedLinearData.fitStartTangent);
    CHECK(committedOneEnded->fitEndTangent ==
          oneEndedLinearData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedOneEndedLinear->getId());

    const int splinePointsIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsIndex >= 0);
    typeBox->setCurrentIndex(splinePointsIndex);
    const int tangentPointsIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedTangentPoints->getId()));
    REQUIRE(tangentPointsIndex > 0);
    sourceBox->setCurrentIndex(tangentPointsIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedTangentPoints = std::get_if<LC_SplinePointsData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedTangentPoints);
    CHECK(committedTangentPoints->fitTangentsConstrained);
    CHECK(committedTangentPoints->fitStartTangent ==
          tangentPointsData.fitStartTangent);
    CHECK(committedTangentPoints->fitEndTangent ==
          tangentPointsData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedTangentPoints->getId());
}

TEST_CASE("Tangent spline replacement preserves its typed definition",
          "[gui][dialog][offsetcurve][source][eligibility][tangents]") {
    Fixture f;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    auto* candidate = new RS_Spline(nullptr, spline.getData());
    f.graphic.addEntity(candidate);

    std::unique_ptr<LC_OffsetCurve> clone(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    const auto beforeCache = RS_Spline::geometryFingerprint(clone->getData());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int splineIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineIndex >= 0);
    typeBox->setCurrentIndex(splineIndex);
    const int candidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(candidate->getId()));
    REQUIRE(candidateIndex > 0);
    sourceBox->setCurrentIndex(candidateIndex);
    awaitPreparation(widget);

    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    CHECK(widget.lastEditResult()->changed);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Spline);
    const auto* committed = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committed);
    CHECK(committed->fitTangentsConstrained);
    CHECK(committed->fitStartTangent == spline.getData().fitStartTangent);
    CHECK(committed->fitEndTangent == spline.getData().fitEndTangent);
    const auto expected = LC_OffsetSourceGeometry::capture(*candidate);
    REQUIRE(expected);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              clone->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) != beforeCache);
    CHECK(sourceBox->currentData().toULongLong() == candidate->getId());
    CHECK_FALSE(candidate->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker refuses unrepresentable source variants atomically",
          "[gui][dialog][offsetcurve][source][eligibility]") {
    Fixture f;
    LC_OffsetPolylineData closedSquare{{0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
         RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}};
    auto polyline = LC_OffsetSourceGeometry{closedSquare}.makeEntity();
    REQUIRE(polyline);
    auto* source = dynamic_cast<RS_Polyline*>(polyline.get());
    REQUIRE(source);
    f.graphic.addEntity(source);
    polyline.release();
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, 0.2);
    mixedBulgePolyline.addVertex({8, 0}, -0.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgeSource =
        LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgeSource);
    auto mixedPolylineEntity = mixedBulgeSource->makeEntity();
    REQUIRE(mixedPolylineEntity);
    auto* mixedPolyline = dynamic_cast<RS_Polyline*>(mixedPolylineEntity.get());
    REQUIRE(mixedPolyline);
    f.graphic.addEntity(mixedPolyline);
    mixedPolylineEntity.release();
    LC_SplinePointsData smoothFitData{false, false};
    smoothFitData.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    auto smoothFit = LC_OffsetSourceGeometry{smoothFitData}.makeEntity();
    REQUIRE(smoothFit);
    auto* fitSource = smoothFit.get();
    f.graphic.addEntity(fitSource);
    smoothFit.release();
    RS_SplineData unweightedSpline{1, false};
    unweightedSpline.controlPoints = {{0, 0}, {1, 0}, {2, 0}};
    unweightedSpline.knotslist = {0, 0, .5, 1, 1};
    auto plainSpline = std::make_unique<RS_Spline>(nullptr, unweightedSpline);
    auto* plainSplineSource = plainSpline.get();
    f.graphic.addEntity(plainSplineSource);
    plainSpline.release();

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const auto verifyRefusal = [&](LC_OffsetSourceGeometry::Kind kind, RS_Entity& candidate) {
        CAPTURE(kind, candidate.rtti());
        const Snapshot before(*clone);
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        int sourceIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i)
            if (sourceBox->itemData(i).toULongLong() == candidate.getId()) sourceIndex = i;
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        CHECK_FALSE(*widget.lastEditResult());
        CHECK_FALSE(widget.lastEditResult()->changed);
        CHECK_FALSE(clone->sourceDefinition());
        before.geometry(*clone);
        CHECK_FALSE(candidate.getFlag(RS2::FlagSelected));
        auto* refusal = widget.findChild<QLabel*>("lRefusal");
        REQUIRE(refusal);
        CHECK_FALSE(refusal->text().isEmpty());
    };
    const auto verifyPolylineReplacement = [&](RS_Polyline& candidate) {
        const auto expected = LC_OffsetSourceGeometry::capture(candidate);
        REQUIRE(expected);
        REQUIRE(expected->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        const auto beforeCache = RS_Spline::geometryFingerprint(clone->getData());
        const int typeIndex = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        int sourceIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i)
            if (sourceBox->itemData(i).toULongLong() == candidate.getId()) sourceIndex = i;
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed);
        REQUIRE(clone->sourceDefinition());
        CHECK(clone->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Polyline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  clone->sourceDefinition()->source) ==
              LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) != beforeCache);
        CHECK(sourceBox->currentData().toULongLong() == candidate.getId());
        CHECK_FALSE(candidate.getFlag(RS2::FlagSelected));
    };
    verifyPolylineReplacement(*source);
    verifyPolylineReplacement(*mixedPolyline);

    const int splinePointsType = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsType >= 0);
    typeBox->setCurrentIndex(splinePointsType);
    int fitIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == fitSource->getId()) fitIndex = i;
    REQUIRE(fitIndex >= 0);
    sourceBox->setCurrentIndex(fitIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    const auto capturedFit = LC_OffsetSourceGeometry::capture(*fitSource);
    REQUIRE(capturedFit);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedFit));

    const int splineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineType >= 0);
    typeBox->setCurrentIndex(splineType);
    int plainSplineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == plainSplineSource->getId()) plainSplineIndex = i;
    REQUIRE(plainSplineIndex >= 0);
    sourceBox->setCurrentIndex(plainSplineIndex);
    awaitPreparation(widget);
    const auto* refusalLabel = widget.findChild<QLabel*>("lRefusal");
    INFO("plain spline replacement attempts=" << widget.editAttemptCount()
         << ", busy=" << widget.isPreparing()
         << ", selected id=" << sourceBox->currentData().toULongLong()
         << ", ui refusal=" << (refusalLabel ? refusalLabel->text().toStdString() : "missing")
         << ", worker refusal=" << (widget.lastWorkerResult()
             ? static_cast<int>(widget.lastWorkerResult()->refusal) : -1));
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Spline);
    REQUIRE(std::holds_alternative<RS_SplineData>(clone->sourceDefinition()->source.value));
    CHECK(std::get<RS_SplineData>(clone->sourceDefinition()->source.value).weights.empty());
}

TEST_CASE("Native field Return followed by focus out does not submit twice",
          "[gui][dialog][offsetcurve][noop]") {
    Fixture f;
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort()); widget.setEntity(f.curve.get());
    widget.show(); widget.activateWindow(); QApplication::processEvents();
    auto& editor = edit(widget, "leDistance");
    type(editor, ".3"); key(editor, Qt::Key_Return);
    REQUIRE(widget.isPreparing());
    key(editor, Qt::Key_Tab);
    CHECK(widget.editAttemptCount() == 1);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(widget.editAttemptCount() == 1); const Snapshot after(*f.curve);
    key(editor, Qt::Key_Tab); QApplication::processEvents();
    CHECK(widget.editAttemptCount() == 1); after.exact(*f.curve);
}
