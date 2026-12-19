/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The offset-curve source picker as its context changes: locks, scans, viewports and worker races.

#include "lc_offsetcurve_propertiesdialog_fixture.h"

TEST_CASE("Native source picker does not guess between identical embedded sources",
          "[gui][dialog][offsetcurve][source][identity]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* second = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());

    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(sourceBox); REQUIRE(selectSource);
    CHECK(sourceBox->currentText().contains("ambiguous"));
    CHECK_FALSE(sourceBox->currentData().isValid());
    CHECK_FALSE(selectSource->isEnabled());
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK_FALSE(second->getFlag(RS2::FlagSelected));

    int secondIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == second->getId()) secondIndex = i;
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(sourceBox->currentData().toULongLong() == second->getId());
    REQUIRE(selectSource->isEnabled());
    click(*selectSource);
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK(second->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source indication is temporary and preserves drawing selection",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    auto* other = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::PermanentHighlights);
    auto* otherHighlight = new RS_Line(nullptr, RS_LineData{{0, 0}, {1, 0}});
    other->addEntity(otherHighlight);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    {
        NativeWidget widget;
        widget.setGraphicViewport(viewport);
        widget.setEntity(clone.get());
        widget.show();
        QApplication::processEvents();
        REQUIRE(overlay->getEntityList().size() == 1);
        CHECK(overlay->getEntityList().front()->isHighlighted());
        CHECK(overlay->getEntityList().front()->getLayer(false) == nullptr);
        CHECK_FALSE(source->getFlag(RS2::FlagSelected));
        CHECK(selected->getFlag(RS2::FlagSelected));
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        REQUIRE(typeBox);
        const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
        REQUIRE(lineType >= 0);
        typeBox->setCurrentIndex(lineType);
        CHECK(overlay->getEntityList().size() == 1);
        CHECK(selected->getFlag(RS2::FlagSelected));
        widget.hide();
        CHECK(overlay->getEntityList().isEmpty());
        widget.show();
        QApplication::processEvents();
        CHECK(overlay->getEntityList().size() == 1);
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        REQUIRE(timer);
        CHECK(timer->isActive());
        source->move({1, 0});
        REQUIRE(pollEventsUntil([&] { return overlay->getEntityList().isEmpty(); }));
        CHECK(overlay->getEntityList().isEmpty());
        source->move({-1, 0});
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
        source->setFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().isEmpty());
        source->delFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
        source->setVisible(false);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().isEmpty());
        source->setVisible(true);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
    }
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(other->getEntityList().contains(otherHighlight));
    CHECK(selected->getFlag(RS2::FlagSelected));
    other->removeEntity(otherHighlight);
}

TEST_CASE("Source highlighting follows newly ambiguous and unique matches",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(source);
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sourceBox);
    REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);

    auto* duplicate = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(duplicate);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
    CHECK(timer->isActive());
    CHECK(selected->getFlag(RS2::FlagSelected));

    duplicate->setFlag(RS2::FlagDeleted);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == source->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));

    duplicate->delFlag(RS2::FlagDeleted);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    REQUIRE(overlay->getEntityList().isEmpty());
    int duplicateIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == duplicate->getId()) duplicateIndex = i;
    }
    REQUIRE(duplicateIndex >= 0);
    sourceBox->setCurrentIndex(duplicateIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);
    auto* third = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(third);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == duplicate->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
}

