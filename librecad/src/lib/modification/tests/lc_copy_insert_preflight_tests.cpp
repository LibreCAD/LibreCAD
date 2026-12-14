/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Paste preflight of definition caches, cycles, destination block winners and leaf geometry.

#include "lc_copy_insert_transform_fixture.h"

TEST_CASE("Finite cached self-reference survives copy paste and source closure",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("FiniteCacheLayer");
        source.m_graphic.addLayer(layer);
        auto* self = source.addBlock("FiniteCacheSelf", [](RS_Block&) {});
        auto* definition = new RS_Insert(self,
            RS_InsertData("FiniteCacheSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        definition->setUpdateEnabled(false);
        auto* definitionLine = new RS_Line(definition, {1, 0}, {2, 0});
        definitionLine->setLayer(layer);
        definition->addEntity(definitionLine);
        self->addEntity(definition);
        source.addBlock("FiniteCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("FiniteCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* cache = new RS_Insert(root,
            RS_InsertData("FiniteCacheSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        cache->setUpdateEnabled(false);
        auto* cachedLine = new RS_Line(cache, {3, 0}, {4, 0});
        cachedLine->setLayer(layer);
        cache->addEntity(cachedLine);
        root->addEntity(cache);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
        CHECK(root->entityAt(0) == cache);
        CHECK(definition->entityAt(0) == definitionLine);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedSelf = clipboard->findBlock("FiniteCacheSelf");
        REQUIRE(copiedSelf);
        auto* copiedDefinition = dynamic_cast<RS_Insert*>(copiedSelf->entityAt(0));
        REQUIRE(copiedDefinition);
        CHECK_FALSE(copiedDefinition->isUpdateEnabled());
        CHECK(copiedDefinition->getData().blockSource == clipboard->getBlockList());
        REQUIRE(copiedDefinition->count() == 1);
        CHECK(copiedDefinition->entityAt(0)->getLayer(false) == clipboard->findLayer("FiniteCacheLayer"));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2, M_PI / 2.0));
    auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* root = dynamic_cast<RS_Insert*>(pasted.front());
    REQUIRE(root);
    REQUIRE(root->count() == 1);
    auto* cache = dynamic_cast<RS_Insert*>(root->entityAt(0));
    REQUIRE(cache);
    auto* copiedSelf = destination.m_graphic.findBlock("FiniteCacheSelf");
    REQUIRE(copiedSelf);
    auto* definition = dynamic_cast<RS_Insert*>(copiedSelf->entityAt(0));
    REQUIRE(definition);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(root->isUpdateEnabled());
    CHECK_FALSE(cache->isUpdateEnabled());
    CHECK_FALSE(definition->isUpdateEnabled());
    CHECK(cache->getData().blockSource == destination.m_graphic.getBlockList());
    CHECK(definition->getData().blockSource == destination.m_graphic.getBlockList());
    REQUIRE(definition->count() == 1);
    CHECK(definition->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
    REQUIRE(cache->count() == 1);
    CHECK(cache->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
    const auto segments = linesOf(cache);
    REQUIRE(segments.size() == 1);
    CHECK(near(segments[0].first.x, 10));
    CHECK(near(segments[0].first.y, 24));
    CHECK(near(segments[0].second.x, 10));
    CHECK(near(segments[0].second.y, 26));
    REQUIRE(destination.m_graphic.undo());
    CHECK(root->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(root->isDeleted());
    REQUIRE(cache->count() == 1);
    CHECK(cache->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
}

TEST_CASE("Enabled cyclic INSERT expansion refuses before publishing definitions",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    for (const bool enabledDefinition : {false, true}) {
        INFO("enabledDefinition=" << enabledDefinition);
        Drawing source;
        auto* self = source.addBlock("UnsafeCycleSelf", [](RS_Block&) {});
        auto* definition = new RS_Insert(self,
            RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        definition->setUpdateEnabled(enabledDefinition);
        definition->addEntity(new RS_Line(definition, {1, 0}, {2, 0}));
        self->addEntity(definition);
        source.addBlock("UnsafeCycleRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        RS_Insert* root = nullptr;
        if (enabledDefinition) {
            root = source.addInsert("UnsafeCycleRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            auto* cache = new RS_Insert(root,
                RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            cache->setUpdateEnabled(false);
            cache->addEntity(new RS_Line(cache, {3, 0}, {4, 0}));
            root->addEntity(cache);
        } else {
            root = new RS_Insert(&source.m_graphic,
                RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            root->setUpdateEnabled(true);
            source.m_graphic.addEntity(root);
        }
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
        QList<RS_Entity*> selected{root, sibling};
        const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(definition->count() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        CHECK(clipboard->findBlock("UnsafeCycleRoot") == nullptr);
        CHECK(clipboard->findBlock("UnsafeCycleSelf") == nullptr);
    }
}

TEST_CASE("Enabled shared-suffix expansion beyond depth budget refuses before publication",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle][dag-depth]") {
    Drawing source;
    constexpr int count = static_cast<int>(RS_InsertExpansionBudget::DefaultMaxNestingDepth) + 1;
    std::vector<RS_Block*> blocks;
    blocks.reserve(count);
    for (int i = 0; i < count; ++i)
        blocks.push_back(source.addBlock(QStringLiteral("CycleDepth%1").arg(i), [](RS_Block&) {}));
    for (int i = 0; i + 1 < count; ++i) {
        auto* child = new RS_Insert(blocks[i],
            RS_InsertData(blocks[i + 1]->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        child->setUpdateEnabled(true);
        blocks[i]->addEntity(child);
    }
    auto* outer = source.addBlock("CycleDepthOuter", [&](RS_Block& block) {
        // The reverse-order traversal observes the shared shorter suffix first.
        for (const int index : {0, 1}) {
            auto* child = new RS_Insert(&block,
                RS_InsertData(blocks[index]->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            child->setUpdateEnabled(true);
            block.addEntity(child);
        }
    });
    auto* root = new RS_Insert(&source.m_graphic,
        RS_InsertData(outer->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                      source.m_graphic.getBlockList(), RS2::NoUpdate));
    root->setUpdateEnabled(false);
    source.m_graphic.addEntity(root);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(outer->count() == 2);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("CycleDepthOuter") == nullptr);
    CHECK(clipboard->findBlock(blocks.front()->getName()) == nullptr);
}

TEST_CASE("Many definition caches retain distinct owned layers",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    constexpr int count = 96;
    Drawing destination;
    {
        Drawing source;
        std::vector<RS_Layer*> layers;
        for (int i = 0; i < count; ++i) {
            auto* layer = new RS_Layer(QString("CacheLayer%1").arg(i));
            source.m_graphic.addLayer(layer);
            layers.push_back(layer);
        }
        source.addBlock("ManyDefinitionCacheLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        source.addBlock("ManyDefinitionCacheRoot", [&](RS_Block& block) {
            for (int i = 0; i < count; ++i) {
                auto* nested = new RS_Insert(&block,
                    RS_InsertData("ManyDefinitionCacheLeaf", {double(i), 0}, {1, 1}, 0, 1, 1, {0, 0}));
                nested->setUpdateEnabled(false);
                nested->clear();
                auto* line = new RS_Line(nested, {double(i), 1}, {double(i + 1), 1});
                line->setLayer(layers[static_cast<std::size_t>(i)]);
                nested->addEntity(line);
                block.addEntity(nested);
            }
        });
        auto* selected = source.addInsert("ManyDefinitionCacheRoot", {0, 0}, 0);
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({0, 0}, entities, &source.m_graphic).size() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
    RS_Clipboard::instance()->clear();
    auto* root = destination.m_graphic.findBlock("ManyDefinitionCacheRoot");
    REQUIRE(root);
    REQUIRE(root->count() == count);
    for (int i = 0; i < count; ++i) {
        auto* nested = dynamic_cast<RS_Insert*>(root->entityAt(i));
        REQUIRE(nested);
        CHECK_FALSE(nested->isUpdateEnabled());
        REQUIRE(nested->count() == 1);
        CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer(QString("CacheLayer%1").arg(i)));
    }
}

TEST_CASE("Disabled INSERT preserves ordinary spline net and stale displayed lines",
          "[copy][paste][insert][staging][cached-spline]") {
    for (const bool staleFit : {false, true}) {
        INFO("stale fit binding=" << staleFit);
        Drawing destination;
        {
            Drawing source;
            auto* layer = new RS_Layer("CachedSplineLayer");
            source.m_graphic.addLayer(layer);
            auto* dash = new LC_LineType("CachedSplineDash");
            dash->pattern = {3.0, -1.0};
            REQUIRE(source.m_graphic.addLineType(dash));
            source.addBlock("CachedSplineRoot", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
            });
            auto* root = source.addInsert("CachedSplineRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            RS_SplineData data{2, false};
            data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            data.fitPoints = {{1, 2}, {4, 2}};
            auto* spline = new RS_Spline(root, data);
            REQUIRE(spline->validate());
            REQUIRE(spline->hasCurrentFitDefinition());
            if (staleFit) spline->getData().fitPoints[1].y += 0.25;
            CHECK(spline->hasCurrentFitDefinition() == !staleFit);
            spline->setLayer(layer);
            spline->clear();
            auto* first = new RS_Line(spline, {40, 50}, {42, 51});
            first->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("CachedSplineDash");
            first->setPen(pen);
            spline->addEntity(first);
            auto* second = new RS_Line(spline, {42, 51}, {44, 53});
            second->setLayer(layer);
            spline->addEntity(second);
            root->addEntity(spline);
            const auto originalControl = spline->getData().controlPoints;
            const auto originalDisplay = linesOf(spline);
            QList<RS_Entity*> selected{root};
            source.m_graphic.select(selected, true);
            REQUIRE(LC_CopyUtils::copy({1, 2}, selected, &source.m_graphic).size() == 1);
            CHECK(spline->getData().controlPoints == originalControl);
            CHECK(linesOf(spline) == originalDisplay);
            CHECK(spline->hasCurrentFitDefinition() == !staleFit);
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            auto* copiedRoot = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copiedRoot);
            auto* copiedSpline = dynamic_cast<RS_Spline*>(copiedRoot->entityAt(0));
            REQUIRE(copiedSpline);
            CHECK(copiedSpline->hasCurrentFitDefinition() == !staleFit);
            REQUIRE(copiedSpline->count() == 2);
            CHECK(copiedSpline->getLayer(false) == clipboard->findLayer("CachedSplineLayer"));
            CHECK(copiedSpline->entityAt(0)->getLayer(false) == clipboard->findLayer("CachedSplineLayer"));
            CHECK(copiedSpline->entityAt(0)->getPen(false).getLineTypeName() == "CachedSplineDash");
            REQUIRE(clipboard->findLineType("CachedSplineDash"));
            CHECK(copiedSpline->getData().controlPoints.front().distanceTo({0, 0}) < 1e-9);
            const auto lines = linesOf(copiedSpline);
            REQUIRE(lines.size() == 2);
            CHECK(lines.front().first.distanceTo({39, 48}) < 1e-9);
        }
        destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE(pasted.size() == 1);
        auto* root = dynamic_cast<RS_Insert*>(pasted.front());
        REQUIRE(root);
        auto* spline = dynamic_cast<RS_Spline*>(root->entityAt(0));
        REQUIRE(spline);
        RS_Clipboard::instance()->clear();
        CHECK(spline->hasCurrentFitDefinition() == !staleFit);
        CHECK(spline->getLayer(false) == destination.m_graphic.findLayer("CachedSplineLayer"));
        REQUIRE(spline->count() == 2);
        CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("CachedSplineLayer"));
        CHECK(spline->entityAt(0)->getPen(false).getLineTypeName() == "CachedSplineDash");
        REQUIRE(destination.m_graphic.findLineType("CachedSplineDash"));
        CHECK(spline->getData().controlPoints.front().distanceTo({10, 20}) < 1e-9);
        const auto lines = linesOf(spline);
        REQUIRE(lines.size() == 2);
        CHECK(lines.front().first.distanceTo({-86, 98}) < 1e-9);
        CHECK(lines.front().second.distanceTo({-88, 102}) < 1e-9);
        CHECK(lines.back().second.distanceTo({-92, 106}) < 1e-9);
        CHECK(spline->getMin().distanceTo({-92, 20}) < 1e-9);
        CHECK(spline->getMax().distanceTo({10, 106}) < 1e-9);
        CHECK(root->getMin().x <= -92 + 1e-9);
        CHECK(root->getMin().y <= 20 + 1e-9);
        CHECK(root->getMax().x >= 10 - 1e-9);
        CHECK(root->getMax().y >= 106 - 1e-9);
        REQUIRE(destination.m_graphic.undo());
        CHECK(root->isDeleted());
        REQUIRE(destination.m_graphic.redo());
        CHECK_FALSE(root->isDeleted());
        CHECK(linesOf(spline).size() == 2);
    }
}

TEST_CASE("Disabled cached splines refuse unsupported children and subclasses before copying",
          "[copy][paste][insert][staging][cached-spline]") {
    struct SpecializedSpline final : RS_Spline {
        using RS_Spline::RS_Spline;
        SpecializedSpline(const SpecializedSpline& other) : RS_Spline(other) {}
        RS_Entity* clone() const override { return new SpecializedSpline(*this); }
    };
    for (const bool specialized : {false, true}) {
        INFO("specialized spline=" << specialized);
        Drawing source;
        source.addBlock("RefusedCachedSplineRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("RefusedCachedSplineRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        RS_SplineData data{2, false};
        data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.weights = {1, 1, 1};
        RS_Spline* spline = specialized ? static_cast<RS_Spline*>(new SpecializedSpline(root, data))
                                        : new RS_Spline(root, data);
        if (!specialized) {
            spline->clear();
            spline->addEntity(new RS_Point(spline, {10, 20}));
        }
        root->addEntity(spline);
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        QList<RS_Entity*> selected{root, sibling};
        source.m_graphic.select(selected, true);
        const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(root->entityAt(0) == spline);
        CHECK_FALSE(root->isUpdateEnabled());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        CHECK(clipboard->findBlock("RefusedCachedSplineRoot") == nullptr);
        REQUIRE(clipboard->count() == 1);
        CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
    }
}

TEST_CASE("Definition-owned disabled INSERT preserves cached spline after paste",
          "[copy][paste][insert][staging][cached-spline][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("DefinitionSplineLayer");
        source.m_graphic.addLayer(layer);
        auto* dash = new LC_LineType("DefinitionSplineDash");
        dash->pattern = {3.0, -1.0};
        REQUIRE(source.m_graphic.addLineType(dash));
        source.addBlock("DefinitionSplineLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* outer = source.addBlock("DefinitionSplineOuter", [&](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("DefinitionSplineLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            nested->setUpdateEnabled(false);
            nested->clear();
            RS_SplineData data{2, false};
            data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            data.fitPoints = {{1, 2}, {4, 2}};
            auto* spline = new RS_Spline(nested, data);
            spline->setLayer(layer);
            spline->clear();
            auto* line = new RS_Line(spline, {40, 50}, {42, 51});
            line->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("DefinitionSplineDash");
            line->setPen(pen);
            spline->addEntity(line);
            nested->addEntity(spline);
            block.addEntity(nested);
        });
        auto* nested = dynamic_cast<RS_Insert*>(outer->entityAt(0));
        REQUIRE(nested);
        auto* original = dynamic_cast<RS_Spline*>(nested->entityAt(0));
        REQUIRE(original);
        REQUIRE(original->hasCurrentFitDefinition());
        auto* selected = source.addInsert("DefinitionSplineOuter", {5, 6}, 0);
        QList<RS_Entity*> entities{selected};
        source.m_graphic.select(entities, true);
        REQUIRE(LC_CopyUtils::copy({1, 2}, entities, &source.m_graphic).size() == 1);
        CHECK(nested->entityAt(0) == original);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("DefinitionSplineOuter");
        REQUIRE(copiedBlock);
        auto* copiedInsert = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copiedInsert);
        auto* copied = dynamic_cast<RS_Spline*>(copiedInsert->entityAt(0));
        REQUIRE(copied);
        CHECK(copied->hasCurrentFitDefinition());
        CHECK(copied->getLayer(false) == clipboard->findLayer("DefinitionSplineLayer"));
        REQUIRE(copied->count() == 1);
        CHECK(copied->entityAt(0)->getPen(false).getLineTypeName() == "DefinitionSplineDash");
        REQUIRE(clipboard->findLineType("DefinitionSplineDash"));
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(lines.front().first.distanceTo({40, 50}) < 1e-9);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    auto* block = destination.m_graphic.findBlock("DefinitionSplineOuter");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    auto* spline = dynamic_cast<RS_Spline*>(nested->entityAt(0));
    REQUIRE(spline);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    CHECK(spline->hasCurrentFitDefinition());
    CHECK(spline->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
    REQUIRE(spline->count() == 1);
    CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
    CHECK(spline->entityAt(0)->getPen(false).getLineTypeName() == "DefinitionSplineDash");
    REQUIRE(destination.m_graphic.findLineType("DefinitionSplineDash"));
    CHECK(spline->getData().controlPoints.front().distanceTo({1, 2}) < 1e-9);
    const auto lines = linesOf(spline);
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().first.distanceTo({40, 50}) < 1e-9);
    CHECK(lines.front().second.distanceTo({42, 51}) < 1e-9);
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
    CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
}

TEST_CASE("Cache-only back reference does not make a definition expansion cyclic",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("CacheBackLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
        });
        auto* outer = source.addBlock("CacheBackOuter", [&](RS_Block& block) {
            auto* definition = new RS_Insert(&block,
                RS_InsertData("CacheBackLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
            definition->setUpdateEnabled(false);
            definition->clear();
            auto* cachedBackReference = new RS_Insert(definition,
                RS_InsertData("CacheBackOuter", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            cachedBackReference->setUpdateEnabled(false);
            auto* line = new RS_Line(cachedBackReference, {7, 8}, {9, 8});
            cachedBackReference->addEntity(line);
            definition->addEntity(cachedBackReference);
            block.addEntity(definition);
        });
        auto* selected = source.addInsert("CacheBackOuter", {4, 0}, 0);
        REQUIRE(selected->count() == 1); // expansion follows only outer -> leaf
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({0, 0}, entities, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedOuter = clipboard->findBlock("CacheBackOuter");
        REQUIRE(copiedOuter);
        auto* copiedDef = dynamic_cast<RS_Insert*>(copiedOuter->entityAt(0));
        REQUIRE(copiedDef);
        REQUIRE(copiedDef->count() == 1);
        auto* copiedBack = dynamic_cast<RS_Insert*>(copiedDef->entityAt(0));
        REQUIRE(copiedBack);
        CHECK(copiedBack->getData().blockSource == clipboard->getBlockList());
        CHECK(outer->entityAt(0) != nullptr);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 1.0, 0.0));
    auto* block = destination.m_graphic.findBlock("CacheBackOuter");
    REQUIRE(block);
    auto* definition = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(definition);
    REQUIRE(definition->count() == 1);
    auto* back = dynamic_cast<RS_Insert*>(definition->entityAt(0));
    REQUIRE(back);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(back->isUpdateEnabled());
    CHECK(back->getData().blockSource == destination.m_graphic.getBlockList());
    const auto lines = linesOf(back);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 7));
    CHECK(near(lines[0].first.y, 8));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
}

TEST_CASE("Paste preflights cycles created by destination block-name winners",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("CollisionB", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("CollisionA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    REQUIRE(destination.m_graphic.findBlock("CollisionA") == nullptr);
    {
        Drawing source;
        source.addBlock("CollisionB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("CollisionA", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("CollisionB", {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("CollisionA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        auto* sibling = new RS_Line(&source.m_graphic, {10,0}, {11,0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("CollisionA") == nullptr);
    CHECK(destination.m_graphic.findBlock("CollisionB") == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
}

TEST_CASE("Paste retains a valid destination block-name winner",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("WinnerB", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0,0}, {7,0}));
    });
    {
        Drawing source;
        source.addBlock("WinnerB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("WinnerA", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("WinnerB", {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("WinnerA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        source.copy({selected});
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    REQUIRE(destination.live(RS2::EntityInsert).size() == 1);
    CHECK(destination.m_graphic.findBlock("WinnerB") == existing);
    const auto lines = linesOf(destination.live(RS2::EntityInsert).front());
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().second.distanceTo({7,0}) < 1e-9);
}

TEST_CASE("Paste protects an existing INSERT from a newly resolved cycle",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("ExistingB", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("NewA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    auto* instance = destination.addInsert("ExistingB", {0,0}, 0);
    REQUIRE(instance->count() == 0);
    {
        Drawing source;
        source.addBlock("ExistingB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("NewA", [](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("ExistingB", {0,0}, {1,1}, 0, 1, 1, {0,0}));
            nested->setUpdateEnabled(false);
            block.addEntity(nested);
        });
        auto* selected = source.addInsert("NewA", {0,0}, 0);
        selected->setUpdateEnabled(false);
        selected->clear();
        selected->addEntity(new RS_Line(selected, {4,0}, {5,0}));
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).size() == 1);
    CHECK(destination.live(RS2::EntityInsert).front() == instance);
    CHECK(instance->count() == 0);
    CHECK(destination.m_graphic.findBlock("NewA") == nullptr);
    CHECK(destination.m_graphic.findBlock("ExistingB") == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
}

TEST_CASE("Paste checks canonically equivalent destination block names",
          "[copy][paste][insert][staging][destination-graph]") {
    const QString composed = QString::fromUtf8("Caf\xC3\xA9");
    const QString decomposed = QString::fromUtf8("Cafe\xCC\x81");
    REQUIRE(composed != decomposed);
    Drawing destination;
    auto* existing = destination.addBlock(decomposed, [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("UnicodeA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    {
        Drawing source;
        source.addBlock(composed, [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("UnicodeA", [&](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData(composed, {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("UnicodeA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    CHECK(destination.m_graphic.findBlock("UnicodeA") == nullptr);
    CHECK(destination.m_graphic.findBlock(composed) == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
}

TEST_CASE("Unrelated unresolved destination INSERT does not block paste",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* unrelated = destination.addInsert("UnrelatedMissing", {0,0}, 0);
    REQUIRE(unrelated->count() == 0);
    {
        Drawing source;
        source.addBlock("Independent", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        auto* selected = source.addInsert("Independent", {0,0}, 0);
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    const auto inserts = destination.live(RS2::EntityInsert);
    REQUIRE(inserts.size() == 2);
    CHECK(inserts.front() == unrelated);
    const auto lines = linesOf(inserts.back());
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().second.distanceTo({3,0}) < 1e-9);
}

TEST_CASE("Paste rejects an overflowing destination block winner before publication",
          "[copy][paste][insert][staging][destination-graph]") {
    double nestedScale = 2.0, pasteScale = 1.0;
    double winnerBase = 1e308, arraySpacing = 0.0;
    int columns = 1;
    SECTION("winner base point overflows the nested transform") {}
    SECTION("paste scale overflows composed destination transforms") {
        nestedScale = 1.0;
        pasteScale = 2.0;
    }
    SECTION("a later array cell overflows only with the destination winner") {
        nestedScale = 1.0;
        winnerBase = -1e308;
        columns = 2;
        arraySpacing = 1e308;
    }
    Drawing destination;
    auto* winner = new RS_Block(&destination.m_graphic,
        RS_BlockData("OverflowB", {winnerBase, 0}, false));
    destination.m_graphic.addBlock(winner);
    winner->addEntity(new RS_Line(winner, {0,0}, {1,0}));
    {
        Drawing source;
        source.addBlock("OverflowB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {1,0}));
        });
        source.addBlock("OverflowA", [nestedScale, columns, arraySpacing](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("OverflowB", {0,0}, {nestedScale,nestedScale}, 0, columns, 1, {arraySpacing,0})));
        });
        auto* selected = source.addInsert("OverflowA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == static_cast<std::size_t>(columns));
        auto* sibling = new RS_Line(&source.m_graphic, {10,0}, {11,0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, pasteScale, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("OverflowA") == nullptr);
    CHECK(destination.m_graphic.findBlock("OverflowB") == winner);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
}

TEST_CASE("Paste validates destination-winning primitive coordinates before publication",
          "[copy][paste][insert][staging][destination-graph][leaf-coordinates]") {
    bool point = false, overflow = true;
    SECTION("line overflow") {}
    SECTION("point overflow") { point = true; }
    SECTION("finite line control") { overflow = false; }
    SECTION("finite point control") { point = true; overflow = false; }
    const double magnitude = std::numeric_limits<double>::max() * (overflow ? 0.6 : 0.4);
    Drawing destination;
    auto* winner = new RS_Block(&destination.m_graphic,
        RS_BlockData("LeafWinner", {0, 0}, false));
    destination.m_graphic.addBlock(winner);
    if (point) winner->addEntity(new RS_Point(winner, {magnitude, 0}));
    else winner->addEntity(new RS_Line(winner, {magnitude, 0}, {magnitude, 1}));
    {
        Drawing source;
        source.addBlock("LeafWinner", [point](RS_Block& block) {
            if (point) block.addEntity(new RS_Point(&block, {1, 0}));
            else block.addEntity(new RS_Line(&block, {1, 0}, {2, 0}));
        });
        source.addBlock("LeafContainer", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("LeafWinner", {0, 0}, {2, 2}, 0, 1, 1, {0, 0})));
        });
        auto* selected = source.addInsert("LeafContainer", {0, 0}, 0);
        REQUIRE(selected->count() == 1);
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("LeafWinner") == winner);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
    if (overflow) {
        CHECK(destination.live(RS2::EntityInsert).isEmpty());
        CHECK(destination.m_graphic.findBlock("LeafContainer") == nullptr);
        CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    } else {
        const auto inserted = destination.live(RS2::EntityInsert);
        REQUIRE(inserted.size() == 1);
        const auto* copiedInsert = dynamic_cast<const RS_Insert*>(inserted.front());
        REQUIRE(copiedInsert);
        REQUIRE(copiedInsert->count() == 1);
        const auto* child = copiedInsert->entityAt(0);
        REQUIRE(child);
        CHECK(child->rtti() == (point ? RS2::EntityPoint : RS2::EntityLine));
        CHECK(std::isfinite(child->getStartpoint().x));
        CHECK(child->getStartpoint().x == magnitude * 2.0);
        REQUIRE(destination.m_graphic.findBlock("LeafContainer"));
        CHECK(destination.m_graphic.countBlocks() == beforeBlocks + 1);
    }
}

TEST_CASE("INSERT refresh retains its old expansion when primitive coordinates overflow",
          "[copy][insert][staging][leaf-coordinates]") {
    bool point = false;
    SECTION("line") {}
    SECTION("point") { point = true; }
    Drawing drawing;
    RS_Line* line = nullptr;
    RS_Point* dot = nullptr;
    drawing.addBlock("RefreshLeaf", [&](RS_Block& block) {
        if (point) {
            dot = new RS_Point(&block, {1, 0});
            block.addEntity(dot);
        } else {
            line = new RS_Line(&block, {1, 0}, {2, 0});
            block.addEntity(line);
        }
    });
    auto* insert = drawing.addInsert("RefreshLeaf", {0, 0}, 0, {2, 2});
    REQUIRE(insert->count() == 1);
    auto* oldChild = insert->entityAt(0);
    const auto start = oldChild->getStartpoint();
    const double large = std::numeric_limits<double>::max() * 0.6;
    if (point) dot->setPos({large, 0});
    else line->moveStartpoint({large, 0});
    CHECK_FALSE(insert->tryRefresh());
    REQUIRE(insert->count() == 1);
    CHECK(insert->entityAt(0) == oldChild);
    CHECK(insert->entityAt(0)->getStartpoint() == start);
}

TEST_CASE("Paste validates destination-winning conic geometry before publication",
          "[copy][paste][insert][staging][destination-graph][leaf-conics]") {
    const auto addConic = [](RS_Block& block, int kind, double x) {
        if (kind == 0) block.addEntity(new RS_Circle(&block, RS_CircleData{{x, 0}, 2}));
        else if (kind == 1) block.addEntity(new RS_Arc(&block, RS_ArcData{{x, 0}, 2, 0, 1.5, false}));
        else block.addEntity(new RS_Ellipse(&block, RS_EllipseData{{x, 0}, {2, 0}, .5, 0, 0, false}));
    };
    for (int kind = 0; kind != 3; ++kind) {
        for (int mode = 0; mode != 3; ++mode) {
            for (int scenario = 0; scenario != 4; ++scenario) {
                if (scenario == 2 && mode != 2) continue;
                if (scenario == 3 && (kind != 2 || mode != 2)) continue;
                CAPTURE(kind, mode, scenario);
                const RS_Vector scale = mode == 0 ? RS_Vector{2, 2} :
                                        mode == 1 ? RS_Vector{2, 1} : RS_Vector{-2, 2};
                const double x = scenario == 0 && kind == 2 && mode == 2 ? 4.0 :
                    std::numeric_limits<double>::max() * (scenario == 3 ? .2 :
                        scenario == 2 ? .4 : scenario == 1 ? .6 : mode == 2 ? .2 : .4);
                bool expectRefusal = scenario != 0;
                if (scenario == 2 && kind != 2) {
                    // A fused mirror can avoid overflow when doubling the projection.
                    // Ellipses still lose their major axis at this scale.
                    RS_Vector center{2 * x, 0};
                    center.mirror({0, 0}, {1, 0});
                    expectRefusal = !std::isfinite(center.x);
                }
                Drawing destination;
                auto* winner = new RS_Block(&destination.m_graphic,
                    RS_BlockData("ConicWinner", {0, 0}, false));
                destination.m_graphic.addBlock(winner);
                addConic(*winner, kind, x);
                {
                    Drawing source;
                    source.addBlock("ConicWinner", [&](RS_Block& block) { addConic(block, kind, 1); });
                    source.addBlock("ConicContainer", [&](RS_Block& block) {
                        block.addEntity(new RS_Insert(&block,
                            RS_InsertData("ConicWinner", {0, 0}, scale, 0, 1, 1, {0, 0})));
                    });
                    auto* selected = source.addInsert("ConicContainer", {0, 0}, 0);
                    REQUIRE(selected->count() == 1);
                    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
                    source.m_graphic.addEntity(sibling);
                    source.copy({selected, sibling});
                    REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
                }
                const auto blocks = destination.m_graphic.countBlocks();
                const auto layers = destination.m_graphic.countLayers();
                destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
                REQUIRE(destination.live(RS2::EntityLine).size() == 1);
                CHECK(destination.m_graphic.findBlock("ConicWinner") == winner);
                CHECK(destination.m_graphic.countLayers() == layers);
                if (expectRefusal) {
                    CHECK(destination.live(RS2::EntityInsert).isEmpty());
                    CHECK(destination.m_graphic.findBlock("ConicContainer") == nullptr);
                    CHECK(destination.m_graphic.countBlocks() == blocks);
                } else {
                    const auto inserts = destination.live(RS2::EntityInsert);
                    REQUIRE(inserts.size() == 1);
                    const auto* result = dynamic_cast<const RS_Insert*>(inserts.front());
                    REQUIRE(result);
                    REQUIRE(result->count() == 1);
                    const auto* conic = result->entityAt(0);
                    REQUIRE(conic);
                    CHECK(std::isfinite(conic->getMin().x));
                    CHECK(std::isfinite(conic->getMax().x));
                    RS_Vector center;
                    if (const auto* circle = dynamic_cast<const RS_Circle*>(conic)) {
                        center = circle->getCenter();
                        CHECK(std::abs(circle->getRadius() - 4.0) < 1e-12);
                    } else if (const auto* arc = dynamic_cast<const RS_Arc*>(conic)) {
                        center = arc->getCenter();
                        CHECK(std::abs(arc->getRadius() - 4.0) < 1e-12);
                    } else {
                        const auto* ellipse = dynamic_cast<const RS_Ellipse*>(conic);
                        REQUIRE(ellipse);
                        center = ellipse->getCenter();
                        CHECK(std::abs(ellipse->getMajorP().magnitude() - 4.0) < 1e-12);
                        const double expectedRatio = mode == 1 ? (kind == 2 ? .25 : .5) : .5;
                        CHECK(std::abs(ellipse->getRatio() - expectedRatio) < 1e-12);
                    }
                    const double expectedX = (mode == 2 ? -2.0 : 2.0) * x;
                    CHECK(std::abs((center.x - expectedX) / expectedX) < 1e-12);
                    CHECK(std::abs(center.y / expectedX) < 1e-12);
                    CHECK(destination.m_graphic.countBlocks() == blocks + 1);
                }
            }
        }
    }
}

TEST_CASE("INSERT refresh retains cached conics when transformed radii overflow",
          "[copy][insert][staging][leaf-conics]") {
    for (int kind = 0; kind != 3; ++kind) {
        CAPTURE(kind);
        Drawing drawing;
        RS_Circle* circle = nullptr;
        RS_Arc* arc = nullptr;
        RS_Ellipse* ellipse = nullptr;
        drawing.addBlock("RefreshConic", [&](RS_Block& block) {
            if (kind == 0) {
                circle = new RS_Circle(&block, RS_CircleData{{0, 0}, 2});
                block.addEntity(circle);
            } else if (kind == 1) {
                arc = new RS_Arc(&block, RS_ArcData{{0, 0}, 2, 0, 1.5, false});
                block.addEntity(arc);
            } else {
                ellipse = new RS_Ellipse(&block, RS_EllipseData{{0, 0}, {2, 0}, .5, 0, 0, false});
                block.addEntity(ellipse);
            }
        });
        auto* insert = drawing.addInsert("RefreshConic", {0, 0}, 0, {2, 2});
        REQUIRE(insert->count() == 1);
        auto* oldChild = insert->entityAt(0);
        const auto beforeMin = oldChild->getMin(), beforeMax = oldChild->getMax();
        const double large = std::numeric_limits<double>::max() * .6;
        if (circle) circle->setRadius(large);
        if (arc) arc->setRadius(large);
        if (ellipse) ellipse->setMajorP({large, 0});
        CHECK_FALSE(insert->tryRefresh());
        REQUIRE(insert->count() == 1);
        CHECK(insert->entityAt(0) == oldChild);
        CHECK(insert->entityAt(0)->getMin() == beforeMin);
        CHECK(insert->entityAt(0)->getMax() == beforeMax);
    }
}

TEST_CASE("Paste rejects nondegenerate conic radii lost to scale underflow",
          "[copy][paste][insert][staging][destination-graph][leaf-conics][underflow]") {
    const double tiny = std::numeric_limits<double>::denorm_min();
    REQUIRE(tiny > 0.0);
    for (const bool arc : {false, true}) {
        for (const bool underflows : {false, true}) {
            CAPTURE(arc, underflows);
            const double radius = underflows ? tiny : 2.0 * tiny;
            Drawing destination;
            auto* winner = new RS_Block(&destination.m_graphic,
                RS_BlockData("TinyConicWinner", {0, 0}, false));
            destination.m_graphic.addBlock(winner);
            if (arc) winner->addEntity(new RS_Arc(winner, RS_ArcData{{0, 0}, radius, 0, 1.5, false}));
            else winner->addEntity(new RS_Circle(winner, RS_CircleData{{0, 0}, radius}));
            {
                Drawing source;
                source.addBlock("TinyConicWinner", [&](RS_Block& block) {
                    if (arc) block.addEntity(new RS_Arc(&block, RS_ArcData{{0, 0}, 2, 0, 1.5, false}));
                    else block.addEntity(new RS_Circle(&block, RS_CircleData{{0, 0}, 2}));
                });
                source.addBlock("TinyConicContainer", [](RS_Block& block) {
                    block.addEntity(new RS_Insert(&block, RS_InsertData(
                        "TinyConicWinner", {0, 0}, {.5, .5}, 0, 1, 1, {0, 0})));
                });
                auto* selected = source.addInsert("TinyConicContainer", {0, 0}, 0);
                REQUIRE(selected->count() == 1);
                auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
                source.m_graphic.addEntity(sibling);
                source.copy({selected, sibling});
                REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
            }
            const auto beforeBlocks = destination.m_graphic.countBlocks();
            const auto beforeLayers = destination.m_graphic.countLayers();
            destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
            REQUIRE(destination.live(RS2::EntityLine).size() == 1);
            CHECK(destination.m_graphic.findBlock("TinyConicWinner") == winner);
            CHECK(destination.m_graphic.countLayers() == beforeLayers);
            if (underflows) {
                CHECK(destination.live(RS2::EntityInsert).isEmpty());
                CHECK(destination.m_graphic.findBlock("TinyConicContainer") == nullptr);
                CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
            } else {
                const auto inserts = destination.live(RS2::EntityInsert);
                REQUIRE(inserts.size() == 1);
                const auto* result = dynamic_cast<const RS_Insert*>(inserts.front());
                REQUIRE(result);
                REQUIRE(result->count() == 1);
                if (arc) {
                    const auto* child = dynamic_cast<const RS_Arc*>(result->entityAt(0));
                    REQUIRE(child);
                    CHECK(child->getRadius() == tiny);
                } else {
                    const auto* child = dynamic_cast<const RS_Circle*>(result->entityAt(0));
                    REQUIRE(child);
                    CHECK(child->getRadius() == tiny);
                }
                CHECK(destination.m_graphic.countBlocks() == beforeBlocks + 1);
            }
        }
    }
}

TEST_CASE("Paste preflights destination-winning ordinary spline leaf transforms",
          "[copy][paste][insert][staging][destination-graph][leaf-spline]") {
    for (int scenario = 0; scenario != 6; ++scenario) {
        CAPTURE(scenario);
        const bool accepted = scenario == 2;
        RS_SplineData winnerData{1, false};
        const double x = scenario == 1 || scenario == 4 ? std::numeric_limits<double>::max() * 0.6 :
                         scenario == 3 ? std::numeric_limits<double>::max() * 0.4 : 1.0;
        winnerData.controlPoints = scenario == 5
            ? std::vector<RS_Vector>{{1e16, 0}, {1e16 + 2, 0}}
            : std::vector<RS_Vector>{{x, 0}, {x, 2}};
        winnerData.knotslist = {0, 0, 1, 1};
        winnerData.weights = {1, 1};
        winnerData.fitPoints = winnerData.controlPoints;
        winnerData.fitTolerance = scenario == 0 ? std::numeric_limits<double>::max() : 0.125;
        Drawing destination;
        auto* winner = new RS_Block(&destination.m_graphic,
            RS_BlockData("SplineLeafWinner", {0, 0}, false));
        destination.m_graphic.addBlock(winner);
        auto* winningSpline = new RS_Spline(winner, winnerData);
        winner->addEntity(winningSpline);
        REQUIRE(winningSpline->validate());
        const auto beforeFingerprint = RS_Spline::geometryFingerprint(winningSpline->getData());
        const auto beforeChildren = winningSpline->count();
        {
            Drawing source;
            source.addBlock("SplineLeafWinner", [](RS_Block& block) {
                RS_SplineData d{1, false};
                d.controlPoints = {{1, 0}, {1, 2}};
                d.knotslist = {0, 0, 1, 1}; d.weights = {1, 1};
                d.fitPoints = d.controlPoints; d.fitTolerance = 0.125;
                block.addEntity(new RS_Spline(&block, d));
            });
            source.addBlock("SplineLeafContainer", [scenario](RS_Block& block) {
                block.addEntity(new RS_Insert(&block,
                    RS_InsertData("SplineLeafWinner", {0, 0},
                        scenario == 3 ? RS_Vector{-2, 2} : scenario >= 4 ? RS_Vector{1, 1} : RS_Vector{2, 2},
                        0, 1, 1, {0, 0})));
            });
            auto* selected = source.addInsert("SplineLeafContainer", {0, 0}, 0);
            REQUIRE(selected->count() == 1);
            auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
            source.m_graphic.addEntity(sibling);
            source.copy({selected, sibling});
            REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
        }
        const auto blocks = destination.m_graphic.countBlocks();
        const auto layers = destination.m_graphic.countLayers();
        destination.paste(LC_CopyUtils::RS_PasteData(
            scenario == 4 ? RS_Vector{std::numeric_limits<double>::max() * 0.6, 0} :
            scenario == 5 ? RS_Vector{1e17, 0} : RS_Vector{0, 0}, 1, 0));
        REQUIRE(destination.live(RS2::EntityLine).size() == 1);
        CHECK(destination.m_graphic.findBlock("SplineLeafWinner") == winner);
        CHECK(destination.m_graphic.countLayers() == layers);
        CHECK(RS_Spline::geometryFingerprint(winningSpline->getData()) == beforeFingerprint);
        CHECK(winningSpline->count() == beforeChildren);
        if (!accepted) {
            CHECK(destination.live(RS2::EntityInsert).isEmpty());
            CHECK(destination.m_graphic.findBlock("SplineLeafContainer") == nullptr);
            CHECK(destination.m_graphic.countBlocks() == blocks);
        } else {
            const auto inserts = destination.live(RS2::EntityInsert);
            REQUIRE(inserts.size() == 1);
            auto* inserted = dynamic_cast<RS_Insert*>(inserts.front()); REQUIRE(inserted);
            REQUIRE(inserted->count() == 1);
            auto* leaf = dynamic_cast<RS_Spline*>(inserted->entityAt(0)); REQUIRE(leaf);
            REQUIRE(leaf->getData().controlPoints.size() == 2);
            CHECK(leaf->getData().controlPoints.front().x == 2.0);
            CHECK(leaf->getData().controlPoints.back().y == 4.0);
            CHECK(leaf->getData().fitTolerance == 0.25);
            CHECK(destination.m_graphic.countBlocks() == blocks + 1);
        }
        REQUIRE(destination.m_graphic.undo());
        CHECK(destination.live(RS2::EntityLine).isEmpty());
        CHECK(destination.live(RS2::EntityInsert).isEmpty());
        REQUIRE(destination.m_graphic.redo());
        CHECK(destination.live(RS2::EntityLine).size() == 1);
        CHECK(destination.live(RS2::EntityInsert).size() == (accepted ? 1 : 0));
        CHECK(RS_Spline::geometryFingerprint(winningSpline->getData()) == beforeFingerprint);
    }
}

TEST_CASE("INSERT refresh preserves its spline cache when leaf tolerance transport refuses",
          "[copy][insert][staging][leaf-spline]") {
    Drawing drawing;
    RS_Spline* original = nullptr;
    drawing.addBlock("RefreshSplineLeaf", [&](RS_Block& block) {
        RS_SplineData d{1, false};
        d.controlPoints = {{1, 0}, {1, 2}};
        d.knotslist = {0, 0, 1, 1}; d.weights = {1, 1};
        d.fitPoints = d.controlPoints; d.fitTolerance = 0.125;
        original = new RS_Spline(&block, d);
        block.addEntity(original);
    });
    auto* insert = drawing.addInsert("RefreshSplineLeaf", {0, 0}, 0, {2, 2});
    REQUIRE(insert->count() == 1);
    auto* oldChild = insert->entityAt(0);
    const auto oldMin = insert->getMin(), oldMax = insert->getMax();
    const auto oldFingerprint = RS_Spline::geometryFingerprint(static_cast<RS_Spline*>(oldChild)->getData());
    original->getData().fitTolerance = std::numeric_limits<double>::max();
    CHECK_FALSE(insert->tryRefresh());
    REQUIRE(insert->count() == 1);
    CHECK(insert->entityAt(0) == oldChild);
    CHECK(RS_Spline::geometryFingerprint(static_cast<RS_Spline*>(oldChild)->getData()) == oldFingerprint);
    CHECK(insert->getMin() == oldMin); CHECK(insert->getMax() == oldMax);
}
