// SPDX-License-Identifier: GPL-2.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <QTabBar>

#include "lc_actiontestsupport.h"
#include "lc_layouttabbar.h"
#include "rs_graphic.h"

TEST_CASE("Layout tabs use the imported model layout once", "[dock-window][layout-tabs]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic;
    auto& metadata = graphic.dwgAdvancedMetadata();
    metadata.addSpaceBlockRecord(0x10u, "*mODeL_SpAcE");
    metadata.addSpaceBlockRecord(0x11u, "*Paper_Space");
    LC_Layout model;
    model.handle = 0x20u;
    model.name = "Model";
    model.paperSpaceBlockRecordHandle = 0x10u;
    LC_Layout paper;
    paper.handle = 0x21u;
    paper.name = "Layout1";
    paper.paperSpaceBlockRecordHandle = 0x11u;
    paper.tabOrder = 1;
    metadata.layouts().push_back(model);
    metadata.layouts().push_back(paper);
    graphic.setActiveLayoutHandle(model.handle);

    LC_LayoutTabBar host;
    host.setGraphic(&graphic);
    auto* tabs = host.findChild<QTabBar*>("layoutTabBar");
    REQUIRE(tabs != nullptr);
    REQUIRE(tabs->count() == 2);
    CHECK(tabs->tabText(0) == "Model");
    CHECK(tabs->tabText(1) == "Layout1");
    CHECK(tabs->currentIndex() == 0);
    tabs->tabBarClicked(1);
    CHECK(graphic.activeLayoutHandle() == paper.handle);
    tabs->tabBarClicked(0);
    CHECK(graphic.activeLayoutHandle() == model.handle);
    CHECK(metadata.layouts().size() == 2u);

    // When the block role is unavailable, retain the record visibly instead
    // of silently interpreting a name as a model-space identity.
    RS_Graphic unresolved;
    unresolved.dwgAdvancedMetadata().layouts().push_back(paper);
    host.setGraphic(&unresolved);
    REQUIRE(tabs->count() == 2);
    CHECK(tabs->tabText(0) == "Model");
    CHECK(tabs->tabText(1) == "Layout1");
    tabs->tabBarClicked(0);
    CHECK(unresolved.activeLayoutHandle() == 0u);

    RS_Graphic ambiguous;
    auto& ambiguousMetadata = ambiguous.dwgAdvancedMetadata();
    ambiguousMetadata.addSpaceBlockRecord(0x10u, "*Model_Space");
    auto secondModel = model;
    secondModel.handle = 0x22u;
    secondModel.name = "Other model";
    ambiguousMetadata.layouts().push_back(model);
    ambiguousMetadata.layouts().push_back(secondModel);
    host.setGraphic(&ambiguous);
    CHECK(tabs->count() == 3);
    tabs->tabBarClicked(0);
    CHECK(ambiguous.activeLayoutHandle() == 0u);
}
