/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// INSERT copy staging, block graphs and disabled caches through copy and paste.

#include "lc_copy_insert_transform_fixture.h"

TEST_CASE("INSERT copy refresh is staged without changing the source",
          "[copy][paste][insert][staging][staged-refresh]") {
    for (const bool disabled : {false, true}) {
        INFO("disabled=" << disabled);
        Drawing source;
        auto* block = source.addBlock("Refresh", [](RS_Block& value) {
            value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
        });
        auto* insert = source.addInsert("Refresh", {5, 4}, 0);
        REQUIRE(insert->count() == 1);
        auto* oldChild = insert->entityAt(0);
        const auto low = insert->getMin(), high = insert->getMax();
        block->addEntity(new RS_Line(block, {0, 1}, {2, 1}));
        if (disabled) insert->setUpdateEnabled(false);
        source.m_graphic.select(QList<RS_Entity*>{insert}, true);
        QList<RS_Entity*> selection{insert};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == insert);
        CHECK(insert->count() == 1); CHECK(insert->entityAt(0) == oldChild);
        CHECK(insert->getMin() == low); CHECK(insert->getMax() == high);
        CHECK(insert->getFlag(RS2::FlagSelected));
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        REQUIRE(clipboard->count() == 1);
        const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0)); REQUIRE(result);
        CHECK(result->count() == (disabled ? 1 : 2));
        CHECK(clipboard->getMin() == result->getMin());
        CHECK(clipboard->getMax() == result->getMax());
    }
}

TEST_CASE("INSERT copy rejects an unsafe block without changing cached source",
          "[copy][paste][insert][staging][staged-refresh]") {
    for (const bool borrowedHatch : {false, true}) {
        INFO("borrowed hatch=" << borrowedHatch);
        Drawing source;
        auto* block = source.addBlock("Unsafe", [](RS_Block& value) {
            value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
        });
        auto* insert = source.addInsert("Unsafe", {5, 4}, 0, {2, 2});
        REQUIRE(insert->count() == 1);
        auto* child = insert->entityAt(0);
        const auto low = insert->getMin(), high = insert->getMax();
        RS_Hatch* hatch = nullptr;
        std::unique_ptr<RS_EntityContainer> borrowedLoop;
        if (borrowedHatch) {
            hatch = new RS_Hatch(block, RS_HatchData{true, 1, 0, "SOLID"});
            hatch->setOwner(false);
            borrowedLoop = std::make_unique<RS_EntityContainer>(hatch);
            borrowedLoop->addEntity(new RS_Line(borrowedLoop.get(), {0, 0}, {1, 0}));
            hatch->addEntity(borrowedLoop.get());
            block->addEntity(hatch);
        } else {
            RS_SplineData data{1, false};
            data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
            data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
            data.fitTolerance = std::numeric_limits<double>::max();
            block->addEntity(new RS_Spline(block, data));
        }
        auto* sibling = new RS_Line(&source.m_graphic, {9, 1}, {10, 1});
        source.m_graphic.addEntity(sibling);
        source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
        QList<RS_Entity*> selection{insert, sibling};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == sibling);
        CHECK(insert->count() == 1); CHECK(insert->entityAt(0) == child);
        CHECK(insert->getMin() == low); CHECK(insert->getMax() == high);
        CHECK(insert->getFlag(RS2::FlagSelected)); CHECK_FALSE(insert->isDeleted());
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        CHECK(clipboard->findBlock("Unsafe") == nullptr);
        REQUIRE(clipboard->count() == 1); CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
        if (hatch) { CHECK(hatch->entityAt(0) == borrowedLoop.get()); hatch->clear(); }
    }
}

TEST_CASE("INSERT copy handles repeated nested block references and deferred expansion",
          "[copy][insert][staging]") {
    Drawing source;
    source.addBlock("Leaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    source.addBlock("Parent", [](RS_Block& block) {
        for (int i = 0; i < 2; ++i) {
            auto* nested = new RS_Insert(&block, RS_InsertData("Leaf", {double(i), 0}, {1, 1}, 0, 1, 1, {0, 0}));
            block.addEntity(nested);
        }
    });
    auto* insert = new RS_Insert(&source.m_graphic,
        RS_InsertData("Parent", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, nullptr, RS2::NoUpdate));
    source.m_graphic.addEntity(insert);
    REQUIRE(insert->count() == 0);
    source.m_graphic.select(QList<RS_Entity*>{insert}, true);
    QList<RS_Entity*> selection{insert};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(insert->count() == 0);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 1);
    const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
    REQUIRE(result);
    CHECK(result->count() == 2);
    CHECK(clipboard->findBlock("Parent") != nullptr);
    CHECK(clipboard->findBlock("Leaf") != nullptr);
}

