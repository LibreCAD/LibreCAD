/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QListView>
#include <QPushButton>
#include <QSplitter>
#include <QTreeView>

#include "lc_actiontestsupport.h"
#include "qg_librarywidget.h"
#include "rs_system.h"

TEST_CASE("Library browser panes can be resized independently",
          "[library-browser][ui]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_SYSTEM->init("LibreCAD", "tests", "librecad", "librecad_tests");

    QG_LibraryWidget widget(nullptr);
    widget.resize(400, 600);
    widget.show();
    QCoreApplication::processEvents();

    auto* splitter = widget.findChild<QSplitter*>();
    REQUIRE(splitter != nullptr);
    REQUIRE(splitter->count() == 2);
    CHECK(splitter->orientation() == Qt::Vertical);
    REQUIRE(qobject_cast<QTreeView*>(splitter->widget(0)) != nullptr);
    REQUIRE(qobject_cast<QListView*>(splitter->widget(1)) != nullptr);
    CHECK_FALSE(splitter->childrenCollapsible());
    CHECK(widget.getInsertButton()->parentWidget() == &widget);

    splitter->setSizes({0, 1000});
    const auto smallDirectory = splitter->sizes();
    splitter->setSizes({1000, 0});
    const auto largeDirectory = splitter->sizes();

    REQUIRE(smallDirectory.size() == 2);
    REQUIRE(largeDirectory.size() == 2);
    CHECK(smallDirectory[0] > 0);
    CHECK(largeDirectory[1] > 0);
    CHECK(largeDirectory[0] > smallDirectory[0]);
    CHECK(largeDirectory[1] < smallDirectory[1]);
}
