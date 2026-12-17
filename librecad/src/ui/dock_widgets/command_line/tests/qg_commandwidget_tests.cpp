/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
** Copyright (C) 2026 Dongxu Li (github.com/dxli)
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

// Issue #2871: a long action prompt must not widen the Command Line panel.

#include <catch2/catch_test_macros.hpp>

#include <QKeyEvent>
#include <QString>

#include "lc_actiontestsupport.h"
#include "qg_commandwidget.h"

TEST_CASE("A long prompt leaves the command line panel as narrow as before",
          "[gui][command_line][issue2871]") {
    (void)lc::test::application();

    QG_CommandWidget widget(nullptr, nullptr, "command_widget");
    widget.setCommand(QStringLiteral("Command"));
    const int narrow = widget.minimumSizeHint().width();

    // The prompt of the offset action, reached by typing "mo", and the
    // longest prompt in the actions, from draw rectangle by one point.
    for (const char *prompt : {
             "Select line, polyline, ellipse, circle or arc to create offset, "
             "or press Enter to finish the selection",
             "Specify reference point "
             "[topl|top|topr|left|middle|right|bottoml|bottom|bottomr]"}) {
        widget.setCommand(QString::fromUtf8(prompt));
        CHECK(widget.minimumSizeHint().width() <= narrow);
    }
}


TEST_CASE("Typed coordinates are not reported as unknown commands", "[gui][command_line]") {
    (void)lc::test::application();

    // no action handler: nothing takes the input
    QG_CommandWidget widget(nullptr, nullptr, "command_widget");
    for (const char* coordinate : {"0,0", "@10,5", "100<-90", "@100<45", "!100<30", "!3,4", "100 < -90",
                                   "@ 10 , 5", "! 100 < 30", "0", "."}) {
        widget.teHistory->clear();
        widget.handleCommand(QString::fromLatin1(coordinate));
        CAPTURE(coordinate);
        CHECK_FALSE(widget.teHistory->toPlainText().contains(QStringLiteral("Unknown command")));
    }

    // neither a command nor a coordinate that can be read
    for (const char* input : {"notacommand", "1,abc", "100<", "@line"}) {
        widget.teHistory->clear();
        widget.handleCommand(QString::fromLatin1(input));
        CAPTURE(input);
        CHECK(widget.teHistory->toPlainText().contains(QStringLiteral("Unknown command")));
    }

    // nothing typed: nothing to report
    widget.teHistory->clear();
    widget.handleCommand(QString());
    CHECK(widget.teHistory->toPlainText().isEmpty());
}

TEST_CASE("The keycode command and kc toggle the command widget's menu action", "[gui][command_line][2356]") {
    (void)lc::test::application();
    QG_CommandWidget widget(nullptr, nullptr, "command_widget");
    auto* toggle = widget.findChild<QAction*>("keycode_action");
    REQUIRE(toggle != nullptr);
    toggle->setChecked(false);

    widget.handleCommand("keycode");
    REQUIRE(toggle->isChecked());
    for (const auto key : QStringLiteral("kc")) {
        QKeyEvent press(QEvent::KeyPress, key.toUpper().unicode(), Qt::NoModifier, QString(key));
        QApplication::sendEvent(widget.leCommand, &press);
    }
    CHECK_FALSE(toggle->isChecked());
    CHECK(widget.leCommand->text().isEmpty());
    widget.leCommand->setText("KC");
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(widget.leCommand, &enter);
    REQUIRE(toggle->isChecked());

    // Recalling the command must not execute it again.
    QKeyEvent previous(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(widget.leCommand, &previous);
    CHECK(widget.leCommand->text() == "KC");
    CHECK(toggle->isChecked());
    CHECK_FALSE(widget.teHistory->toPlainText().contains("Unknown command"));
    toggle->setChecked(false);
}