TEST_CASE("INSERT copy rejects a borrowed deleted nested hatch without affecting siblings",
          "[copy][insert][staging]") {
    Drawing source;
    auto* block = source.addBlock("Parent", [](RS_Block& value) {
        value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
    });
    auto* insert = source.addInsert("Parent", {0, 0}, 0);
    auto* original = insert->entityAt(0);
    auto* group = new RS_EntityContainer(block);
    auto* hatch = new RS_Hatch(group, RS_HatchData{true, 1, 0, "SOLID"});
    hatch->setOwner(false);
    auto loop = std::make_unique<RS_EntityContainer>(hatch);
    loop->addEntity(new RS_Line(loop.get(), {0, 0}, {1, 0}));
    hatch->addEntity(loop.get());
    hatch->setFlag(RS2::FlagDeleted);
    group->addEntity(hatch);
    block->addEntity(group);
    auto* sibling = new RS_Line(&source.m_graphic, {5, 0}, {6, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
    QList<RS_Entity*> selection{insert, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(insert->entityAt(0) == original);
    CHECK(hatch->entityAt(0) == loop.get());
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("Parent") == nullptr);
    hatch->clear();
}

TEST_CASE("INSERT copy preflights a colliding spline before importing its layer",
          "[copy][insert][staging]") {
    Drawing firstSource;
    firstSource.addBlock("Collision", [](RS_Block& block) {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = std::numeric_limits<double>::max();
        block.addEntity(new RS_Spline(&block, data));
    });
    auto* accepted = firstSource.addInsert("Collision", {0, 0}, 0);
    Drawing secondSource;
    secondSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    auto* refused = secondSource.addInsert("Collision", {4, 0}, 0, {2, 2});
    auto* oldChild = refused->entityAt(0);
    auto* uniqueLayer = new RS_Layer("OnlySecond");
    secondSource.m_graphic.addLayer(uniqueLayer);
    refused->setLayer(uniqueLayer);
    auto* later = new RS_Line(&secondSource.m_graphic, {9, 0}, {10, 0});
    later->setLayer(uniqueLayer);
    secondSource.m_graphic.addEntity(later);
    firstSource.m_graphic.select(QList<RS_Entity*>{accepted}, true);
    secondSource.m_graphic.select(QList<RS_Entity*>{refused, later}, true);
    QList<RS_Entity*> refusedSelection{accepted, refused};
    const auto firstCopy = LC_CopyUtils::copy({0, 0}, refusedSelection, &firstSource.m_graphic);
    REQUIRE(firstCopy.size() == 1);
    CHECK(firstCopy.front() == accepted);
    auto* firstClipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(firstClipboard);
    CHECK(firstClipboard->count() == 1);
    CHECK(firstClipboard->findLayer("OnlySecond") == nullptr);

    QList<RS_Entity*> selection{accepted, refused, later};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &firstSource.m_graphic);
    REQUIRE(copied.size() == 2);
    CHECK(copied.contains(accepted));
    CHECK_FALSE(copied.contains(refused));
    CHECK(copied.contains(later));
    CHECK(refused->entityAt(0) == oldChild);
    CHECK_FALSE(refused->isDeleted());
    CHECK_FALSE(later->isDeleted());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 2);
    CHECK(clipboard->findBlock("Collision") != nullptr);
    // The independent accepted sibling imports its own layer afterward.
    CHECK(clipboard->findLayer("OnlySecond") != nullptr);
    const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
    REQUIRE(result);
    CHECK(result->count() == 1);
    CHECK(result->entityAt(0)->rtti() == RS2::EntitySpline);
}

TEST_CASE("INSERT copy rejects a borrowed non-hatch block container",
          "[copy][insert][staging]") {
    Drawing source;
    auto* block = source.addBlock("Borrowed", [](RS_Block& value) {
        value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
    });
    auto* insert = source.addInsert("Borrowed", {0, 0}, 0);
    auto* original = insert->entityAt(0);
    auto* group = new RS_EntityContainer(block);
    group->setOwner(false);
    auto borrowedLine = std::make_unique<RS_Line>(group, RS_Vector{0, 1}, RS_Vector{1, 1});
    group->addEntity(borrowedLine.get());
    block->addEntity(group);
    auto* sibling = new RS_Line(&source.m_graphic, {5, 0}, {6, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
    QList<RS_Entity*> selection{insert, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(insert->entityAt(0) == original);
    CHECK(group->entityAt(0) == borrowedLine.get());
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("Borrowed") == nullptr);
    group->clear();
}

TEST_CASE("INSERT copy uses the first clipboard definition for a name collision",
          "[copy][insert][staging]") {
    Drawing firstSource;
    firstSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    auto* first = firstSource.addInsert("Collision", {0, 0}, 0);
    Drawing secondSource;
    secondSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {5, 0}));
    });
    auto* second = secondSource.addInsert("Collision", {10, 0}, 0);
    firstSource.m_graphic.select(QList<RS_Entity*>{first}, true);
    secondSource.m_graphic.select(QList<RS_Entity*>{second}, true);
    QList<RS_Entity*> selection{first, second};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &firstSource.m_graphic);
    REQUIRE(copied.size() == 2);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 2);
    auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(1));
    REQUIRE(result);
    const auto segments = linesOf(result);
    REQUIRE(segments.size() == 1);
    CHECK(near(segments.front().first.x, 10));
    CHECK(near(segments.front().second.x, 12));
}