TEST_CASE("Source selection respects live visibility and layer locking",
          "[gui][dialog][offsetcurve][source][highlight][selection]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(timer); REQUIRE(select);
    REQUIRE(timer->isActive());
    REQUIRE(select->isEnabled());

    source->setVisible(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));

    source->setVisible(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
    f.graphic.getActiveLayer()->lock(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
    f.graphic.getActiveLayer()->lock(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
    f.graphic.getActiveLayer()->freeze(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
    f.graphic.getActiveLayer()->freeze(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
}

TEST_CASE("Source selection starts disabled for hidden or locked sources",
          "[gui][dialog][offsetcurve][source][highlight][selection]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    SECTION("hidden") {
        source->setVisible(false);
        REQUIRE_FALSE(source->isVisible());
    }
    SECTION("locked") {
        f.graphic.getActiveLayer()->lock(true);
        REQUIRE(source->isLocked());
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(select);
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
}

TEST_CASE("Source watch resolves matches that become available later",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    RS_Ellipse* first = nullptr;
    RS_Ellipse* second = nullptr;
    bool initiallyAmbiguous = false;
    SECTION("initially missing") {
        REQUIRE(f.graphic.getEntityList().isEmpty());
    }
    SECTION("initially ambiguous") {
        initiallyAmbiguous = true;
        REQUIRE(f.curve->hasEditableDefinition());
    }
    if (initiallyAmbiguous) {
        first = new RS_Ellipse(nullptr, f.curve->definition().basis);
        second = new RS_Ellipse(nullptr, f.curve->definition().basis);
        f.graphic.addEntity(first);
        f.graphic.addEntity(second);
    }
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sourceBox);
    REQUIRE(overlay->getEntityList().isEmpty());
    REQUIRE(timer->isActive());
    if (initiallyAmbiguous) second->setFlag(RS2::FlagDeleted);
    else {
        first = new RS_Ellipse(nullptr, f.curve->definition().basis);
        f.graphic.addEntity(first);
    }
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
    REQUIRE(f.graphic.removeEntity(first));
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("not found", Qt::CaseInsensitive));
    auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(replacement);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == replacement->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
}

TEST_CASE("Incremental source scan restarts after same-count replacement",
          "[gui][dialog][offsetcurve][source][highlight][incremental][revision]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* removed = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(removed);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());

    const auto oldSize = f.graphic.getEntityList().size();
    const auto oldRevision = f.graphic.entityListRevision();
    REQUIRE(f.graphic.removeEntity(removed));
    auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(replacement);
    CHECK(f.graphic.getEntityList().size() == oldSize);
    CHECK(f.graphic.entityListRevision() > oldRevision);

    REQUIRE(pollEventsUntil([&] { return sliceTimer->isActive(); }));
    INFO("The restarted scan must finish before ambiguity is asserted");
    REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Incremental source scan invalidates for geometry edits and undo",
          "[gui][dialog][offsetcurve][source][highlight][incremental][undo]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* duplicate = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(duplicate);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 30}, {double(i + 1), 30}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());

    auto* movedDuplicate = static_cast<RS_Ellipse*>(duplicate->clone());
    movedDuplicate->move(RS_Vector{1000, 0});
    REQUIRE(f.graphic.undoableModify(viewport, [&](LC_DocumentModificationBatch& batch) {
        batch.replace(duplicate, movedDuplicate);
        return true;
    }));
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 &&
            sourceBox->currentData().toULongLong() == first->getId();
    }));
    CHECK(sourceBox->currentData().toULongLong() == first->getId());

    REQUIRE(f.graphic.undo());
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().isEmpty() &&
            sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive);
    }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Incremental source scan restarts after a layer lock change",
          "[gui][dialog][offsetcurve][source][highlight][incremental][layer]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}}));
    }
    auto* layer = f.graphic.getActiveLayer();
    layer->lock(true);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(select);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK_FALSE(select->isEnabled());

    layer->lock(false);
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 && select->isEnabled();
    }));
    CHECK(sourceBox->currentData().toULongLong() == source->getId());
    CHECK(select->isEnabled());
}

TEST_CASE("Incremental source scan restarts after layer visibility changes",
          "[gui][dialog][offsetcurve][source][highlight][incremental][visibility]") {
    Fixture f;
    auto* layer = f.graphic.getActiveLayer();
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(layer);
    f.graphic.addEntity(source);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 45}, {double(i + 1), 45}}));
    }
    layer->freeze(true);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(select);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK_FALSE(select->isEnabled());

    layer->freeze(false);
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 && select->isEnabled();
    }));
    CHECK(overlay->getEntityList().front()->isHighlighted());
}

