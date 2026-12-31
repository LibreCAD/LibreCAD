/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License
** as published by the Free Software Foundation; either version 2
** of the License, or (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
**********************************************************************/

// Issue #2957: distinguish rounding in composed rotations from a true shear.
// An INSERT can draw a sheared expansion, but edits to the stored source fields
// must still be representable with a single rotation and two scale factors.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <cstdint>
#include <utility>
#include <vector>

#include "lc_actiontestsupport.h"
#include "lc_filtertestsupport.h"
#include "lc_sourcefonts.h"
#include "lc_dimarrowblock.h"
#include "lc_dimarc.h"
#include "lc_dimordinate.h"
#include "rs_dimangular.h"
#include "rs_dimdiametric.h"
#include "rs_dimlinear.h"
#include "rs_dimradial.h"
#include "rs_font.h"
#include "rs_fontlist.h"
#include "rs_mtext.h"
#include "lc_insert_transform.h"
#include "lc_copyutils.h"
#include "lc_documentinvariants.h"
#include "lc_dimstyle.h"
#include "lc_linetype.h"
#include "lc_selectedset.h"
#include "lc_selectedsetlistener.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_clipboard.h"
#include "rs_dimaligned.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_spline.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_math.h"

TEST_CASE("Clipboard INSERT binds copied external block to clipboard lifetime",
          "[copy][insert][block-source]") {
    REQUIRE(lc::test::application() != nullptr);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    RS_Insert* result = nullptr;
    {
        RS_Graphic library;
        library.initForNewDocument();
        auto* dash = new LC_LineType("ExternalPattern");
        dash->pattern = {1.5, -0.5};
        REQUIRE(library.addLineType(dash));
        auto* definition = new RS_Block(&library, RS_BlockData("External", {0, 0}, false));
        library.addBlock(definition);
        auto* member = new RS_Line(definition, {0, 0}, {4, 0});
        RS_Pen pen;
        pen.setLineTypeName("ExternalPattern");
        member->setPen(pen);
        definition->addEntity(member);

        RS_Graphic drawing;
        drawing.initForNewDocument();
        RS_InsertData data("External", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}, library.getBlockList());
        auto* source = new RS_Insert(&drawing, data);
        drawing.addEntity(source);
        drawing.select(QList<RS_Entity*>{source}, true);
        QList<RS_Entity*> selected{source};
        const auto copied = LC_CopyUtils::copy({0, 0}, selected, &drawing);
        REQUIRE(copied.size() == 1);
        result = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(result);
        REQUIRE(clipboard->findBlock("External") != nullptr);
        REQUIRE(clipboard->findLineType("ExternalPattern") != nullptr);
        CHECK(clipboard->findLineType("ExternalPattern")->pattern == std::vector<double>{1.5, -0.5});
        CHECK(result->getData().blockSource == clipboard->getBlockList());
        CHECK(result->getBlockForInsert() == clipboard->findBlock("External"));
    }
    // Both source documents have gone away; the clipboard remains usable.
    REQUIRE(result->tryRefresh());
    REQUIRE(result->count() == 1);
    const auto* line = dynamic_cast<const RS_Line*>(result->entityAt(0));
    REQUIRE(line);
    CHECK(line->getStartpoint().x == Catch::Approx(2.0));
    CHECK(line->getEndpoint().x == Catch::Approx(6.0));
}

TEST_CASE("Nested external block INSERT binds to clipboard definitions",
          "[copy][insert][block-source]") {
    REQUIRE(lc::test::application() != nullptr);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    RS_Insert* result = nullptr;
    {
        RS_Graphic library;
        library.initForNewDocument();
        auto* leaf = new RS_Block(&library, RS_BlockData("ExternalLeaf", {0, 0}, false));
        library.addBlock(leaf);
        leaf->addEntity(new RS_Line(leaf, {0, 0}, {4, 0}));

        RS_Graphic drawing;
        drawing.initForNewDocument();
        auto* outer = new RS_Block(&drawing, RS_BlockData("OuterGroup", {0, 0}, false));
        drawing.addBlock(outer);
        auto* group = new RS_Block(outer, RS_BlockData("Embedded", {0, 0}, false));
        outer->addEntity(group);
        group->addEntity(new RS_Insert(group,
            RS_InsertData("ExternalLeaf", {1, 0}, {1, 1}, 0, 1, 1, {0, 0}, library.getBlockList())));
        auto* source = new RS_Insert(&drawing,
            RS_InsertData("OuterGroup", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        drawing.addEntity(source);
        drawing.select(QList<RS_Entity*>{source}, true);
        QList<RS_Entity*> selected{source};
        REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &drawing).size() == 1);
        result = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(result);
        const auto* copiedOuter = clipboard->findBlock("OuterGroup");
        REQUIRE(copiedOuter);
        auto* copiedGroup = dynamic_cast<RS_EntityContainer*>(copiedOuter->entityAt(0));
        REQUIRE(copiedGroup);
        auto* copiedNested = dynamic_cast<RS_Insert*>(copiedGroup->entityAt(0));
        REQUIRE(copiedNested);
        CHECK(copiedNested->getData().blockSource == clipboard->getBlockList());
        CHECK(copiedNested->getBlockForInsert() == clipboard->findBlock("ExternalLeaf"));
    }
    REQUIRE(result->tryRefresh());
    REQUIRE(result->count() == 1);
    auto* group = dynamic_cast<RS_EntityContainer*>(result->entityAt(0));
    REQUIRE(group);
    auto* nested = dynamic_cast<RS_Insert*>(group->entityAt(0));
    REQUIRE(nested);
    CHECK(nested->getData().blockSource == clipboard->getBlockList());
    CHECK(nested->getBlockForInsert() == clipboard->findBlock("ExternalLeaf"));
    REQUIRE(nested->tryRefresh());
    CHECK(nested->count() == 1);
}

TEST_CASE("INSERT copy prefers the selected drawing's named linetype",
          "[copy][insert][block-source]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic library;
    library.initForNewDocument();
    auto* libraryDash = new LC_LineType("SharedPattern");
    libraryDash->pattern = {1, -1};
    REQUIRE(library.addLineType(libraryDash));
    auto* definition = new RS_Block(&library, RS_BlockData("External", {0, 0}, false));
    library.addBlock(definition);
    auto* member = new RS_Line(definition, {0, 0}, {4, 0});
    RS_Pen pen;
    pen.setLineTypeName("SharedPattern");
    member->setPen(pen);
    definition->addEntity(member);

    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* drawingDash = new LC_LineType("SharedPattern");
    drawingDash->pattern = {3, -2};
    REQUIRE(drawing.addLineType(drawingDash));
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("External", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, library.getBlockList()));
    drawing.addEntity(source);
    drawing.select(QList<RS_Entity*>{source}, true);
    QList<RS_Entity*> selected{source};
    REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &drawing).size() == 1);
    const auto* result = RS_Clipboard::instance()->getGraphic()->findLineType("SharedPattern");
    REQUIRE(result);
    CHECK(result->pattern == std::vector<double>{3, -2});
}

TEST_CASE("Disabled INSERT copy keeps cached geometry on clipboard-owned layers",
          "[copy][insert][block-source][disabled-cache]") {
    REQUIRE(lc::test::application() != nullptr);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    RS_Insert* result = nullptr;
    {
        RS_Graphic drawing;
        drawing.initForNewDocument();
        auto* layer = new RS_Layer("CachedLayer");
        drawing.addLayer(layer);
        auto* dash = new LC_LineType("StaleCacheDash");
        dash->pattern = {2.5, -1};
        REQUIRE(drawing.addLineType(dash));
        auto* block = new RS_Block(&drawing, RS_BlockData("Cached", {0, 0}, false));
        drawing.addBlock(block);
        auto* line = new RS_Line(block, {0, 0}, {4, 0});
        line->setLayer(layer);
        RS_Pen cachedPen;
        cachedPen.setLineTypeName("StaleCacheDash");
        line->setPen(cachedPen);
        block->addEntity(line);
        auto* source = new RS_Insert(&drawing,
            RS_InsertData("Cached", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        drawing.addEntity(source);
        REQUIRE(source->count() == 1);
        REQUIRE(source->entityAt(0)->getLayer(false) == layer);
        source->setUpdateEnabled(false);
        line->setEndpoint({9, 0}); // Cached geometry intentionally remains at 4.
        line->setPen(RS_Pen{}); // Only the disabled cache still names StaleCacheDash.
        auto* sibling = new RS_Line(&drawing, {10, 0}, {11, 0});
        drawing.addEntity(sibling);
        drawing.select(QList<RS_Entity*>{source, sibling}, true);
        QList<RS_Entity*> selected{source, sibling};
        REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &drawing).size() == 2);
        result = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(result);
        REQUIRE(result->count() == 1);
        REQUIRE(clipboard->findLayer("CachedLayer") != nullptr);
        REQUIRE(clipboard->findLineType("StaleCacheDash") != nullptr);
        CHECK(clipboard->findLineType("StaleCacheDash")->pattern == std::vector<double>{2.5, -1});
        CHECK(result->entityAt(0)->getLayer(false) == clipboard->findLayer("CachedLayer"));
        CHECK_FALSE(result->isUpdateEnabled());
        CHECK(source->entityAt(0)->getLayer(false) == layer);
    }
    REQUIRE(result->entityAt(0)->getLayer(false) == clipboard->findLayer("CachedLayer"));
    CHECK(result->entityAt(0)->isVisible());
    const auto* line = dynamic_cast<const RS_Line*>(result->entityAt(0));
    REQUIRE(line);
    CHECK(line->getStartpoint().x == Catch::Approx(1.0));
    CHECK(line->getEndpoint().x == Catch::Approx(5.0));
}