TEST_CASE("INSERT copy accepts a wide shallow block graph",
          "[copy][insert][staging]") {
    Drawing source;
    constexpr int width = 257;
    for (int i = 0; i < width; ++i) {
        source.addBlock(QString("Leaf%1").arg(i), [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
    }
    source.addBlock("Wide", [](RS_Block& block) {
        for (int i = 0; i < width; ++i) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData(QString("Leaf%1").arg(i), {0, 0}, {1, 1}, 0, 1, 1, {0, 0})));
        }
    });
    auto* insert = new RS_Insert(&source.m_graphic,
        RS_InsertData("Wide", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, nullptr, RS2::NoUpdate));
    source.m_graphic.addEntity(insert);
    insert->setUpdateEnabled(false);
    source.m_graphic.select(QList<RS_Entity*>{insert}, true);
    QList<RS_Entity*> selection{insert};
    CHECK(LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic).size() == 1);
    CHECK(RS_Clipboard::instance()->getGraphic()->countBlocks() == width + 1);
    CHECK(insert->count() == 0);
}

TEST_CASE("INSERT copy preflight permits later valid definitions and siblings",
          "[copy][insert][staging]") {
    Drawing first;
    first.addBlock("Shared", [](RS_Block& block) {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = std::numeric_limits<double>::max();
        block.addEntity(new RS_Spline(&block, data));
    });
    auto* accepted = first.addInsert("Shared", {0, 0}, 0);
    Drawing second;
    second.addBlock("Shared", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    second.addBlock("Rejected", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("Shared", {0, 0}, {1, 1}, 0, 1, 1, {0, 0})));
    });
    auto* refused = second.addInsert("Rejected", {0, 0}, 0, {2, 2});
    Drawing third;
    third.addBlock("Rejected", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {9, 0}));
    });
    auto* later = third.addInsert("Rejected", {0, 0}, 0);
    auto* independent = new RS_Line(&third.m_graphic, {10, 0}, {11, 0});
    third.m_graphic.addEntity(independent);
    first.m_graphic.select(QList<RS_Entity*>{accepted}, true);
    second.m_graphic.select(QList<RS_Entity*>{refused}, true);
    third.m_graphic.select(QList<RS_Entity*>{later, independent}, true);
    QList<RS_Entity*> refusedSelection{accepted, refused};
    const auto firstCopy = LC_CopyUtils::copy({0, 0}, refusedSelection, &first.m_graphic);
    REQUIRE(firstCopy.size() == 1);
    CHECK(firstCopy.front() == accepted);
    auto* firstClipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(firstClipboard);
    CHECK(firstClipboard->count() == 1);
    CHECK(firstClipboard->findBlock("Rejected") == nullptr);

    QList<RS_Entity*> selection{accepted, refused, later, independent};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &first.m_graphic);
    REQUIRE(copied.size() == 3);
    CHECK(copied.contains(accepted)); CHECK_FALSE(copied.contains(refused));
    CHECK(copied.contains(later)); CHECK(copied.contains(independent));
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 3);
    auto* copiedBlock = clipboard->findBlock("Rejected");
    REQUIRE(copiedBlock);
    REQUIRE(copiedBlock->count() == 1);
    const auto* copiedLine = dynamic_cast<const RS_Line*>(copiedBlock->entityAt(0));
    REQUIRE(copiedLine);
    CHECK(copiedLine->getEndpoint() == RS_Vector(9, 0));
    CHECK_FALSE(refused->isDeleted());
    CHECK_FALSE(later->isDeleted());
    CHECK_FALSE(independent->isDeleted());
}

