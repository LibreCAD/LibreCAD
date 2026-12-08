/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD.org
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

// The line type editor takes the three fields a line type file record has and
// keeps the sample and the OK state in step with them.

#include <cmath>
#include <limits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QDialogButtonBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QString>

#include "lc_actiontestsupport.h"
#include "lc_dlglinetypeeditor.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "rs.h"
#include "rs_graphic.h"

namespace {

QLineEdit* edit(QWidget& dialog, const char* name) {
    auto* field = dialog.findChild<QLineEdit*>(QString::fromLatin1(name));
    REQUIRE(field != nullptr);
    return field;
}

QLabel* label(QWidget& dialog, const char* name) {
    auto* result = dialog.findChild<QLabel*>(QString::fromLatin1(name));
    REQUIRE(result != nullptr);
    return result;
}

QDialogButtonBox* buttons(QWidget& dialog) {
    auto* result = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
    REQUIRE(result != nullptr);
    return result;
}

LC_LineType existingEntry(const QString& name, const std::vector<double>& pattern,
                          const QString& description) {
    LC_LineType entry(name);
    entry.pattern = pattern;
    entry.description = description;
    entry.origin = LC_LineType::Origin::Imported;
    entry.hasImportedRecord = true;
    return entry;
}

void fillValid(LC_DlgLineTypeEditor& editor) {
    edit(editor, "leName")->setText(QStringLiteral("VENDOR_TAB"));
    edit(editor, "leDescription")->setText(QStringLiteral("Tab marks"));
    edit(editor, "lePattern")->setText(QStringLiteral("10, -5, 0, -5"));
}

qreal pixelRatio(const QImage& image) {
    return image.devicePixelRatio() > 0.0 ? image.devicePixelRatio() : 1.0;
}

std::vector<std::pair<int, int>> litRuns(const QImage& image) {
    const qreal ratio = pixelRatio(image);
    std::vector<std::pair<int, int>> runs;
    const int y = image.height() / 2;
    int x = 0;
    while (x < image.width()) {
        while (x < image.width() && image.pixelColor(x, y).alpha() <= 32) {
            ++x;
        }
        const int start = x;
        while (x < image.width() && image.pixelColor(x, y).alpha() > 32) {
            ++x;
        }
        if (x > start) {
            runs.push_back({qRound(start / ratio), qRound((x - start) / ratio)});
        }
    }
    return runs;
}

} // namespace