TEST_CASE("INSERT copy uses deterministic external linetype precedence",
          "[copy][insert][block-source]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic first;
    first.initForNewDocument();
    auto* firstType = new LC_LineType("SharedExternal");
    firstType->pattern = {2, -1};
    REQUIRE(first.addLineType(firstType));
    auto* firstBlock = new RS_Block(&first, RS_BlockData("First", {0, 0}, false));
    first.addBlock(firstBlock);
    auto* firstLine = new RS_Line(firstBlock, {0, 0}, {1, 0});
    RS_Pen pen;
    pen.setLineTypeName("SharedExternal");
    firstLine->setPen(pen);
    firstBlock->addEntity(firstLine);

    RS_Graphic second;
    second.initForNewDocument();
    auto* secondType = new LC_LineType("SharedExternal");
    secondType->pattern = {5, -1};
    REQUIRE(second.addLineType(secondType));
    auto* secondBlock = new RS_Block(&second, RS_BlockData("Second", {0, 0}, false));
    second.addBlock(secondBlock);
    auto* secondLine = new RS_Line(secondBlock, {0, 0}, {1, 0});
    secondLine->setPen(pen);
    secondBlock->addEntity(secondLine);

    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* outer = new RS_Block(&drawing, RS_BlockData("Outer", {0, 0}, false));
    drawing.addBlock(outer);
    outer->addEntity(new RS_Insert(outer,
        RS_InsertData("First", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, first.getBlockList())));
    outer->addEntity(new RS_Insert(outer,
        RS_InsertData("Second", {0, 2}, {1, 1}, 0, 1, 1, {0, 0}, second.getBlockList())));
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("Outer", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    drawing.select(QList<RS_Entity*>{source}, true);
    QList<RS_Entity*> selected{source};
    REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &drawing).size() == 1);
    const auto* copied = RS_Clipboard::instance()->getGraphic()->findLineType("SharedExternal");
    REQUIRE(copied);
    CHECK(copied->pattern == std::vector<double>{2, -1});
}

TEST_CASE("Disabled INSERT copy refuses an unresolvable cached layer before transfer",
          "[copy][insert][block-source][disabled-cache]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic foreign;
    foreign.initForNewDocument();
    auto* foreignLayer = new RS_Layer("UnreachableLayer");
    foreign.addLayer(foreignLayer);
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* block = new RS_Block(&drawing, RS_BlockData("UnreachableCache", {0, 0}, false));
    drawing.addBlock(block);
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("UnreachableCache", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    REQUIRE(source->count() == 1);
    source->setUpdateEnabled(false);
    auto* cached = source->entityAt(0);
    cached->setLayer(foreignLayer);
    auto* sibling = new RS_Line(&drawing, {4, 0}, {5, 0});
    drawing.addEntity(sibling);
    drawing.select(QList<RS_Entity*>{source, sibling}, true);
    QList<RS_Entity*> selected{source, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &drawing);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(source->entityAt(0) == cached);
    CHECK(cached->getLayer(false) == foreignLayer);
    CHECK_FALSE(source->isUpdateEnabled());
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("UnreachableCache") == nullptr);
}

TEST_CASE("Disabled INSERT copy refuses cached dimensions without changing siblings",
          "[copy][insert][block-source][disabled-cache]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* block = new RS_Block(&drawing, RS_BlockData("DimensionCache", {0, 0}, false));
    drawing.addBlock(block);
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("DimensionCache", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    source->setUpdateEnabled(false);
    source->clear();
    RS_DimensionData data;
    data.definitionPoint = {2, 2};
    data.middleOfText = {1, 2};
    auto* dimension = new RS_DimAligned(source, data, RS_DimAlignedData({0, 0}, {2, 0}));
    LC_DimStyle style;
    style.dimensionLine()->setLineType("StaleDimensionDash");
    dimension->setDimStyleOverride(&style);
    source->addEntity(dimension);
    auto* sibling = new RS_Line(&drawing, {4, 0}, {5, 0});
    drawing.addEntity(sibling);
    drawing.select(QList<RS_Entity*>{source, sibling}, true);
    QList<RS_Entity*> selected{source, sibling};
    const auto copied = LC_CopyUtils::copy({1, 0}, selected, &drawing);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(source->entityAt(0) == dimension);
    REQUIRE(dimension->getDimStyleOverride());
    CHECK(dimension->getDimStyleOverride()->dimensionLine()->lineTypeName() == "StaleDimensionDash");
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("DimensionCache") == nullptr);
}

TEST_CASE("Disabled INSERT retains stale rendered dimension when copy refuses it",
          "[copy][insert][block-source][disabled-cache][dimension][characterization]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::SourceFonts sourceFonts;
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* block = new RS_Block(&drawing, RS_BlockData("RenderedDimCache", {0, 0}, false));
    drawing.addBlock(block);
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    auto* insert = new RS_Insert(&drawing,
        RS_InsertData("RenderedDimCache", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(insert);
    insert->setUpdateEnabled(false);
    insert->clear();

    RS_DimensionData data;
    data.definitionPoint = {10, 3};
    data.middleOfText = {5, 3};
    data.text = "<>";
    data.style = "Standard";
    auto* dimension = new RS_DimAligned(insert, data, RS_DimAlignedData({0, 0}, {10, 0}));
    LC_DimStyle style;
    style.dimensionLine()->setLineType("CachedOnlyDash");
    dimension->setDimStyleOverride(&style);
    insert->addEntity(dimension);
    dimension->update();

    RS_MText* text = nullptr;
    std::vector<RS_Entity*> children;
    std::vector<LC_DimArrow*> arrows;
    for (auto* child : *dimension) {
        REQUIRE(child);
        children.push_back(child);
        if (auto* candidate = dynamic_cast<RS_MText*>(child)) {
            REQUIRE(text == nullptr);
            text = candidate;
        }
        if (auto* arrow = dynamic_cast<LC_DimArrow*>(child)) arrows.push_back(arrow);
    }
    REQUIRE(text);
    REQUIRE(arrows.size() >= 2);
    CHECK(text->getParent() == dimension);
    const QString rendered = text->getText();
    CHECK(RS_MText::toPlainLine(rendered).contains("10"));
    REQUIRE(text->count() > 0);
    auto* line = dynamic_cast<RS_EntityContainer*>(text->entityAt(0));
    REQUIRE(line);
    CHECK(line->isOwner());
    CHECK(line->getParent() == text);
    REQUIRE(line->count() > 0);
    auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0));
    REQUIRE(glyph);
    // Text lines own these glyph nodes, while their parent remains the MText.
    CHECK(glyph->getParent() == text);
    REQUIRE(glyph->getData().blockSource);
    CHECK(glyph->getData().blockSource != drawing.getBlockList());
    auto* font = RS_FONTLIST->requestFont(text->getData().style);
    REQUIRE(font);
    auto glyphName = glyph->getName();
    auto* glyphFont = RS_FONTLIST->fontForLetter(*font, glyphName);
    REQUIRE(glyphFont);
    CHECK(glyph->getData().blockSource == glyphFont->getLetterList());
    REQUIRE(glyph->getBlockForInsert());
    const RS_Vector arrowPosition = arrows.front()->getPosition();
    const RS_Vector glyphMin = glyph->getMin(), glyphMax = glyph->getMax();

    // Change only the definition. The owned rendered children still show the
    // earlier ten-unit dimension, exposing the stale display independently.
    dimension->setExtensionPoint2({20, 0});
    REQUIRE(dimension->getMeasuredValue());
    CHECK(*dimension->getMeasuredValue() == Catch::Approx(20.));
    CHECK(text->getText() == rendered);
    CHECK(arrows.front()->getPosition() == arrowPosition);
    const auto oldBoundsMin = dimension->getMin(), oldBoundsMax = dimension->getMax();
    const auto oldBlockCount = drawing.countBlocks();
    const auto oldLayerCount = drawing.countLayers();
    auto* sibling = new RS_Line(&drawing, {40, 0}, {41, 0});
    drawing.addEntity(sibling);
    drawing.select(QList<RS_Entity*>{insert, sibling}, true);
    QList<RS_Entity*> selection{insert, sibling};
    const auto copied = LC_CopyUtils::copy({1, 0}, selection, &drawing);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK_FALSE(insert->isUpdateEnabled());
    REQUIRE(insert->count() == 1);
    CHECK(insert->entityAt(0) == dimension);
    REQUIRE(dimension->count() == children.size());
    for (std::size_t i = 0; i < children.size(); ++i)
        CHECK(dimension->entityAt(static_cast<int>(i)) == children[i]);
    CHECK(text->getText() == rendered);
    CHECK(line->entityAt(0) == glyph);
    CHECK(glyph->getData().blockSource == glyphFont->getLetterList());
    CHECK(glyph->getMin() == glyphMin); CHECK(glyph->getMax() == glyphMax);
    CHECK(arrows.front()->getPosition() == arrowPosition);
    CHECK(dimension->getExtensionPoint2() == RS_Vector(20, 0));
    CHECK(dimension->getMin() == oldBoundsMin); CHECK(dimension->getMax() == oldBoundsMax);
    REQUIRE(dimension->getDimStyleOverride());
    CHECK(dimension->getDimStyleOverride()->dimensionLine()->lineTypeName() == "CachedOnlyDash");
    CHECK(drawing.countBlocks() == oldBlockCount); CHECK(drawing.countLayers() == oldLayerCount);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    CHECK(clipboard->findBlock("RenderedDimCache") == nullptr);
    CHECK(clipboard->count() == 1);
    CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
}