TEST_CASE("INSERT copy transfers definitions nested inside owned blocks",
          "[copy][insert][staging][nested-owned-block]") {
    std::vector<Segment> expected;
    {
        Drawing source;
        source.addBlock("GroupLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 1}));
        });
        source.addBlock("GroupParent", [](RS_Block& block) {
            auto* group = new RS_Block(&block, RS_BlockData("EmbeddedBlock", {0, 0}, false));
            auto* nested = new RS_Insert(group,
                RS_InsertData("GroupLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            group->addEntity(nested);
            block.addEntity(group);
        });
        auto* insert = source.addInsert("GroupParent", {7, 9}, 0);
        expected = linesOf(insert);
        REQUIRE(expected.size() == 1);
        source.m_graphic.select(QList<RS_Entity*>{insert}, true);
        QList<RS_Entity*> selection{insert};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        REQUIRE(clipboard->findBlock("GroupLeaf") != nullptr);
        REQUIRE(clipboard->count() == 1);
        checkTranslated(expected, linesOf(clipboard->entityAt(0)), {0, 0});
    }
    // The clipboard and destination definitions must outlive the source drawing.
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    clipboard->updateInserts();
    REQUIRE(clipboard->count() == 1);
    checkTranslated(expected, linesOf(clipboard->entityAt(0)), {0, 0});
    Drawing destination;
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    checkTranslated(expected, linesOf(pasted.front()), {0, 0});
}

TEST_CASE("Copying INSERTs with explicit block sources preserves pen inheritance",
          "[copy][insert][block-source][pen-inheritance]") {
    for (const RS_Pen sourcePen : {
            RS_Pen(RS2::FlagByLayer, RS2::WidthByLayer, RS2::LineByLayer),
            RS_Pen(RS2::FlagByBlock, RS2::WidthByBlock, RS2::LineByBlock)}) {
        RS_Pen expected;
        {
            Drawing library;
            auto* block = library.addBlock("PenSource", [](RS_Block& value) {
                auto* line = new RS_Line(&value, {0, 0}, {2, 0});
                line->setPen(RS_Pen(RS2::FlagByBlock, RS2::WidthByBlock, RS2::LineByBlock));
                value.addEntity(line);
            });
            REQUIRE(block);
            Drawing source;
            auto* insert = new RS_Insert(&source.m_graphic,
                RS_InsertData("PenSource", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}, library.m_graphic.getBlockList()));
            insert->setPen(sourcePen);
            source.m_graphic.addEntity(insert);
            insert->update();
            REQUIRE(insert->count() == 1);
            expected = insert->entityAt(0)->getPen(false);
            source.copy({insert});
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            REQUIRE(clipboard);
            REQUIRE(clipboard->count() == 1);
            const auto* copied = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copied);
            REQUIRE(copied->count() == 1);
            const auto actual = copied->entityAt(0)->getPen(false);
            CHECK(actual.getColor().getFlags() == expected.getColor().getFlags());
            CHECK(actual.getWidth() == expected.getWidth());
            CHECK(actual.getLineType() == expected.getLineType());
        }
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copied = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copied);
        REQUIRE(copied->tryRefresh());
        REQUIRE(copied->count() == 1);
        const auto actual = copied->entityAt(0)->getPen(false);
        CHECK(actual.getColor().getFlags() == expected.getColor().getFlags());
        CHECK(actual.getWidth() == expected.getWidth());
        CHECK(actual.getLineType() == expected.getLineType());
        Drawing destination;
        destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE(pasted.size() == 1);
        const auto* pastedInsert = static_cast<const RS_Insert*>(pasted.front());
        REQUIRE(pastedInsert->count() == 1);
        const auto pastedPen = pastedInsert->entityAt(0)->getPen(false);
        CHECK(pastedPen.getColor().getFlags() == expected.getColor().getFlags());
        CHECK(pastedPen.getWidth() == expected.getWidth());
        CHECK(pastedPen.getLineType() == expected.getLineType());
    }
}

TEST_CASE("Paste preflights dependencies before publishing destination blocks",
          "[copy][paste][insert][staging][second-paste]") {
    Drawing source;
    source.addBlock("PasteLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 1}));
    });
    source.addBlock("PasteParent", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("PasteLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0})));
    });
    auto* sourceInsert = source.addInsert("PasteParent", {7, 9}, 0);
    const auto expected = linesOf(sourceInsert);
    REQUIRE(expected.size() == 1);
    source.copy({sourceInsert});
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    auto* leaf = clipboard->findBlock("PasteLeaf");
    REQUIRE(leaf);
    clipboard->removeBlock(leaf);
    REQUIRE(clipboard->findBlock("PasteLeaf") == nullptr);

    Drawing destination;
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    CHECK(destination.m_graphic.findBlock("PasteParent") == nullptr);
    CHECK(destination.m_graphic.findBlock("PasteLeaf") == nullptr);

    auto* restored = new RS_Block(clipboard, RS_BlockData("PasteLeaf", {0, 0}, false));
    restored->addEntity(new RS_Line(restored, {0, 0}, {2, 1}));
    clipboard->addBlock(restored);
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.findBlock("PasteLeaf") != nullptr);
    checkTranslated(expected, linesOf(pasted.front()), {0, 0});
}