TEST_CASE("Incremental source scan does not publish across document lifetime changes",
          "[gui][dialog][offsetcurve][source][highlight][incremental][lifetime]") {
    Fixture f;
    SECTION("document replaced") {
        auto initial = std::make_unique<Graphic>();
        initial->initForNewDocument();
        initial->onLoadingCompleted();
        for (int i = 0; i < 100; ++i) {
            initial->addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 50}, {double(i + 1), 50}}));
        }
        auto replacementDocument = std::make_unique<Graphic>();
        replacementDocument->initForNewDocument();
        replacementDocument->onLoadingCompleted();
        auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
        replacementDocument->addEntity(replacement);
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(initial.get());
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(viewport.get());
        widget.setEntity(clone.get());
        widget.show();
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        REQUIRE(timer);
        REQUIRE(sliceTimer);
        REQUIRE(sourceBox);
        REQUIRE(sliceTimer->isActive());

        viewport->setDocument(replacementDocument.get());
        REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
        overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        CHECK(overlay->getEntityList().size() == 1);
        CHECK(sourceBox->currentData().toULongLong() == replacement->getId());
        viewport.reset();
    }
    SECTION("document destroyed") {
        auto document = std::make_unique<Graphic>();
        document->initForNewDocument();
        document->onLoadingCompleted();
        for (int i = 0; i < 100; ++i) {
            document->addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 60}, {double(i + 1), 60}}));
        }
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(document.get());
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(viewport.get());
        widget.setEntity(clone.get());
        widget.show();
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        REQUIRE(timer);
        REQUIRE(sliceTimer);
        REQUIRE(sliceTimer->isActive());

        document.reset();
        QCoreApplication::processEvents();
        CHECK_FALSE(timer->isActive());
        CHECK_FALSE(sliceTimer->isActive());
        CHECK(viewport->getDocument() == nullptr);
        viewport.reset();
    }
}

TEST_CASE("Cancelled incremental source scan cannot publish a stale highlight",
          "[gui][dialog][offsetcurve][source][highlight][incremental][cancel]") {
    Fixture f;
    f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
    f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 70}, {double(i + 1), 70}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sliceTimer);
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer->isActive());

    widget.hide();
    CHECK_FALSE(timer->isActive());
    CHECK_FALSE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());
    REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());

    widget.show();
    REQUIRE(sliceTimer->isActive());
    REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Missing source watch stops when viewport or document changes",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(&f.graphic);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer);
    REQUIRE(timer->isActive());
    SECTION("viewport destroyed") {
        viewport.reset();
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK_FALSE(timer->isActive());
    }
    SECTION("document replaced") {
        Graphic other;
        other.initForNewDocument(); other.onLoadingCompleted();
        viewport->setDocument(&other);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(timer->isActive());
        viewport.reset();
    }
}

TEST_CASE("Missing source watch stops when its document is destroyed",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto document = std::make_unique<Graphic>();
    document->initForNewDocument(); document->onLoadingCompleted();
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(document.get());
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer);
    REQUIRE(timer->isActive());
    document.reset();
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(timer->isActive());
    viewport.reset();
}

TEST_CASE("Source highlight monitoring stops after viewport invalidation",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(source);
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(&f.graphic);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer); REQUIRE(timer->isActive());
    SECTION("viewport destroyed") {
        viewport.reset();
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK_FALSE(timer->isActive());
    }
    SECTION("document replaced") {
        Graphic other;
        other.initForNewDocument(); other.onLoadingCompleted();
        viewport->setDocument(&other);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(timer->isActive());
        viewport.reset();
    }
}

TEST_CASE("Source highlight monitoring stops after document destruction",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto document = std::make_unique<Graphic>();
    document->initForNewDocument(); document->onLoadingCompleted();
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    document->addEntity(source);
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(document.get());
    struct RedrawObserver final : LC_GraphicViewPortListener {
        int count = 0;
        void onViewportRedrawNeeded(RS2::RedrawMethod, bool) override { ++count; }
    } observer;
    viewport->addViewportListener(&observer);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(timer); REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);
    struct TeardownObserver final : RS_LayerListListener {
        LC_GraphicViewport* viewport = nullptr;
        QTimer* timer = nullptr;
        bool called = false, documentExpired = false, timerInvoked = false;
        void layerListDestroyed() override {
            called = true;
            documentExpired = viewport->getDocument() == nullptr;
            timerInvoked = QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
        }
    } teardown;
    teardown.viewport = viewport.get();
    teardown.timer = timer;
    document->addLayerListListener(&teardown);
    observer.count = 0;
    document.reset();
    CHECK(teardown.called);
    CHECK(teardown.documentExpired);
    CHECK(teardown.timerInvoked);
    CHECK(viewport->getDocument() == nullptr);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(timer->isActive());
    CHECK(overlay->getEntityList().isEmpty());
    QApplication::processEvents();
    CHECK(observer.count == 0);
    viewport.reset();
}