TEST_CASE("Disabled INSERT refuses every built-in cached dimension subtype",
          "[copy][insert][block-source][disabled-cache][dimension][characterization]") {
    REQUIRE(lc::test::application());
    const std::vector<RS2::EntityType> expected{RS2::EntityDimAligned, RS2::EntityDimLinear,
        RS2::EntityDimAngular, RS2::EntityDimDiametric, RS2::EntityDimRadial,
        RS2::EntityDimOrdinate, RS2::EntityDimArc};
    for (std::size_t kind = 0; kind < expected.size(); ++kind) {
        CAPTURE(kind);
        RS_Graphic drawing; drawing.initForNewDocument();
        auto* block = new RS_Block(&drawing, RS_BlockData("SubtypeCache", {0,0}, false));
        drawing.addBlock(block);
        block->addEntity(new RS_Line(block, {0,0}, {2,0}));
        auto* source = new RS_Insert(&drawing,
            RS_InsertData("SubtypeCache", {0,0}, {1,1}, 0, 1, 1, {0,0}));
        drawing.addEntity(source); source->setUpdateEnabled(false); source->clear();
        RS_DimensionData data; data.definitionPoint = {0,3}; data.middleOfText = {2,3};
        data.text = "cached"; data.style = "Standard";
        RS_Dimension* dimension = nullptr;
        switch (kind) {
        case 0: dimension = new RS_DimAligned(source, data, {{0,0}, {4,0}}); break;
        case 1: dimension = new RS_DimLinear(source, data, {{0,0}, {4,0}, 0, 0}); break;
        case 2: dimension = new RS_DimAngular(source, data, {{1,0}, {0,0}, {0,0}, {1,-1}}); break;
        case 3: dimension = new RS_DimDiametric(source, data, {{4,0}, 0}); break;
        case 4: dimension = new RS_DimRadial(source, data, {{4,0}, 0}); break;
        case 5: dimension = new LC_DimOrdinate(source, data, {{4,0}, {4,3}, true}); break;
        case 6: dimension = new LC_DimArc(source, data, {4, 6, {0,0}, {0,1}, {1,0}}); break;
        }
        REQUIRE(dimension);
        CHECK(dimension->rtti() == expected[kind]);
        // Some constructors eagerly build their display; use the same known
        // retained child for each subtype in this refusal inventory.
        dimension->clear();
        auto* cachedLine = new RS_Line(dimension, {1,2}, {3,4});
        dimension->addEntity(cachedLine); source->addEntity(dimension);
        auto* sibling = new RS_Line(&drawing, {8,0}, {9,0}); drawing.addEntity(sibling);
        drawing.select(QList<RS_Entity*>{source, sibling}, true);
        QList<RS_Entity*> selected{source, sibling};
        const auto copied = LC_CopyUtils::copy({0,0}, selected, &drawing);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == sibling);
        REQUIRE(source->count() == 1); CHECK(source->entityAt(0) == dimension);
        REQUIRE(dimension->count() == 1); CHECK(dimension->entityAt(0) == cachedLine);
        CHECK(cachedLine->getStartpoint() == RS_Vector(1,2));
        CHECK(cachedLine->getEndpoint() == RS_Vector(3,4));
        CHECK(dimension->getGenericData().text == "cached");
        CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("SubtypeCache") == nullptr);
    }
}