TEST_CASE("Disabled INSERT cache survives clipboard closure and transformed paste",
          "[copy][paste][insert][disabled-cache][staging]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("CachedPasteLayer");
        source.m_graphic.addLayer(layer);
        auto* dash = new LC_LineType("CachedPasteDash");
        dash->pattern = {2.5, -1.0};
        REQUIRE(source.m_graphic.addLineType(dash));
        RS_Line* definitionLine = nullptr;
        source.addBlock("CachedPaste", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {4, 0});
            line->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("CachedPasteDash");
            line->setPen(pen);
            block.addEntity(line);
            definitionLine = line;
        });
        auto* insert = source.addInsert("CachedPaste", {2, 0}, 0);
        REQUIRE(insert->count() == 1);
        insert->setUpdateEnabled(false);
        definitionLine->setPen(RS_Pen{}); // Name now exists only in the stale cache.
        source.copy({insert}, {1, 0});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* insert = static_cast<RS_Insert*>(pasted.front());
    REQUIRE_FALSE(insert->isUpdateEnabled());
    REQUIRE(insert->count() == 1);
    auto* line = dynamic_cast<RS_Line*>(insert->entityAt(0));
    REQUIRE(line);
    REQUIRE(destination.m_graphic.findLayer("CachedPasteLayer") != nullptr);
    CHECK(line->getLayer(false) == destination.m_graphic.findLayer("CachedPasteLayer"));
    RS_Clipboard::instance()->clear();
    CHECK(line->getLayer(false) == destination.m_graphic.findLayer("CachedPasteLayer"));
    REQUIRE(destination.m_graphic.findLineType("CachedPasteDash") != nullptr);
    CHECK(destination.m_graphic.findLineType("CachedPasteDash")->pattern == std::vector<double>{2.5, -1.0});
    CHECK(line->getPen(false).getLineTypeName() == "CachedPasteDash");
    CHECK(line->isVisible());
    CHECK(near(line->getStartpoint().x, 10.0));
    CHECK(near(line->getStartpoint().y, 22.0));
    CHECK(near(line->getEndpoint().x, 10.0));
    CHECK(near(line->getEndpoint().y, 30.0));
}

TEST_CASE("Disabled INSERT transforms supported cached primitives in an owned group",
          "[copy][paste][insert][disabled-cache][staging][primitive-matrix]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("PrimitiveCache", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* insert = source.addInsert("PrimitiveCache", {0, 0}, 0);
        insert->setUpdateEnabled(false);
        insert->clear();
        auto* group = new RS_EntityContainer(insert);
        group->addEntity(new RS_Point(group, RS_Vector{1, 2}));
        group->addEntity(new RS_Circle(group, RS_CircleData({3, 1}, 2.0)));
        group->addEntity(new RS_Arc(group, RS_ArcData({2, 3}, 2.0, 0.0, M_PI / 2.0, false)));
        group->addEntity(new RS_Ellipse(group, RS_EllipseData{{4, 2}, {2, 0}, 0.5, 0.0, 0.0, false}));
        group->calculateBorders();
        insert->addEntity(group);
        auto* oldPoint = group->entityAt(0);
        source.copy({insert}, {1, 0});
        REQUIRE(insert->count() == 1);
        CHECK(insert->entityAt(0) == group);
        CHECK(group->entityAt(0) == oldPoint);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard->count() == 1);
        const auto* copied = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copied);
        REQUIRE(copied->count() == 1);
        const auto* copiedGroup = dynamic_cast<const RS_EntityContainer*>(copied->entityAt(0));
        REQUIRE(copiedGroup);
        REQUIRE(copiedGroup->count() == 4);
        const auto* copiedPoint = dynamic_cast<const RS_Point*>(copiedGroup->entityAt(0));
        REQUIRE(copiedPoint);
        CHECK(near(copiedPoint->getCenter().x, 0.0));
        CHECK(near(copiedPoint->getCenter().y, 2.0));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* insert = static_cast<RS_Insert*>(pasted.front());
    REQUIRE_FALSE(insert->isUpdateEnabled());
    REQUIRE(insert->count() == 1);
    auto* group = dynamic_cast<RS_EntityContainer*>(insert->entityAt(0));
    REQUIRE(group);
    REQUIRE(group->count() == 4);
    const auto* point = dynamic_cast<const RS_Point*>(group->entityAt(0));
    const auto* circle = dynamic_cast<const RS_Circle*>(group->entityAt(1));
    const auto* arc = dynamic_cast<const RS_Arc*>(group->entityAt(2));
    const auto* ellipse = dynamic_cast<const RS_Ellipse*>(group->entityAt(3));
    REQUIRE(point); REQUIRE(circle); REQUIRE(arc); REQUIRE(ellipse);
    RS_Clipboard::instance()->clear();
    CHECK(near(point->getCenter().x, 6.0));
    CHECK(near(point->getCenter().y, 20.0));
    CHECK(near(circle->getCenter().x, 8.0));
    CHECK(near(circle->getCenter().y, 24.0));
    CHECK(near(circle->getRadius(), 4.0));
    CHECK(near(arc->getCenter().x, 4.0));
    CHECK(near(arc->getCenter().y, 22.0));
    CHECK(near(arc->getRadius(), 4.0));
    CHECK(near(arc->getStartpoint().x, 4.0));
    CHECK(near(arc->getStartpoint().y, 26.0));
    CHECK(near(arc->getEndpoint().x, 0.0));
    CHECK(near(arc->getEndpoint().y, 22.0));
    CHECK(near(ellipse->getCenter().x, 6.0));
    CHECK(near(ellipse->getCenter().y, 26.0));
    CHECK(near(ellipse->getMajorP().x, 0.0));
    CHECK(near(ellipse->getMajorP().y, 4.0));
    CHECK(near(ellipse->getRatio(), 0.5));
}