TEST_CASE("The editor refuses each invalid name", "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* dot = new LC_LineType(QStringLiteral("VENDOR_DOT"));
    dot->pattern = {0.0, -5.0};
    dot->origin = LC_LineType::Origin::Imported;
    graphic.addLineType(dot);
    std::vector<LC_LineType> pending;
    pending.push_back(existingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QString()));

    LC_DlgLineTypeEditor editor(nullptr, &graphic.getLineTypeList(), pending, RS2::Millimeter);
    QLineEdit* name = edit(editor, "leName");
    edit(editor, "lePattern")->setText(QStringLiteral("10, -5"));

    SECTION("empty name") {
        name->setText(QString());
        CHECK(editor.errorText() == QStringLiteral("Enter a name."));
        CHECK_FALSE(editor.isValid());
        CHECK_FALSE(buttons(editor)->button(QDialogButtonBox::Ok)->isEnabled());
    }
    SECTION("too long name") {
        name->setText(QString(256, QLatin1Char('A')));
        CHECK(name->text().size() == 256);
        CHECK(editor.errorText() == QStringLiteral("A name has at most 255 characters."));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("control character") {
        name->setText(QStringLiteral("A") + QChar(0x01) + QStringLiteral("B"));
        CHECK(editor.errorText() == QStringLiteral("A name cannot hold control characters."));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("every reserved character") {
        for (const QChar reserved : QStringLiteral("<>/\\\":;?*|,=`")) {
            name->setText(QStringLiteral("A") + reserved + QStringLiteral("B"));
            CHECK(editor.errorText() ==
                  QStringLiteral("A name cannot hold any of these characters: <>/\\\":;?*|,=`"));
            CHECK_FALSE(editor.isValid());
        }
    }
    SECTION("a built-in name") {
        name->setText(QStringLiteral("DASHED"));
        CHECK(editor.errorText() ==
              QStringLiteral("LibreCAD has a built-in line type of that name."));
        CHECK_FALSE(editor.isValid());
        name->setText(QStringLiteral("BYLAYER"));
        CHECK(editor.errorText() ==
              QStringLiteral("LibreCAD has a built-in line type of that name."));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("a name the drawing has") {
        name->setText(QStringLiteral("VENDOR_DOT"));
        CHECK(editor.errorText() ==
              QStringLiteral("The drawing already has a line type of that name."));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("a name the pending list has") {
        name->setText(QStringLiteral("VENDOR_TAB"));
        CHECK(editor.errorText() ==
              QStringLiteral("The drawing already has a line type of that name."));
        CHECK_FALSE(editor.isValid());
    }
}

TEST_CASE("The editor refuses each invalid pattern", "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter);
    edit(editor, "leName")->setText(QStringLiteral("VENDOR_TAB"));
    QLineEdit* pattern = edit(editor, "lePattern");
    CHECK(label(editor, "lblError") != nullptr);

    SECTION("not a number") {
        pattern->setText(QStringLiteral("abc"));
        CHECK(editor.errorText() == QStringLiteral("Contains an invalid or out-of-range number"));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("starts with a gap") {
        pattern->setText(QStringLiteral("-5, 1"));
        CHECK(editor.errorText() == QStringLiteral("Starts with a gap"));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("draws nothing") {
        pattern->setText(QStringLiteral("5, 6"));
        CHECK(editor.errorText() == QStringLiteral("Draws nothing"));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("too many elements") {
        pattern->setText(QString(257, QLatin1Char(',')));
        CHECK(editor.errorText() ==
              QStringLiteral("Has more dashes and gaps than LibreCAD draws"));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("a bracketed element") {
        pattern->setText(QStringLiteral("[SHAPE]"));
        CHECK(editor.errorText() ==
              QStringLiteral("Holds text or shapes, which LibreCAD cannot draw"));
        CHECK_FALSE(editor.isValid());
    }
    SECTION("multiple lines") {
        pattern->setText(QStringLiteral("10, -5\n\n"));
        CHECK(editor.errorText() == QStringLiteral("Enter the pattern on one line."));
        CHECK_FALSE(editor.isValid());
    }
}

TEST_CASE("A valid editor enables OK and returns the pattern",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter);
    fillValid(editor);
    REQUIRE(editor.isValid());
    CHECK(editor.errorText().isEmpty());
    CHECK(buttons(editor)->button(QDialogButtonBox::Ok)->isEnabled());
    const LC_LineType result = editor.result();
    CHECK(result.name == QStringLiteral("VENDOR_TAB"));
    CHECK(result.description == QStringLiteral("Tab marks"));
    CHECK(result.pattern == std::vector<double>{10.0, -5.0, 0.0, -5.0});
    CHECK(result.origin == LC_LineType::Origin::Imported);
    CHECK_FALSE(result.hasImportedRecord);
}

TEST_CASE("The editor refuses a description that cannot fit on a DXF line",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter);
    fillValid(editor);
    QLineEdit* description = edit(editor, "leDescription");
    SECTION("multiple lines") {
        description->setText(QStringLiteral("First line\nSecond line"));
        CHECK(editor.errorText() == QStringLiteral("Enter the description on one line."));
    }
    SECTION("null character") {
        description->setText(QStringLiteral("Tab") + QChar(QChar::Null) + QStringLiteral("marks"));
        CHECK(editor.errorText() == QStringLiteral("A description cannot hold a null character."));
    }
    CHECK_FALSE(buttons(editor)->button(QDialogButtonBox::Ok)->isEnabled());
}

TEST_CASE("The editor sample follows the pattern at the tab's scale",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter);
    edit(editor, "leName")->setText(QStringLiteral("VENDOR_TAB"));
    edit(editor, "lePattern")->setText(QStringLiteral("10, -5"));
    REQUIRE(editor.isValid());
    QLabel* sample = label(editor, "lblSample");
    const QPixmap pixmap = sample->pixmap(Qt::ReturnByValue);
    REQUIRE(!pixmap.isNull());
    const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    if (std::abs(pixelRatio(image) - qRound(pixelRatio(image))) > 0.001) {
        SKIP("the picture is not drawn in whole device pixels");
    }
    const std::vector<std::pair<int, int>> runs = litRuns(image);
    REQUIRE(!runs.empty());
    CHECK(runs.front().first == 0);
    CHECK(std::abs(runs.front().second - 10) <= 1);
}

TEST_CASE("Editing starts from the entry and keeps its name and flags",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    const LC_LineType entry =
        existingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks"));
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter, &entry);
    QLineEdit* name = edit(editor, "leName");
    CHECK_FALSE(name->isEnabled());
    CHECK(name->text() == QStringLiteral("VENDOR_TAB"));
    CHECK(edit(editor, "leDescription")->text() == QStringLiteral("Tab marks"));
    CHECK(edit(editor, "lePattern")->text() == QStringLiteral("10, -5"));
    REQUIRE(editor.isValid());
    const LC_LineType result = editor.result();
    CHECK(result.name == QStringLiteral("VENDOR_TAB"));
    CHECK(result.origin == LC_LineType::Origin::Imported);
    CHECK(result.hasImportedRecord);
}

TEST_CASE("Editing keeps the original name and exact lengths of untouched elements",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    const double max = std::numeric_limits<double>::max();
    const LC_LineType entry = existingEntry(QStringLiteral("XREF|VENDOR_TAB"),
                                            {1.0 / 3.0, -max, 0.0, -5.0},
                                            QStringLiteral("  Tab marks  "));
    LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter, &entry);
    QLineEdit* pattern = edit(editor, "lePattern");
    const auto finalComma = pattern->text().lastIndexOf(QLatin1Char(','));
    REQUIRE(finalComma > 0);
    pattern->setText(pattern->text().left(finalComma + 1) + QStringLiteral(" -10"));

    REQUIRE(editor.isValid());
    const LC_LineType result = editor.result();
    CHECK(result.name == entry.name);
    CHECK(result.description == entry.description);
    CHECK(result.pattern == std::vector<double>{1.0 / 3.0, -max, 0.0, -10.0});
}

TEST_CASE("Editing a description preserves the original drawing pattern",
          "[gui][linetype][dialog][editor]") {
    (void)lc::test::application();
    LC_LineTypeList list;
    std::vector<double> manyDashes(258, -5.0);
    manyDashes.front() = 10.0;
    const std::vector<std::vector<double>> patterns{{}, {-5.0, 10.0}, manyDashes};
    for (const auto& pattern : patterns) {
        CAPTURE(pattern.size());
        const LC_LineType entry = existingEntry(QStringLiteral("VENDOR_TAB"), pattern,
                                                QStringLiteral("Tab marks"));
        LC_DlgLineTypeEditor editor(nullptr, &list, {}, RS2::Millimeter, &entry);
        edit(editor, "leDescription")->setText(QStringLiteral("Updated marks"));
        REQUIRE(editor.isValid());
        CHECK(editor.result().pattern == pattern);
        CHECK(editor.result().description == QStringLiteral("Updated marks"));
    }
}