TEST_CASE("Viewport forgets a destroyed block document",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    REQUIRE(lc::test::application());
    std::optional<RS_Block> document;
    document.emplace(nullptr, RS_BlockData{"test", {0, 0}, false});
    LC_GraphicViewport viewport;
    auto* const address = &*document;
    viewport.setDocument(address);
    REQUIRE(viewport.getDocument() == address);
    RS_Line source(nullptr, RS_LineData{{0, 0}, {1, 0}});
    auto lease = viewport.highlightOffsetSource(source);
    REQUIRE(lease);
    auto* overlay = viewport.getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay->getEntityList().size() == 1);
    document.reset();
    CHECK(viewport.getDocument() == nullptr);
    document.emplace(nullptr, RS_BlockData{"replacement", {0, 0}, false});
    REQUIRE(&*document == address);
    viewport.setDocument(&*document);
    CHECK(viewport.getDocument() == &*document);
    CHECK(overlay->getEntityList().isEmpty());
}

TEST_CASE("Offset source highlight leases survive viewport document changes and destruction",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    REQUIRE(lc::test::application());
    Graphic first, second;
    first.initForNewDocument(); first.onLoadingCompleted();
    second.initForNewDocument(); second.onLoadingCompleted();
    RS_Line source(nullptr, RS_LineData{{0, 0}, {1, 0}});
    std::shared_ptr<void> lease;
    {
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(&first);
        auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        lease = viewport->highlightOffsetSource(source);
        REQUIRE(lease);
        CHECK(overlay->getEntityList().size() == 1);
        viewport->setDocument(&second);
        CHECK(overlay->getEntityList().isEmpty());
        lease.reset();
        lease = viewport->highlightOffsetSource(source);
        REQUIRE(lease);
        CHECK(overlay->getEntityList().size() == 1);
    }
    lease.reset();
    QApplication::processEvents();
}

TEST_CASE("Ambiguous embedded sources are not automatically highlighted",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* second = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    CHECK(overlay->getEntityList().isEmpty());
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK_FALSE(second->getFlag(RS2::FlagSelected));
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(sourceBox);
    const int index = sourceBox->findData(QVariant::fromValue<qulonglong>(second->getId()));
    REQUIRE(index >= 0);
    sourceBox->setCurrentIndex(index);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(overlay->getEntityList().size() == 1);
}

TEST_CASE("Source indication follows successful cross-family replacement",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* original = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* parabola = new LC_Parabola(
        nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(original);
    f.graphic.addEntity(parabola);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<RS_Ellipse*>(overlay->getEntityList().front()) != nullptr);
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int typeIndex = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(typeIndex >= 0);
    typeBox->setCurrentIndex(typeIndex);
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<RS_Ellipse*>(overlay->getEntityList().front()) != nullptr);
    const int index = sourceBox->findData(QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(index >= 0);
    sourceBox->setCurrentIndex(index);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<LC_Parabola*>(overlay->getEntityList().front()) != nullptr);
    CHECK_FALSE(original->getFlag(RS2::FlagSelected));
    CHECK_FALSE(parabola->getFlag(RS2::FlagSelected));
}

TEST_CASE("Cancelling a duplicate source replacement retains the committed identity",
          "[gui][dialog][offsetcurve][source][identity][async]") {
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
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    const int firstIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(first->getId()));
    REQUIRE(firstIndex >= 0);
    sourceBox->setCurrentIndex(firstIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto sourceBefore = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    REQUIRE(sourceBefore);

    const int secondIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(second->getId()));
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    REQUIRE(widget.isPreparing());
    widget.cancelPreparation();
    CHECK_FALSE(widget.isPreparing());
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
    REQUIRE(clone->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition()) == sourceBefore);
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    observeCancelledReplies();
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
}