TEST_CASE("Disabled INSERT copy and paste preserves nested stale caches",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    Drawing destination;
    for (const bool nestedEnabled : {false, true}) {
        INFO("nestedEnabled=" << nestedEnabled);
        {
            Drawing source;
            auto* leaf = source.addBlock("NestedCacheLeaf", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
            });
            source.addBlock("NestedCacheRoot", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
            });
            auto* root = source.addInsert("NestedCacheRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            auto* group = new RS_EntityContainer(root);
            auto* nested = new RS_Insert(group,
                RS_InsertData("NestedCacheLeaf", {3, 4}, {1, 1}, 0, 2, 1, {5, 0}));
            REQUIRE(nested->count() == 2);
            nested->setUpdateEnabled(nestedEnabled);
            if (nestedEnabled) {
                nested->rotate({0, 0}, std::numeric_limits<double>::infinity());
                REQUIRE_FALSE(nested->lastSourceEditSucceeded());
            }
            group->addEntity(nested);
            root->addEntity(group);
            auto* originalChild = nested->entityAt(0);
            leaf->addEntity(new RS_Line(leaf, {0, 1}, {2, 1}));
            source.m_graphic.select(QList<RS_Entity*>{root}, true);
            QList<RS_Entity*> selected{root};
            REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
            CHECK(root->entityAt(0) == group);
            CHECK(nested->entityAt(0) == originalChild);
            CHECK(nested->isUpdateEnabled() == nestedEnabled);
            if (nestedEnabled) CHECK_FALSE(nested->lastSourceEditSucceeded());
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            REQUIRE(clipboard->findBlock("NestedCacheLeaf"));
            auto* copied = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copied);
            auto* copiedGroup = dynamic_cast<RS_EntityContainer*>(copied->entityAt(0));
            REQUIRE(copiedGroup);
            auto* copiedNested = dynamic_cast<RS_Insert*>(copiedGroup->entityAt(0));
            REQUIRE(copiedNested);
            CHECK(copiedNested->isUpdateEnabled() == nestedEnabled);
            const auto copiedLines = linesOf(copiedNested);
            REQUIRE(copiedLines.size() == 2);
            CHECK(near(copiedLines.front().first.x, 2));
        }
        destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE_FALSE(pasted.empty());
        auto* root = dynamic_cast<RS_Insert*>(pasted.back());
        REQUIRE(root);
        auto* group = dynamic_cast<RS_EntityContainer*>(root->entityAt(0));
        REQUIRE(group);
        auto* nested = dynamic_cast<RS_Insert*>(group->entityAt(0));
        REQUIRE(nested);
        CHECK(nested->isUpdateEnabled() == nestedEnabled);
        RS_Clipboard::instance()->clear();
        const auto lines = linesOf(nested);
        REQUIRE(lines.size() == 2);
        CHECK(near(lines.front().first.x, 2));
        CHECK(near(lines.front().first.y, 24));
        CHECK(near(lines.front().second.x, 2));
        CHECK(near(lines.front().second.y, 28));
        CHECK(near(lines.back().first.x, 2));
        CHECK(near(lines.back().first.y, 34));
        CHECK(near(lines.back().second.x, 2));
        CHECK(near(lines.back().second.y, 38));
        REQUIRE(destination.m_graphic.undo());
        CHECK(root->isDeleted());
        REQUIRE(destination.m_graphic.redo());
        CHECK_FALSE(root->isDeleted());
        CHECK(linesOf(nested).size() == 2);
    }
}