TEST_CASE("INSERT copy retains disabled cached INSERTs in block definitions",
          "[copy][insert][block-source][disabled-cache]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* layer = new RS_Layer("NestedCacheLayer");
    drawing.addLayer(layer);
    auto* leaf = new RS_Block(&drawing, RS_BlockData("NestedLeaf", {0, 0}, false));
    drawing.addBlock(leaf);
    auto* line = new RS_Line(leaf, {0, 0}, {2, 0});
    line->setLayer(layer);
    leaf->addEntity(line);
    auto* outer = new RS_Block(&drawing, RS_BlockData("NestedOuter", {0, 0}, false));
    drawing.addBlock(outer);
    auto* nested = new RS_Insert(outer,
        RS_InsertData("NestedLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    REQUIRE(nested->count() == 1);
    nested->setUpdateEnabled(false);
    outer->addEntity(nested);
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("NestedOuter", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    auto* oldCache = nested->entityAt(0);
    auto* sibling = new RS_Line(&drawing, {4, 0}, {5, 0});
    drawing.addEntity(sibling);
    drawing.select(QList<RS_Entity*>{source, sibling}, true);
    QList<RS_Entity*> selected{source, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &drawing);
    REQUIRE(copied.size() == 2);
    CHECK(copied.contains(source));
    CHECK(copied.contains(sibling));
    CHECK(nested->entityAt(0) == oldCache);
    CHECK(oldCache->getLayer(false) == layer);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    auto* copiedOuter = clipboard->findBlock("NestedOuter");
    auto* copiedLeaf = clipboard->findBlock("NestedLeaf");
    REQUIRE(copiedOuter);
    REQUIRE(copiedLeaf);
    REQUIRE(copiedOuter->count() == 1);
    const auto* copiedNested = dynamic_cast<const RS_Insert*>(copiedOuter->entityAt(0));
    REQUIRE(copiedNested);
    CHECK_FALSE(copiedNested->isUpdateEnabled());
    CHECK(copiedNested->getBlockForInsert() == copiedLeaf);
    REQUIRE(copiedNested->count() == 1);
    const auto* cachedLine = dynamic_cast<const RS_Line*>(copiedNested->entityAt(0));
    REQUIRE(cachedLine);
    CHECK(cachedLine != oldCache);
    CHECK(cachedLine->getLayer(false) == clipboard->findLayer("NestedCacheLayer"));
    CHECK(cachedLine->getLayer(false) != layer);
    CHECK(cachedLine->getStartpoint().distanceTo({0, 0}) < 1e-9);
    CHECK(cachedLine->getEndpoint().distanceTo({2, 0}) < 1e-9);
}

TEST_CASE("Disabled INSERT copy refuses unverified derived primitives",
          "[copy][insert][block-source][disabled-cache]") {
    class CustomLine final : public RS_Line {
    public:
        CustomLine(RS_EntityContainer* parent, int& moves)
            : RS_Line(parent, {0, 0}, {2, 0}), m_moves(&moves) {}
        RS_Entity* clone() const override { return new CustomLine(*this); }
        void move(const RS_Vector& offset) override {
            ++*m_moves;
            RS_Line::move(offset);
        }
    private:
        int* m_moves;
    };
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* block = new RS_Block(&drawing, RS_BlockData("DerivedCache", {0, 0}, false));
    drawing.addBlock(block);
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("DerivedCache", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    source->setUpdateEnabled(false);
    source->clear();
    int moves = 0;
    auto* cached = new CustomLine(source, moves);
    source->addEntity(cached);
    auto* sibling = new RS_Line(&drawing, {4, 0}, {5, 0});
    drawing.addEntity(sibling);
    drawing.select(QList<RS_Entity*>{source, sibling}, true);
    QList<RS_Entity*> selected{source, sibling};
    const auto copied = LC_CopyUtils::copy({1, 0}, selected, &drawing);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(source->entityAt(0) == cached);
    CHECK(moves == 0);
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("DerivedCache") == nullptr);
}

TEST_CASE("INSERT copy accepts an empty disabled nested INSERT",
          "[copy][insert][block-source][disabled-cache]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic drawing;
    drawing.initForNewDocument();
    auto* leaf = new RS_Block(&drawing, RS_BlockData("EmptyNestedLeaf", {0, 0}, false));
    drawing.addBlock(leaf);
    leaf->addEntity(new RS_Line(leaf, {0, 0}, {2, 0}));
    auto* outer = new RS_Block(&drawing, RS_BlockData("EmptyNestedOuter", {0, 0}, false));
    drawing.addBlock(outer);
    auto* nested = new RS_Insert(outer,
        RS_InsertData("EmptyNestedLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    nested->setUpdateEnabled(false);
    nested->clear();
    outer->addEntity(nested);
    auto* source = new RS_Insert(&drawing,
        RS_InsertData("EmptyNestedOuter", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
    drawing.addEntity(source);
    drawing.select(QList<RS_Entity*>{source}, true);
    QList<RS_Entity*> selected{source};
    REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &drawing).size() == 1);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    const auto* copiedOuter = clipboard->findBlock("EmptyNestedOuter");
    REQUIRE(copiedOuter);
    const auto* copiedNested = dynamic_cast<const RS_Insert*>(copiedOuter->entityAt(0));
    REQUIRE(copiedNested);
    CHECK_FALSE(copiedNested->isUpdateEnabled());
    CHECK(copiedNested->count() == 0);
    CHECK(clipboard->findBlock("EmptyNestedLeaf") != nullptr);
}

namespace {

constexpr double kDegree = M_PI / 180.0;

RS_InsertData insertData(const RS_Vector& at, const RS_Vector& scale, const double angle, const double extrusionZ = 1.0) {
    RS_InsertData data(QStringLiteral("B"), at, scale, angle, 1, 1, RS_Vector{0, 0});
    data.extrusion = RS_Vector{0.0, 0.0, extrusionZ};
    return data;
}

LC_InsertTransform frameOf(const RS_InsertData& data) {
    LC_InsertTransform frame;
    REQUIRE(LC_InsertTransform::fromInsert(data, lcInsertTransformOrigin(), 0, 0, frame) == LC_InsertTransformStatus::Ok);
    return frame;
}

/// a small deterministic generator, so a failing case can be replayed
struct Lcg {
    std::uint64_t m_state = 0x2957;
    double next() {
        m_state = m_state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(m_state >> 11) / static_cast<double>(1ULL << 53);
    }
};

/// both frames map the block's points to the same places, to a relative \p tolerance
void checkSameFrame(const LC_InsertTransform& expected, const LC_InsertTransform& actual, const double tolerance = 1e-9) {
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{1, 0}, RS_Vector{0, 1}, RS_Vector{7, -3}}) {
        const RS_Vector e = expected.mapLeafPoint(p);
        const RS_Vector a = actual.mapLeafPoint(p);
        const double scale = std::max({1.0, std::abs(e.x), std::abs(e.y)});
        CHECK(std::abs(a.x - e.x) <= tolerance * scale);
        CHECK(std::abs(a.y - e.y) <= tolerance * scale);
    }
}

}

TEST_CASE("Composed rotations are never mistaken for a shear", "[insert-transform][2957]") {
    struct Scales {
        RS_Vector m_outer;
        RS_Vector m_inner;
    };
    // the last two are what a move used to leave in the outer scale: one ulp off 1 in one factor
    const double justBelowOne = std::nextafter(1.0, 0.0);
    const double justAboveOne = std::nextafter(1.0, 2.0);
    const Scales scales[] = {
        {{1, 1}, {1, 1}}, {{2, 2}, {0.5, 0.5}}, {{1.5, 1.5}, {3, 3}}, {{1, -1}, {1, 1}}, {{2, -2}, {1, -1}},
        {{justBelowOne, 1}, {1, 1}}, {{1, justAboveOne}, {1, 1}},
    };
    for (const Scales& s : scales) {
        int rejected = 0;
        int wrongAngle = 0;
        for (int outer = 0; outer < 360; ++outer) {
            for (int inner = 0; inner < 360; ++inner) {
                LC_InsertTransform composed;
                REQUIRE(LC_InsertTransform::compose(frameOf(insertData({3, 4}, s.m_outer, outer * kDegree)),
                                                    frameOf(insertData({-2, 5}, s.m_inner, inner * kDegree)), composed));
                LC_InsertTransformParts parts;
                if (composed.decompose(parts) != LC_InsertTransformDecompositionStatus::Ok) {
                    ++rejected;
                    continue;
                }
                // the angles add, but the inner block turns the other way under a mirrored outer one
                const double flip = s.m_outer.y < 0.0 ? -1.0 : 1.0;
                const double expected = outer * kDegree + flip * inner * kDegree;
                if (std::abs(std::remainder(parts.angle - expected, 2.0 * M_PI)) > 1e-9
                    && std::abs(std::remainder(parts.angle - expected - M_PI, 2.0 * M_PI)) > 1e-9) {
                    ++wrongAngle;
                }
            }
        }
        INFO("outer scale " << s.m_outer.x << "," << s.m_outer.y << " inner scale " << s.m_inner.x << "," << s.m_inner.y);
        CHECK(rejected == 0);
        CHECK(wrongAngle == 0);
    }
}

TEST_CASE("A single INSERT frame still refuses a real shear", "[insert-transform][2957]") {
    LC_InsertTransformParts parts;

    // oblique columns
    LC_InsertTransform oblique;
    oblique.a = 0.0;
    oblique.b = 2.0;
    oblique.c = 3.0;
    oblique.d = 1.0;
    CHECK(oblique.decompose(parts) == LC_InsertTransformDecompositionStatus::Shear);

    // a non-uniform outer scale over an inner block that is not turned a quarter (that is a
    // rotation by 90 degrees with the scale factors swapped, not a shear)
    for (const double innerDegrees : {1.0, 30.0, 45.0, 89.0, 137.0}) {
        LC_InsertTransform composed;
        REQUIRE(LC_InsertTransform::compose(frameOf(insertData({0, 0}, {2, 1}, 0.0)),
                                            frameOf(insertData({0, 0}, {1, 1}, innerDegrees * kDegree)), composed));
        INFO("inner " << innerDegrees << " degrees");
        CHECK(composed.decompose(parts) == LC_InsertTransformDecompositionStatus::Shear);
    }

    // a scale ratio a millionth from uniform, under a 45 degree block
    LC_InsertTransform nearly;
    REQUIRE(LC_InsertTransform::compose(frameOf(insertData({0, 0}, {1, 1 + 1e-6}, 0.0)),
                                        frameOf(insertData({0, 0}, {1, 1}, 45.0 * kDegree)), nearly));
    CHECK(nearly.decompose(parts) == LC_InsertTransformDecompositionStatus::Shear);

    // but not one that is rounding, in the scale itself
    LC_InsertTransform rounding;
    REQUIRE(LC_InsertTransform::compose(frameOf(insertData({0, 0}, {1, 1 + 1e-13}, 0.0)),
                                        frameOf(insertData({0, 0}, {1, 1}, 45.0 * kDegree)), rounding));
    CHECK(rounding.decompose(parts) == LC_InsertTransformDecompositionStatus::Ok);

    // the tolerance is a nanometre on a metre: half of it is accepted, twice it is not
    for (const auto& [ratio, expected] : {std::pair{1.0 + 5e-10, LC_InsertTransformDecompositionStatus::Ok},
                                          std::pair{1.0 + 2e-9, LC_InsertTransformDecompositionStatus::Shear}}) {
        LC_InsertTransform edge;
        REQUIRE(LC_InsertTransform::compose(frameOf(insertData({0, 0}, {1, ratio}, 0.0)),
                                            frameOf(insertData({0, 0}, {1, 1}, 45.0 * kDegree)), edge));
        INFO("scale ratio " << ratio);
        CHECK(edge.decompose(parts) == expected);
    }

    // and a degenerate one is still degenerate
    LC_InsertTransform flat;
    flat.a = 0.0;
    flat.b = 0.0;
    CHECK(flat.decompose(parts) == LC_InsertTransformDecompositionStatus::Degenerate);
}

TEST_CASE("A non-uniform scale over a quarter turn is a rotation, not a shear", "[insert-transform][2957]") {
    // outer diag(2, 1) over a block turned 90, 180 or 270 degrees keeps perpendicular columns; the
    // one-ulp tolerance was about 1e-31 there, and such a nested block expanded to nothing
    const RS_Vector outerScales[] = {{2, 1}, {1, 2}, {3, 0.5}, {-2, 1}};
    for (const RS_Vector& scale : outerScales) {
        for (const int innerDegrees : {90, 180, 270}) {
            for (const int outerDegrees : {0, 30, 90, 200}) {
                LC_InsertTransform composed;
                REQUIRE(LC_InsertTransform::compose(frameOf(insertData({0, 0}, scale, outerDegrees * kDegree)),
                                                    frameOf(insertData({0, 0}, {1, 1}, innerDegrees * kDegree)), composed));
                INFO("outer scale " << scale.x << "," << scale.y << " at " << outerDegrees << ", inner " << innerDegrees);
                LC_InsertTransformParts parts;
                REQUIRE(composed.decompose(parts) == LC_InsertTransformDecompositionStatus::Ok);
                // the parts rebuild the matrix
                const double c = std::cos(parts.angle);
                const double s = std::sin(parts.angle);
                const double scaleMagnitude = std::max(parts.scaleX, std::abs(parts.scaleY));
                CHECK(std::abs(composed.a - parts.scaleX * c) <= 1e-12 * scaleMagnitude);
                CHECK(std::abs(composed.b - parts.scaleX * s) <= 1e-12 * scaleMagnitude);
                CHECK(std::abs(composed.c + parts.scaleY * s) <= 1e-12 * scaleMagnitude);
                CHECK(std::abs(composed.d - parts.scaleY * c) <= 1e-12 * scaleMagnitude);
            }
        }
    }
}

TEST_CASE("Moving an insert leaves its angle, scale and spacing as they were", "[insert-transform][2957]") {
    const RS_Vector scales[] = {{1, 1}, {2, 3}, {-1, 1}, {1.5, -0.5}};
    for (const double extrusionZ : {1.0, -1.0}) {
        for (const RS_Vector& scale : scales) {
            for (int degrees = 0; degrees < 360; ++degrees) {
                RS_InsertData source = insertData({5, 5}, scale, degrees * kDegree, extrusionZ);
                source.cols = 3;
                source.rows = 2;
                source.spacing = RS_Vector{15, 8};
                Lcg random;
                RS_InsertData data = source;
                RS_Vector total{0, 0};
                bool ok = true;
                for (int i = 0; i < 100; ++i) {
                    const RS_Vector offset{(random.next() - 0.5) * 400.0, (random.next() - 0.5) * 400.0};
                    LC_InsertTransform edit;
                    REQUIRE(LC_InsertTransform::translation(offset, edit));
                    RS_InsertData moved;
                    ok = lcApplyInsertSourceEdit(data, edit, moved) == LC_InsertSourceEditStatus::Ok && ok;
                    data = moved;
                    total += offset;
                }
                INFO("extrusion " << extrusionZ << " scale " << scale.x << "," << scale.y << " angle " << degrees);
                REQUIRE(ok);
                // bit for bit: a move does not rebuild them
                CHECK(data.angle == source.angle);
                CHECK(data.scaleFactor.x == source.scaleFactor.x);
                CHECK(data.scaleFactor.y == source.scaleFactor.y);
                CHECK(data.spacing.x == source.spacing.x);
                CHECK(data.spacing.y == source.spacing.y);
                CHECK(data.cols == source.cols);
                CHECK(data.rows == source.rows);
                // and the frame is the source's, moved by the sum of the offsets
                LC_InsertTransform shift;
                REQUIRE(LC_InsertTransform::translation(total, shift));
                LC_InsertTransform expected;
                REQUIRE(LC_InsertTransform::compose(shift, frameOf(source), expected));
                checkSameFrame(expected, frameOf(data), 1e-10);
            }
        }
    }
}

TEST_CASE("A move puts an angle stored outside a full turn back into it, and leaves one inside", "[insert-transform][2957]") {
    // a DXF file keeps the angle as it was written; every other edit normalises it
    LC_InsertTransform edit;
    REQUIRE(LC_InsertTransform::translation(RS_Vector{3, 4}, edit));
    const double angles[] = {-90.0, 450.0, 720.0, -30.0, 360.0, 1e5};
    for (const double degrees : angles) {
        const RS_InsertData source = insertData({1, 2}, {1, 1}, degrees * kDegree);
        RS_InsertData result;
        REQUIRE(lcApplyInsertSourceEdit(source, edit, result) == LC_InsertSourceEditStatus::Ok);
        INFO("stored angle " << degrees << " degrees");
        CHECK(result.angle >= 0.0);
        CHECK(result.angle < 2.0 * M_PI);
        CHECK(std::abs(std::remainder(result.angle - source.angle, 2.0 * M_PI)) < 1e-9);
    }
    for (int degrees = 0; degrees < 360; ++degrees) {
        const RS_InsertData source = insertData({1, 2}, {1, 1}, degrees * kDegree);
        RS_InsertData result;
        REQUIRE(lcApplyInsertSourceEdit(source, edit, result) == LC_InsertSourceEditStatus::Ok);
        CHECK(result.angle == source.angle);
    }
}

TEST_CASE("An edit with an identity linear part changes nothing but the position", "[insert-transform][2957]") {
    // the paste applies scale 1 and rotation 0 about the origin before it moves the entity
    RS_InsertData source = insertData({5, 5}, {1.5, -0.5}, 204.0 * kDegree);
    source.cols = 2;
    source.spacing = RS_Vector{9, 4};
    LC_InsertTransform scaleOne;
    REQUIRE(LC_InsertTransform::scale(RS_Vector{0, 0}, RS_Vector{1, 1}, scaleOne));
    LC_InsertTransform rotateZero;
    REQUIRE(LC_InsertTransform::rotation(RS_Vector{0, 0}, 0.0, rotateZero));
    for (const LC_InsertTransform* edit : {&scaleOne, &rotateZero}) {
        RS_InsertData result;
        REQUIRE(lcApplyInsertSourceEdit(source, *edit, result) == LC_InsertSourceEditStatus::Ok);
        CHECK(result.insertionPoint.x == source.insertionPoint.x);
        CHECK(result.insertionPoint.y == source.insertionPoint.y);
        CHECK(result.angle == source.angle);
        CHECK(result.scaleFactor.x == source.scaleFactor.x);
        CHECK(result.scaleFactor.y == source.scaleFactor.y);
        CHECK(result.spacing.x == source.spacing.x);
        CHECK(result.spacing.y == source.spacing.y);
    }
}

TEST_CASE("An insert can be edited whatever its angle", "[insert-transform][2957]") {
    // move, rotate, mirror and scale of a single insert, at every whole degree: each is
    // representable, so none may be refused (a bare epsilon refused about 6% of them)
    for (const double extrusionZ : {1.0, -1.0}) {
        for (int degrees = 0; degrees < 360; ++degrees) {
            const RS_InsertData source = insertData({5, 5}, {1, 1}, degrees * kDegree, extrusionZ);
            const LC_InsertTransform sourceFrame = frameOf(source);
            struct Edit {
                const char* m_name;
                bool m_built;
                LC_InsertTransform m_edit;
            };
            Edit edits[5];
            edits[0] = {"move", false, {}};
            edits[0].m_built = LC_InsertTransform::translation(RS_Vector{13, -7}, edits[0].m_edit);
            edits[1] = {"rotate", false, {}};
            edits[1].m_built = LC_InsertTransform::rotation(RS_Vector{2, 3}, 30.0 * kDegree, edits[1].m_edit);
            edits[2] = {"mirror", false, {}};
            edits[2].m_built = LC_InsertTransform::reflection(RS_Vector{0, 0}, RS_Vector{std::cos(30.0 * kDegree), std::sin(30.0 * kDegree)}, edits[2].m_edit);
            edits[3] = {"scale", false, {}};
            edits[3].m_built = LC_InsertTransform::scale(RS_Vector{1, 1}, RS_Vector{2.5, 2.5}, edits[3].m_edit);
            edits[4] = {"scale 25.4", false, {}};
            edits[4].m_built = LC_InsertTransform::scale(RS_Vector{0, 0}, RS_Vector{25.4, 25.4}, edits[4].m_edit);
            for (const Edit& e : edits) {
                INFO(e.m_name << " at " << degrees << " degrees, extrusion " << extrusionZ);
                REQUIRE(e.m_built);
                RS_InsertData result;
                REQUIRE(lcApplyInsertSourceEdit(source, e.m_edit, result) == LC_InsertSourceEditStatus::Ok);
                LC_InsertTransform expected;
                REQUIRE(LC_InsertTransform::compose(e.m_edit, sourceFrame, expected));
                checkSameFrame(expected, frameOf(result), 1e-10);
            }
        }
    }
}

TEST_CASE("Hundreds of edits of one insert stay editable and exact", "[insert-transform][2957]") {
    for (int degrees = 0; degrees < 360; degrees += 7) {
        Lcg random;
        RS_InsertData data = insertData({5, 5}, {1, 1}, degrees * kDegree);
        LC_InsertTransform expected = frameOf(data);
        for (int i = 0; i < 300; ++i) {
            LC_InsertTransform edit;
            switch (static_cast<int>(random.next() * 4.0)) {
                case 0:
                    REQUIRE(LC_InsertTransform::translation(RS_Vector{(random.next() - 0.5) * 100.0, (random.next() - 0.5) * 100.0}, edit));
                    break;
                case 1:
                    REQUIRE(LC_InsertTransform::rotation(RS_Vector{random.next() * 10.0, random.next() * 10.0}, random.next() * 2.0 * M_PI, edit));
                    break;
                case 2: {
                    const double axis = random.next() * M_PI;
                    REQUIRE(LC_InsertTransform::reflection(RS_Vector{1, 2}, RS_Vector{1 + std::cos(axis), 2 + std::sin(axis)}, edit));
                    break;
                }
                default: {
                    const double factor = random.next() < 0.5 ? 1.25 : 0.8;
                    REQUIRE(LC_InsertTransform::scale(RS_Vector{random.next(), random.next()}, RS_Vector{factor, factor}, edit));
                    break;
                }
            }
            RS_InsertData next;
            INFO("start angle " << degrees << ", edit " << i);
            REQUIRE(lcApplyInsertSourceEdit(data, edit, next) == LC_InsertSourceEditStatus::Ok);
            data = next;
            LC_InsertTransform composed;
            REQUIRE(LC_InsertTransform::compose(edit, expected, composed));
            expected = composed;
        }
        INFO("start angle " << degrees);
        // the stored fields still describe the frame all the edits added up to, to well within
        // what a drawing can tell apart: 300 edits, each with a few ulps of rounding
        checkSameFrame(expected, frameOf(data), 1e-8);
    }
}

TEST_CASE("A source edit that would shear the insert is still refused", "[insert-transform][2957]") {
    // diag(2,3) after a 45 degree rotation has non-orthogonal columns
    const RS_InsertData source = insertData({10, 20}, {2, 3}, 45.0 * kDegree);
    LC_InsertTransform edit;
    REQUIRE(LC_InsertTransform::scale(RS_Vector{0, 0}, RS_Vector{2, 3}, edit));
    RS_InsertData result;
    CHECK(lcApplyInsertSourceEdit(source, edit, result) == LC_InsertSourceEditStatus::Unrepresentable);
}

TEST_CASE("Moving an insert of a nested block keeps its expansion across a grid of angles", "[insert-transform][insert][2957]") {
    // the case that showed the problem: an outer insert at 70 degrees over an inner one at 40
    // expanded to nothing after a move, because the move rebuilt the outer scale as
    // 0.99999999999999989 and the composed columns then looked sheared by 2e-16
    const bool qtReady = lc::test::application() != nullptr;
    REQUIRE(qtReady);
    int emptied = 0;
    int moved = 0;
    // every 3 degrees of the outer angle over every 7 of the inner one, and the pair of the
    // report, which is not on that grid
    std::vector<int> innerAngles{40};
    for (int inner = 0; inner < 360; inner += 7) {
        innerAngles.push_back(inner);
    }
    std::vector<int> outerAngles{70};
    for (int outer = 0; outer < 360; outer += 3) {
        outerAngles.push_back(outer);
    }
    for (const int inner : innerAngles) {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* leaf = new RS_Block(&graphic, RS_BlockData(QStringLiteral("L"), RS_Vector{0, 0}, false));
        leaf->addEntity(new RS_Line(leaf, RS_LineData(RS_Vector{0, 0}, RS_Vector{10, 0})));
        leaf->addEntity(new RS_Line(leaf, RS_LineData(RS_Vector{0, 0}, RS_Vector{0, 4})));
        graphic.addBlock(leaf);
        auto* outerBlock = new RS_Block(&graphic, RS_BlockData(QStringLiteral("Outer"), RS_Vector{0, 0}, false));
        outerBlock->addEntity(new RS_Insert(outerBlock, RS_InsertData(QStringLiteral("L"), RS_Vector{4, 2}, RS_Vector{1, 1},
                                                                      inner * kDegree, 1, 1, RS_Vector{0, 0})));
        graphic.addBlock(outerBlock);
        for (const int outer : outerAngles) {
            RS_Insert insert(&graphic, RS_InsertData(QStringLiteral("Outer"), RS_Vector{5, 5}, RS_Vector{1, 1}, outer * kDegree, 1, 1, RS_Vector{0, 0}));
            const std::size_t before = insert.count();
            insert.move(RS_Vector{13, -7});
            ++moved;
            if (before == 0 || insert.count() != before || !insert.lastSourceEditSucceeded()) {
                ++emptied;
            }
        }
    }
    CHECK(moved > 0);
    CHECK(emptied == 0);
}

namespace {

/// whether any entity below \p e is an ellipse
bool holdsEllipse(const RS_Entity* e) {
    if (e->rtti() == RS2::EntityEllipse) {
        return true;
    }
    if (e->isContainer()) {
        for (const RS_Entity* child : *static_cast<const RS_EntityContainer*>(e)) {
            if (child != nullptr && holdsEllipse(child)) {
                return true;
            }
        }
    }
    return false;
}

RS_Block* addRoundBlock(RS_Graphic& graphic, const char* name) {
    auto* block = new RS_Block(&graphic, RS_BlockData(QString::fromLatin1(name), RS_Vector{0, 0}, false));
    block->addEntity(new RS_Circle(block, RS_CircleData(RS_Vector{3, 2}, 1.5)));
    block->addEntity(new RS_Arc(block, RS_ArcData(RS_Vector{-2, 1}, 4.0, 0.3, 2.2, false)));
    graphic.addBlock(block);
    return block;
}

}

TEST_CASE("A uniformly scaled insert keeps its circles and arcs at every angle", "[insert-transform][insert][2957]") {
    // the scale factors are rebuilt from the matrix and come out a few ulps apart at 3 to 5% of
    // angles; a bare epsilon made every circle and arc of such an insert an ellipse
    const bool qtReady = lc::test::application() != nullptr;
    REQUIRE(qtReady);
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addRoundBlock(graphic, "R");
    for (const double factor : {1.0, 2.0, 25.4, 1000.0, 1e-3}) {
        int ellipses = 0;
        for (int degrees = 0; degrees < 360; ++degrees) {
            RS_Insert insert(&graphic, RS_InsertData(QStringLiteral("R"), RS_Vector{5, 5}, RS_Vector{factor, factor},
                                                     degrees * kDegree, 1, 1, RS_Vector{0, 0}));
            REQUIRE(insert.count() == 2);
            if (holdsEllipse(&insert)) {
                ++ellipses;
            }
        }
        INFO("scale " << factor);
        CHECK(ellipses == 0);
    }
}

TEST_CASE("Circles and arcs of nested uniformly scaled inserts stay circles and arcs", "[insert-transform][insert][2957]") {
    const bool qtReady = lc::test::application() != nullptr;
    REQUIRE(qtReady);
    int ellipses = 0;
    int cases = 0;
    for (int inner = 0; inner < 360; inner += 11) {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        addRoundBlock(graphic, "R");
        auto* outerBlock = new RS_Block(&graphic, RS_BlockData(QStringLiteral("Outer"), RS_Vector{0, 0}, false));
        outerBlock->addEntity(new RS_Insert(outerBlock, RS_InsertData(QStringLiteral("R"), RS_Vector{4, 2}, RS_Vector{0.5, 0.5},
                                                                      inner * kDegree, 1, 1, RS_Vector{0, 0})));
        graphic.addBlock(outerBlock);
        for (int outer = 0; outer < 360; outer += 13) {
            RS_Insert insert(&graphic, RS_InsertData(QStringLiteral("Outer"), RS_Vector{5, 5}, RS_Vector{2.5, 2.5},
                                                     outer * kDegree, 1, 1, RS_Vector{0, 0}));
            ++cases;
            if (insert.count() == 0 || holdsEllipse(&insert)) {
                ++ellipses;
            }
        }
    }
    CHECK(cases > 500);
    CHECK(ellipses == 0);
}

TEST_CASE("A non-uniformly scaled insert still turns its circles and arcs into ellipses", "[insert-transform][insert][2957]") {
    const bool qtReady = lc::test::application() != nullptr;
    REQUIRE(qtReady);
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addRoundBlock(graphic, "R");
    for (const RS_Vector& scale : {RS_Vector{2, 1}, RS_Vector{1, 1 + 1e-6}, RS_Vector{3, -1.5}}) {
        for (const int degrees : {0, 30, 45, 200}) {
            RS_Insert insert(&graphic, RS_InsertData(QStringLiteral("R"), RS_Vector{5, 5}, scale, degrees * kDegree, 1, 1, RS_Vector{0, 0}));
            INFO("scale " << scale.x << "," << scale.y << " at " << degrees << " degrees");
            CHECK(holdsEllipse(&insert));
        }
    }
}

TEST_CASE("INSERT source edits stage expansion before publishing",
          "[insert-transform][spline][scale-refusal]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    RS_SplineData data{1, false};
    data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
    data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
    data.fitTolerance = std::numeric_limits<double>::max();
    auto* source = new RS_Spline(block, data); block->addEntity(source); graphic.addBlock(block);
    auto* insert = new RS_Insert(&graphic, insertData({0, 0}, {1, 1}, 0)); graphic.addEntity(insert);
    REQUIRE(insert->count() == 2);
    auto* oldLine = insert->entityAt(0); auto* oldSpline = insert->entityAt(1);
    const auto before = insert->getData(); const auto low = insert->getMin(), high = insert->getMax();
    graphic.select(QList<RS_Entity*>{oldLine});
    struct Observer : LC_SelectedSetListener {
        RS_Insert* insert = nullptr; int calls = 0; bool throwOnCall = false;
        void selectionChanged() override {
            ++calls;
            CHECK(insert->lastSourceEditSucceeded());
            CHECK(insert->getData().scaleFactor.x == 2.0);
            REQUIRE(insert->count() == 2);
            CHECK(insert->entityAt(0)->getParent() == insert);
            CHECK(insert->getMax().x == 4.0);
            if (throwOnCall) throw std::bad_alloc();
        }
    } observer;
    observer.insert = insert; graphic.getSelection()->addListener(&observer);
    insert->scale({0, 0}, {2, 2});
    CHECK_FALSE(insert->lastSourceEditSucceeded());
    CHECK(insert->getData().scaleFactor == before.scaleFactor);
    CHECK(insert->entityAt(0) == oldLine); CHECK(insert->entityAt(1) == oldSpline);
    CHECK(insert->getMin() == low); CHECK(insert->getMax() == high);
    CHECK(observer.calls == 0); CHECK_FALSE(graphic.getSelection()->isEmpty());

    source->getData().fitTolerance = .125;
    SECTION("observer sees published source and expansion") {
        insert->scale({0, 0}, {2, 2});
        CHECK(insert->lastSourceEditSucceeded()); CHECK(observer.calls == 1);
        CHECK(graphic.getSelection()->isEmpty());
    }
    SECTION("observer exception remains postcommit") {
        observer.throwOnCall = true;
        CHECK_THROWS_AS(insert->scale({0, 0}, {2, 2}), std::bad_alloc);
        CHECK(insert->lastSourceEditSucceeded()); CHECK(observer.calls == 1);
        CHECK(insert->getData().scaleFactor.x == 2.0);
        CHECK(insert->getMax().x == 4.0); CHECK(graphic.getSelection()->isEmpty());
    }
    graphic.getSelection()->removeListener(&observer);
}

TEST_CASE("INSERT staged expansion retains update mode and missing block behavior",
          "[insert-transform][spline][scale-refusal]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_Insert missing(&graphic, insertData({0, 0}, {1, 1}, 0));
    REQUIRE(missing.count() == 0); missing.move({2, 3});
    CHECK(missing.lastSourceEditSucceeded()); CHECK(missing.getInsertionPoint() == RS_Vector{2, 3});
    CHECK(missing.count() == 0);
    auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
    block->addEntity(new RS_Line(block, {0, 0}, {1, 0})); graphic.addBlock(block);
    auto noUpdate = insertData({0, 0}, {1, 1}, 0); noUpdate.updateMode = RS2::NoUpdate;
    RS_Insert delayed(&graphic, noUpdate); REQUIRE(delayed.count() == 0);
    delayed.move({1, 0}); CHECK(delayed.lastSourceEditSucceeded()); CHECK(delayed.count() == 1);
    auto* child = delayed.entityAt(0); delayed.setUpdateEnabled(false);
    delayed.move({2, 0}); CHECK(delayed.lastSourceEditSucceeded());
    CHECK(delayed.getInsertionPoint() == RS_Vector{3, 0}); CHECK(delayed.entityAt(0) == child);
}

TEST_CASE("INSERT expansion refuses unrepresentable fit scale without partial children",
          "[insert-transform][spline][scale-refusal]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
    block->addEntity(new RS_Line(block, {0, 0}, {2, 0}));
    RS_SplineData data{1, false}; data.controlPoints = {{0, 0}, {2, 0}};
    data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
    data.fitPoints = {{0, 0}, {2, 0}}; data.fitTolerance = std::numeric_limits<double>::max();
    auto* source = new RS_Spline(block, data); block->addEntity(source); graphic.addBlock(block);
    const auto fingerprint = RS_Spline::geometryFingerprint(source->getData());
    RS_Insert rejected(&graphic, insertData({0, 0}, {2, 2}, 0));
    CHECK(rejected.count() == 0); CHECK_FALSE(rejected.hasValidBorders());
    CHECK(RS_Spline::geometryFingerprint(source->getData()) == fingerprint);
    rejected.update(); CHECK(rejected.count() == 0); CHECK_FALSE(rejected.hasValidBorders());
}

TEST_CASE("INSERT refuses borrowed hatch before cloning block leaves",
          "[insert-transform][spline][scale-refusal][hatch]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
    auto* hatch = new RS_Hatch(block, RS_HatchData{true, 1.0, 0.0, "SOLID"});
    auto* loop = new RS_EntityContainer(hatch);
    auto* line = new RS_Line(loop, {0, 0}, {2, 0}); loop->addEntity(line);
    loop->addEntity(new RS_Line(loop, {2, 0}, {2, 2}));
    loop->addEntity(new RS_Line(loop, {2, 2}, {0, 2}));
    loop->addEntity(new RS_Line(loop, {0, 2}, {0, 0}));
    hatch->addEntity(loop); hatch->update();
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    hatch->setOwner(false); block->addEntity(hatch); graphic.addBlock(block);
    const auto low = hatch->getMin(), high = hatch->getMax();
    RS_Insert rejected(&graphic, insertData({0, 0}, {1, 1}, 0));
    CHECK(rejected.count() == 0); CHECK(hatch->entityAt(0) == loop);
    CHECK(loop->entityAt(0) == line); CHECK(hatch->getMin() == low); CHECK(hatch->getMax() == high);
    hatch->clear(); delete loop;
}

TEST_CASE("INSERT staged edits publish bounds using visible refreshed children",
          "[insert-transform][spline][scale-refusal][bounds]") {
    REQUIRE(lc::test::application() != nullptr);
    for (const int mode : {0, 1, 2, 3}) {
        INFO("mode=" << mode);
        RS_Graphic graphic; graphic.initForNewDocument();
        auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
        if (mode != 3) {
            auto* nearLine = new RS_Line(block, {0, 0}, {1, 0});
            nearLine->setVisible(mode != 1); block->addEntity(nearLine);
            auto* farLine = new RS_Line(block, {100, 0}, {101, 0});
            farLine->setVisible(false); block->addEntity(farLine);
            if (mode == 2) nearLine->setEndpoint({std::numeric_limits<double>::infinity(), 0});
        }
        graphic.addBlock(block);
        RS_Insert insert(&graphic, insertData({0, 0}, {1, 1}, 0));
        const auto oldPosition = insert.getInsertionPoint();
        const auto oldCount = insert.count();
        const auto oldMin = insert.getMin(), oldMax = insert.getMax();
        const bool hadValidBorders = insert.hasValidBorders();
        insert.move({3, 0});
        if (mode == 2) {
            // Nonfinite line data is now rejected before expansion. Refusal
            // must preserve the prior INSERT rather than publish bad bounds.
            CHECK_FALSE(insert.lastSourceEditSucceeded());
            CHECK(insert.getInsertionPoint() == oldPosition);
            CHECK(insert.count() == oldCount);
            CHECK(insert.hasValidBorders() == hadValidBorders);
            CHECK(insert.getMin().valid == oldMin.valid);
            CHECK(insert.getMin().x == oldMin.x); CHECK(insert.getMin().y == oldMin.y);
            CHECK(insert.getMin().z == oldMin.z);
            CHECK(insert.getMax().valid == oldMax.valid);
            CHECK(insert.getMax().x == oldMax.x); CHECK(insert.getMax().y == oldMax.y);
            CHECK(insert.getMax().z == oldMax.z);
            auto* unchanged = dynamic_cast<RS_Line*>(block->entityAt(0)); REQUIRE(unchanged);
            CHECK(unchanged->getStartpoint() == RS_Vector{0, 0});
            CHECK(unchanged->getEndpoint().x == std::numeric_limits<double>::infinity());
            CHECK(unchanged->getEndpoint().y == 0.0);
            CHECK(unchanged->getEndpoint().z == 0.0);
            continue;
        }
        REQUIRE(insert.lastSourceEditSucceeded());
        // A fresh reference exercises ordinary update/calculateBorders and is
        // independent of the staged publication path being checked.
        RS_Insert expected(&graphic, insertData({3, 0}, {1, 1}, 0));
        CHECK(insert.count() == expected.count());
        CHECK(insert.hasValidBorders() == expected.hasValidBorders());
        CHECK(insert.getMin().valid == expected.getMin().valid);
        CHECK(insert.getMax().valid == expected.getMax().valid);
        if (expected.hasValidBorders()) {
            CHECK(insert.getMin() == expected.getMin());
            CHECK(insert.getMax() == expected.getMax());
        }
        if (mode == 0) {
            CHECK(insert.getMin() == RS_Vector{3, 0});
            CHECK(insert.getMax() == RS_Vector{4, 0});
        }
        if (mode == 1 || mode == 3) CHECK_FALSE(insert.hasValidBorders());
    }
}

TEST_CASE("INSERT source edits retain nested glyph block expansion",
          "[insert-transform][spline][scale-refusal][glyph]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    auto* block = new RS_Block(&graphic, RS_BlockData(QStringLiteral("B"), {0, 0}, false));
    auto* glyph = new RS_Block(block, RS_BlockData(QStringLiteral("glyph"), {0, 0}, false));
    glyph->addEntity(new RS_Line(glyph, {1, 2}, {3, 4}));
    block->addEntity(glyph); graphic.addBlock(block);
    RS_Insert insert(&graphic, insertData({0, 0}, {1, 1}, 0));
    REQUIRE(insert.count() == 1);
    auto* oldGlyph = dynamic_cast<RS_Block*>(insert.entityAt(0)); REQUIRE(oldGlyph);
    REQUIRE(oldGlyph->count() == 1);
    insert.move({5, 7});
    REQUIRE(insert.lastSourceEditSucceeded()); REQUIRE(insert.count() == 1);
    const auto* result = dynamic_cast<const RS_Block*>(insert.entityAt(0)); REQUIRE(result);
    REQUIRE(result->count() == 1);
    CHECK(result->entityAt(0)->getStartpoint() == RS_Vector{6, 9});
    CHECK(result->entityAt(0)->getEndpoint() == RS_Vector{8, 11});
    CHECK(result->getParent() == &insert);
}

TEST_CASE("Clipboard spline moves refuse overflow while accepting an independent sibling",
          "[copy][paste][spline][move-refusal]") {
    REQUIRE(lc::test::application());
    RS_Graphic source; source.initForNewDocument();
    RS_SplineData data{1, false};
    data.controlPoints = {{1e308, 0}, {1e308 + 1e293, 1}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = data.controlPoints; data.fitTolerance = .25;
    auto* spline = new RS_Spline(&source, data); source.addEntity(spline);
    const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
    SECTION("copy reference translation") {
        auto* sibling = new RS_Line(&source, {-1e308, 0}, {-1e308 + 1e293, 1});
        source.addEntity(sibling); source.select(QList<RS_Entity*>{spline, sibling}, true);
        QList<RS_Entity*> selection{spline, sibling};
        const auto copied = LC_CopyUtils::copy({-1e308,0}, selection, &source);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == sibling);
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        REQUIRE(clipboard->count() == 1);
        CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
    }
    SECTION("paste insertion translation") {
        auto* sibling = new RS_Line(&source, {0,0}, {1,1});
        source.addEntity(sibling); source.select(QList<RS_Entity*>{spline, sibling}, true);
        QList<RS_Entity*> selection{spline, sibling};
        REQUIRE(LC_CopyUtils::copy({0,0}, selection, &source).size() == 2);
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        REQUIRE(clipboard->count() == 2);
        RS_Graphic destination; destination.initForNewDocument();
        lc::test::TestGraphicView view;
        destination.undoableModify(view.getViewPort(), [&](LC_DocumentModificationBatch& ctx) {
            LC_CopyUtils::paste(LC_CopyUtils::RS_PasteData{{1e308,0}}, &destination, ctx);
            ctx.dontSetActiveLayerAndPen();
            return true;
        });
        REQUIRE(destination.count() == 1);
        CHECK(destination.entityAt(0)->rtti() == RS2::EntityLine);
        CHECK(clipboard->count() == 2);
    }
    CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
    CHECK(spline->hasCurrentFitDefinition());
}

TEST_CASE("A shear is split into two rotations and scale factors for the expansion",
          "[insert-transform]") {
    for (const RS_Vector& scale : {RS_Vector{2, 1}, RS_Vector{0.01, 30}, RS_Vector{-2, 3},
                                   RS_Vector{4, -1}, RS_Vector{-1, -5}}) {
        for (const double outerDegrees : {0.0, 40.0, 210.0}) {
            for (const double innerDegrees : {1.0, 30.0, 45.0, 137.0, 300.0}) {
                INFO("scale " << scale.x << "," << scale.y << " outer " << outerDegrees
                              << " inner " << innerDegrees);
                LC_InsertTransform composed;
                REQUIRE(LC_InsertTransform::compose(
                    frameOf(insertData({0, 0}, scale, outerDegrees * kDegree)),
                    frameOf(insertData({0, 0}, {1, 1}, innerDegrees * kDegree)), composed));

                LC_InsertTransformParts parts;
                REQUIRE(composed.decompose(parts) == LC_InsertTransformDecompositionStatus::Shear);
                REQUIRE(composed.decomposeForExpansion(parts)
                        == LC_InsertTransformDecompositionStatus::Ok);
                CHECK(parts.reversesOrientation == (scale.x * scale.y < 0.0));
                for (const RS_Vector& point : {RS_Vector{1, 0}, RS_Vector{0, 1}, RS_Vector{-3, 7}}) {
                    RS_Vector stepped = point;
                    stepped.rotate(parts.preAngle);
                    stepped = RS_Vector{stepped.x * parts.scaleX, stepped.y * parts.scaleY};
                    stepped.rotate(parts.angle);
                    CHECK(stepped.distanceTo(composed.mapVector(point)) < 1e-9);
                }
            }
        }
    }

    // A block flattened to a line is still refused, including when dividing
    // each term by the largest singular value would leave a rounding residue.
    LC_InsertTransform flat;
    flat.a = 1.0;
    flat.b = 2.0;
    flat.c = 2.0;
    flat.d = 4.0;
    LC_InsertTransformParts parts;
    CHECK(flat.decomposeForExpansion(parts) == LC_InsertTransformDecompositionStatus::Degenerate);
    const LC_InsertTransform repeatedColumn{1.0, 7.0, 1.0, 7.0};
    CHECK(repeatedColumn.decomposeForExpansion(parts)
          == LC_InsertTransformDecompositionStatus::Degenerate);

    // The determinant can overflow even though both scales are finite.
    const LC_InsertTransform large{1.2e154, 0.0, 6e153, -1.8e154};
    REQUIRE(large.decomposeForExpansion(parts) == LC_InsertTransformDecompositionStatus::Ok);
    CHECK(parts.reversesOrientation);
    CHECK((parts.scaleX / 1e154) * (parts.scaleY / 1e154) == Catch::Approx(-2.16));
}

TEST_CASE("A sheared INSERT expands circular hatch boundaries as ellipses",
          "[insert-transform][hatch]") {
    REQUIRE(lc::test::application());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* inner = new RS_Block(&graphic, RS_BlockData("Inner", {0, 0}, false));
    graphic.addBlock(inner);
    auto* hatch = new RS_Hatch(inner, RS_HatchData{true, 1.0, 0.0, "SOLID"});
    auto* loop = new RS_EntityContainer(hatch);
    auto* circle = new RS_Circle(loop, RS_CircleData({0, 0}, 1.0));
    loop->addEntity(circle);
    hatch->addEntity(loop);
    hatch->update();
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    inner->addEntity(hatch);
    auto* outer = new RS_Block(&graphic, RS_BlockData("Outer", {0, 0}, false));
    graphic.addBlock(outer);
    outer->addEntity(new RS_Insert(outer, RS_InsertData("Inner", {0, 0}, {1, 1}, 0.6, 1, 1, {0, 0})));

    RS_Insert insert(&graphic, RS_InsertData("Outer", {5, 3}, {2, -1}, 0, 1, 1, {0, 0}));
    REQUIRE(insert.count() == 1);
    const auto* result = dynamic_cast<const RS_Hatch*>(insert.entityAt(0));
    REQUIRE(result);
    REQUIRE(result->getUpdateError() == RS_Hatch::HATCH_OK);
    const auto* boundary = dynamic_cast<const RS_EntityContainer*>(result->entityAt(0));
    REQUIRE(boundary);
    REQUIRE(boundary->count() == 1);
    const auto* ellipse = dynamic_cast<const RS_Ellipse*>(boundary->entityAt(0));
    REQUIRE(ellipse);
    CHECK(ellipse->getParent() == boundary);
    CHECK(ellipse->getCenter().distanceTo({5, 3}) < 1e-9);
    CHECK(ellipse->getDistanceToPoint({7, 3}) < 1e-9);
    CHECK(ellipse->getDistanceToPoint({5, 4}) < 1e-9);
    REQUIRE(loop->entityAt(0) == circle);
    CHECK(circle->getRadius() == 1.0);
    CHECK(circle->getCenter() == RS_Vector{0, 0});
}