TEST_CASE("Native source replacement refuses a changed or deleted worker input",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    RS_Entity* candidate = nullptr;
    LC_OffsetSourceGeometry::Kind kind;
    bool deleted = false;
    SECTION("generalized line moves") {
        candidate = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        kind = LC_OffsetSourceGeometry::Kind::Line;
        REQUIRE(candidate->rtti() == RS2::EntityLine);
    }
    SECTION("ellipse is deleted") {
        candidate = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
        kind = LC_OffsetSourceGeometry::Kind::Ellipse;
        deleted = true;
        REQUIRE(candidate->rtti() == RS2::EntityEllipse);
    }
    SECTION("generalized line is deleted") {
        candidate = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        kind = LC_OffsetSourceGeometry::Kind::Line;
        deleted = true;
        REQUIRE(candidate->rtti() == RS2::EntityLine);
    }
    SECTION("ellipse moves") {
        candidate = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
        kind = LC_OffsetSourceGeometry::Kind::Ellipse;
        REQUIRE(candidate->rtti() == RS2::EntityEllipse);
    }
    REQUIRE(candidate);
    f.graphic.addEntity(candidate);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    const auto before = clone->definition();
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int typeIndex = typeBox->findData(static_cast<int>(kind));
    REQUIRE(typeIndex >= 0);
    typeBox->setCurrentIndex(typeIndex);
    const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(candidate->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    REQUIRE(widget.isPreparing());
    if (deleted) candidate->setFlag(RS2::FlagDeleted);
    else candidate->move({1, 0});
    awaitPreparation(widget);
    CHECK(clone->hasEditableDefinition());
    definitionEqual(clone->definition(), before);
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    auto* refusal = widget.findChild<QLabel*>("lRefusal");
    REQUIRE(refusal);
    CHECK_FALSE(refusal->text().isEmpty());
}

TEST_CASE("Native source picker offers supported spline and polyline variants",
          "[gui][dialog][offsetcurve][source][eligibility][variants]") {
    Fixture f;
    RS_SplineData linear{1, false};
    linear.controlPoints = {{0, 0}, {2, 1}, {4, 0}};
    linear.knotslist = {0, 0, .5, 1, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {3, 2}, {4, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    cubic.weights = {1, .8, 1.2, 1};
    const auto rationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(.75 + .5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quartic = rationalSpline(4);
    const RS_SplineData sextic = rationalSpline(6);
    auto* degreeOne = new RS_Spline(nullptr, linear);
    auto* degreeThree = new RS_Spline(nullptr, cubic);
    auto* degreeFour = new RS_Spline(nullptr, quartic);
    auto* degreeSix = new RS_Spline(nullptr, sextic);
    auto* openBulgePolyline = new RS_Polyline;
    openBulgePolyline->addVertex({0, 0}, .2);
    openBulgePolyline->addVertex({8, 0});
    openBulgePolyline->addVertex({8, 6});
    openBulgePolyline->endPolyline();
    f.graphic.addEntity(degreeOne);
    f.graphic.addEntity(degreeThree);
    f.graphic.addEntity(degreeFour);
    f.graphic.addEntity(degreeSix);
    f.graphic.addEntity(openBulgePolyline);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);

    const auto checkCandidates = [&](LC_OffsetSourceGeometry::Kind kind,
                                     std::initializer_list<RS_Entity*> expected) {
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        std::vector<qulonglong> actual;
        for (int i = 0; i < sourceBox->count(); ++i) {
            bool isEntityId = false;
            const auto id = sourceBox->itemData(i).toULongLong(&isEntityId);
            if (isEntityId) actual.push_back(id);
        }
        REQUIRE(actual.size() == expected.size());
        for (auto* entity : expected) {
            const auto captured = LC_OffsetSourceGeometry::capture(*entity);
            REQUIRE(captured);
            CHECK(captured->kind() == kind);
            CHECK(std::find(actual.begin(), actual.end(),
                            static_cast<qulonglong>(entity->getId())) != actual.end());
        }
        CHECK_FALSE(widget.isPreparing());
        CHECK_FALSE(clone->sourceDefinition());
    };

    checkCandidates(LC_OffsetSourceGeometry::Kind::Spline,
                    {degreeOne, degreeThree, degreeFour, degreeSix});
    checkCandidates(LC_OffsetSourceGeometry::Kind::Polyline, {openBulgePolyline});
}

TEST_CASE("Native source picker disables a deleted source candidate",
          "[gui][dialog][offsetcurve][source][stale]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);

    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    CHECK_FALSE(line->getFlag(RS2::FlagSelected));
    CHECK(selectSource->isEnabled());

    line->setFlag(RS2::FlagDeleted);
    typeBox->setCurrentIndex(typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Ellipse)));
    typeBox->setCurrentIndex(lineType);
    CHECK(sourceBox->count() == 1);
    CHECK(sourceBox->itemText(0) == QStringLiteral("Embedded source (not found)"));
    CHECK_FALSE(sourceBox->itemData(0).isValid());
    CHECK_FALSE(selectSource->isEnabled());
    click(*selectSource);
    CHECK_FALSE(line->getFlag(RS2::FlagSelected));
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
}

TEST_CASE("Native source picker refuses a candidate changed during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone);
    const Snapshot before(*clone);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    line->move(RS_Vector{0, 3});
    awaitPreparation(widget);

    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    before.exact(*clone);
    CHECK_FALSE(clone->sourceDefinition());
}

TEST_CASE("Native source picker refuses a deleted candidate during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone);
    const Snapshot before(*clone);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    line->setFlag(RS2::FlagDeleted);
    awaitPreparation(widget);

    CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    before.exact(*clone);
    CHECK_FALSE(clone->sourceDefinition());
}

TEST_CASE("Native source picker refuses a viewport or document swap during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async][context]") {
    for (const bool viewportSwap : {false, true}) {
        CAPTURE(viewportSwap);
        Fixture f;
        requireNativeHelper();
        Graphic other;
        other.initForNewDocument();
        other.onLoadingCompleted();
        lc::test::TestGraphicView otherView;
        otherView.setDocument(&other);
        auto* currentView = &f.view;
        auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        f.graphic.addEntity(line);
        auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        REQUIRE(clone);
        const Snapshot before(*clone);
        NativeWidget widget;
        widget.setGraphicViewport(currentView->getViewPort());
        widget.setEntity(clone.get());
        widget.show();
        QApplication::processEvents();
        const auto restoreContext = qScopeGuard([&] {
            widget.cancelPreparation();
            widget.setGraphicViewport(f.view.getViewPort());
            f.view.setDocument(&f.graphic);
        });
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox); REQUIRE(sourceBox);
        const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
        REQUIRE(lineType >= 0);
        typeBox->setCurrentIndex(lineType);
        int lineIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i) {
            if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
        }
        REQUIRE(lineIndex >= 0);
        sourceBox->setCurrentIndex(lineIndex);
        REQUIRE(widget.isPreparing());
        if (viewportSwap) {
            currentView = &otherView;
            widget.setGraphicViewport(currentView->getViewPort());
        }
        else {
            f.view.setDocument(&other);
        }
        awaitPreparation(widget);

        before.exact(*clone);
        CHECK_FALSE(clone->sourceDefinition());
        CHECK(other.isEmpty());
        CHECK_FALSE(widget.lastEditResult());
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    }
}

TEST_CASE("Native source picker ignores a late reply after the edited target changes",
          "[gui][dialog][offsetcurve][source][stale][async][cancel]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto originalTarget = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto replacementTarget = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(originalTarget); REQUIRE(replacementTarget);
    const Snapshot originalBefore(*originalTarget);
    const Snapshot replacementBefore(*replacementTarget);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(originalTarget.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    widget.setEntity(replacementTarget.get());
    CHECK_FALSE(widget.isPreparing());
    observeCancelledReplies();

    originalBefore.exact(*originalTarget);
    replacementBefore.exact(*replacementTarget);
    CHECK_FALSE(originalTarget->sourceDefinition());
    CHECK_FALSE(replacementTarget->sourceDefinition());
    CHECK_FALSE(widget.lastEditResult());
}