TEST_CASE("Nested disabled cache retains external layers and cached-only line types",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    Drawing destination;
    {
        Drawing library;
        auto* layer = new RS_Layer("NestedCachedLayer");
        library.m_graphic.addLayer(layer);
        auto* pattern = new LC_LineType("NestedCachedDash");
        pattern->pattern = {3.0, -1.0};
        REQUIRE(library.m_graphic.addLineType(pattern));
        library.addBlock("ExternalCacheLeaf", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {2, 0});
            line->setLayer(layer);
            block.addEntity(line);
        });
        Drawing source;
        source.addBlock("ExternalCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("ExternalCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* nested = new RS_Insert(root,
            RS_InsertData("ExternalCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0},
                          library.m_graphic.getBlockList()));
        nested->setUpdateEnabled(false);
        REQUIRE(nested->count() == 1);
        nested->entityAt(0)->setLayer(layer); // retained layer belongs to the external graphic
        RS_Pen cachedPen;
        cachedPen.setLineTypeName("NestedCachedDash");
        nested->entityAt(0)->setPen(cachedPen);
        root->addEntity(nested);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedRoot = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copiedRoot);
        auto* copiedNested = dynamic_cast<RS_Insert*>(copiedRoot->entityAt(0));
        REQUIRE(copiedNested);
        CHECK(copiedNested->getData().blockSource == clipboard->getBlockList());
        REQUIRE(copiedNested->count() == 1);
        CHECK(copiedNested->entityAt(0)->getLayer(false) == clipboard->findLayer("NestedCachedLayer"));
        const auto* copiedPattern = clipboard->findLineType("NestedCachedDash");
        REQUIRE(copiedPattern);
        CHECK(copiedPattern->pattern == pattern->pattern);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* root = dynamic_cast<RS_Insert*>(pasted.front());
    REQUIRE(root);
    auto* nested = dynamic_cast<RS_Insert*>(root->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK(nested->getData().blockSource == destination.m_graphic.getBlockList());
    REQUIRE(nested->count() == 1);
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("NestedCachedLayer"));
    const auto* pattern = destination.m_graphic.findLineType("NestedCachedDash");
    REQUIRE(pattern);
    CHECK(pattern->pattern == (std::vector<double>{3.0, -1.0}));
}

TEST_CASE("Nested cached INSERT refusal preserves source and copies independent siblings",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    for (const bool missingBlock : {true, false}) {
        INFO("missingBlock=" << missingBlock);
        Drawing source;
        auto* leaf = source.addBlock("RefusalCacheLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
        });
        source.addBlock("RefusalCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("RefusalCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        std::unique_ptr<RS_Line> borrowed;
        RS_Entity* child = nullptr;
        if (missingBlock) {
            auto* nested = new RS_Insert(root,
                RS_InsertData("RefusalCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            REQUIRE(nested->count() == 1);
            root->addEntity(nested);
            child = nested;
            source.m_graphic.removeBlock(leaf);
        } else {
            borrowed = std::make_unique<RS_Line>(nullptr, RS_Vector{3, 4}, RS_Vector{5, 4});
            auto* group = new RS_EntityContainer(root, false);
            group->addEntity(borrowed.get());
            root->addEntity(group);
            child = group;
        }
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        const auto low = root->getMin();
        const auto high = root->getMax();
        source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
        QList<RS_Entity*> selected{root, sibling};
        const auto copied = LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(root->entityAt(0) == child);
        CHECK(root->getMin() == low);
        CHECK(root->getMax() == high);
        CHECK(root->isSelected());
        CHECK_FALSE(root->isDeleted());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        CHECK(clipboard->findBlock("RefusalCacheRoot") == nullptr);
        REQUIRE(clipboard->count() == 1);
        CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
    }
}

TEST_CASE("Definition-owned disabled INSERT retains cache after copy and paste",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing library;
        auto* layer = new RS_Layer("DefinitionCacheLayer");
        library.m_graphic.addLayer(layer);
        auto* pattern = new LC_LineType("DefinitionCacheDash");
        pattern->pattern = {3.0, -1.0};
        REQUIRE(library.m_graphic.addLineType(pattern));
        library.addBlock("DefinitionCacheLeaf", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {2, 0});
            line->setLayer(layer);
            block.addEntity(line);
        });
        Drawing source;
        auto* outer = source.addBlock("DefinitionCacheOuter", [&](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("DefinitionCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0},
                              library.m_graphic.getBlockList()));
            REQUIRE(nested->count() == 1);
            nested->setLayer(layer);
            nested->setUpdateEnabled(false);
            nested->clear();
            auto* cached = new RS_Line(nested, {7, 8}, {9, 8});
            cached->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("DefinitionCacheDash");
            cached->setPen(pen);
            nested->addEntity(cached);
            block.addEntity(nested);
        });
        auto* original = dynamic_cast<RS_Insert*>(outer->entityAt(0));
        REQUIRE(original);
        auto* originalChild = original->entityAt(0);
        auto* selected = source.addInsert("DefinitionCacheOuter", {5, 6}, 0);
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({1, 2}, entities, &source.m_graphic).size() == 1);
        CHECK(original->entityAt(0) == originalChild);
        CHECK_FALSE(original->isUpdateEnabled());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("DefinitionCacheOuter");
        REQUIRE(copiedBlock);
        auto* copied = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copied);
        CHECK_FALSE(copied->isUpdateEnabled());
        CHECK(copied->getData().blockSource == clipboard->getBlockList());
        CHECK(copied->getLayer(false) == clipboard->findLayer("DefinitionCacheLayer"));
        REQUIRE(copied->count() == 1);
        CHECK(copied->entityAt(0)->getLayer(false) == clipboard->findLayer("DefinitionCacheLayer"));
        REQUIRE(clipboard->findLineType("DefinitionCacheDash"));
        CHECK(clipboard->findLineType("DefinitionCacheDash")->pattern == pattern->pattern);
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(near(lines[0].first.x, 7));
        CHECK(near(lines[0].first.y, 8));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    auto* block = destination.m_graphic.findBlock("DefinitionCacheOuter");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    CHECK(nested->getData().blockSource == destination.m_graphic.getBlockList());
    CHECK(nested->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
    REQUIRE(nested->count() == 1);
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
    REQUIRE(destination.m_graphic.findLineType("DefinitionCacheDash"));
    CHECK(destination.m_graphic.findLineType("DefinitionCacheDash")->pattern == (std::vector<double>{3.0, -1.0}));
    const auto lines = linesOf(nested);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 7));
    CHECK(near(lines[0].first.y, 8));
    CHECK(near(lines[0].second.x, 9));
    CHECK(near(lines[0].second.y, 8));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
}

