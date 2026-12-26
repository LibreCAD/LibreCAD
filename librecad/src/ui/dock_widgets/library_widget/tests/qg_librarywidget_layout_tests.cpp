/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QListView>
#include <QMouseEvent>
#include <QPushButton>
#include <QSplitter>
#include <QTreeView>

#include "lc_actiontestsupport.h"
#include "qg_librarywidget.h"
#include "rs_system.h"

TEST_CASE("Dragging the library browser separator resizes both panes without collapsing them",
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
    REQUIRE(splitter->orientation() == Qt::Vertical);
    auto* tree = qobject_cast<QTreeView*>(splitter->widget(0));
    auto* preview = qobject_cast<QListView*>(splitter->widget(1));
    REQUIRE(tree);
    REQUIRE(preview);
    auto* handle = splitter->handle(1);
    REQUIRE(handle);
    REQUIRE(handle->isEnabled());

    const auto buttons = widget.findChildren<QPushButton*>(QString(), Qt::FindDirectChildrenOnly);
    REQUIRE(buttons.size() == 3);
    const auto send = [handle](QEvent::Type type, QPoint pos, Qt::MouseButton button, Qt::MouseButtons held) {
        QMouseEvent event(type, handle->mapFromGlobal(pos), pos, button, held, Qt::NoModifier);
        QCoreApplication::sendEvent(handle, &event);
    };
    const auto dragTo = [&](int y) {
        const QPoint start = handle->mapToGlobal(handle->rect().center());
        REQUIRE(widget.childAt(widget.mapFromGlobal(start)) == handle);
        const QPoint end(start.x(), splitter->mapToGlobal(QPoint(0, y)).y());
        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
        for (auto* button : buttons) {
            CHECK(button->isVisible());
            CHECK(button->y() > splitter->geometry().bottom());
        }
    };

    const int treeHeight = tree->height();
    const int previewHeight = preview->height();
    dragTo(0);
    CHECK(tree->height() > 0);
    CHECK(tree->height() < treeHeight);
    CHECK(preview->height() > previewHeight);
    dragTo(splitter->height());
    CHECK(preview->height() > 0);
    CHECK(preview->height() < previewHeight);
    CHECK(tree->height() > treeHeight);
}