TEST_CASE("Cached-only block dependency transfers its definition's disabled cache",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("CachedDependencyLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        source.addBlock("CachedDependencyBlock", [&](RS_Block& block) {
            auto* child = new RS_Insert(&block,
                RS_InsertData("CachedDependencyLeaf", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}));
            child->setUpdateEnabled(false);
            child->clear();
            child->addEntity(new RS_Line(child, {17, 18}, {19, 18}));
            block.addEntity(child);
        });
        source.addBlock("CachedDependencyRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("CachedDependencyRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* cached = new RS_Insert(root,
            RS_InsertData("CachedDependencyBlock", {1, 2}, {1, 1}, 0, 1, 1, {0, 0}));
        cached->setUpdateEnabled(false);
        root->addEntity(cached);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("CachedDependencyBlock");
        REQUIRE(copiedBlock);
        auto* copied = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copied);
        CHECK_FALSE(copied->isUpdateEnabled());
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(near(lines[0].first.x, 17));
        CHECK(near(lines[0].first.y, 18));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 0}, 1, 0));
    auto* block = destination.m_graphic.findBlock("CachedDependencyBlock");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    const auto lines = linesOf(nested);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 17));
    CHECK(near(lines[0].first.y, 18));
}

TEST_CASE("Unsupported definition cache refuses before publishing tables",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing source;
    source.addBlock("UnsupportedDefinitionLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
    });
    auto* outer = source.addBlock("UnsupportedDefinitionOuter", [&](RS_Block& block) {
        auto* child = new RS_Insert(&block,
            RS_InsertData("UnsupportedDefinitionLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        child->setUpdateEnabled(false);
        child->clear();
        RS_SplineData data;
        child->addEntity(new RS_Spline(child, data));
        block.addEntity(child);
    });
    auto* child = dynamic_cast<RS_Insert*>(outer->entityAt(0));
    REQUIRE(child);
    auto* cached = child->entityAt(0);
    auto* root = source.addInsert("UnsupportedDefinitionOuter", {0, 0}, 0);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(child->entityAt(0) == cached);
    CHECK_FALSE(child->isUpdateEnabled());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("UnsupportedDefinitionOuter") == nullptr);
    CHECK(clipboard->findBlock("UnsupportedDefinitionLeaf") == nullptr);
    REQUIRE(clipboard->count() == 1);
    CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
}

TEST_CASE("Specialized definition INSERT cache is refused before publication",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    struct SpecializedInsert final : RS_Insert {
        using RS_Insert::RS_Insert;
        SpecializedInsert(const SpecializedInsert& other) : RS_Insert(other, true) {}
        RS_Entity* clone() const override { return new SpecializedInsert(*this); }
    };
    Drawing source;
    source.addBlock("SpecializedDefinitionLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
    });
    auto* outer = source.addBlock("SpecializedDefinitionOuter", [&](RS_Block& block) {
        auto* nested = new SpecializedInsert(&block,
            RS_InsertData("SpecializedDefinitionLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        nested->setUpdateEnabled(false);
        block.addEntity(nested);
    });
    auto* nested = dynamic_cast<SpecializedInsert*>(outer->entityAt(0));
    REQUIRE(nested);
    REQUIRE(nested->count() == 1);
    auto* original = nested->entityAt(0);
    auto* root = source.addInsert("SpecializedDefinitionOuter", {0, 0}, 0);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(nested->entityAt(0) == original);
    CHECK_FALSE(nested->isUpdateEnabled());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("SpecializedDefinitionOuter") == nullptr);
    CHECK(clipboard->findBlock("SpecializedDefinitionLeaf") == nullptr);
}
