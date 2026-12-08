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

// The export chooser lists the drawing's line types in their shown order and
// returns the checked ones for the file.

#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QDialogButtonBox>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "lc_actiontestsupport.h"
#include "lc_dlgexportlinetypes.h"
#include "lc_linetype.h"
#include "rs.h"

namespace {

LC_LineType entry(const QString& name, const std::vector<double>& pattern,
                  const QString& description) {
    LC_LineType result(name);
    result.pattern = pattern;
    result.description = description;
    result.origin = LC_LineType::Origin::Imported;
    result.hasImportedRecord = false;
    return result;
}

QPushButton* button(QWidget& dialog, const char* name) {
    auto* result = dialog.findChild<QPushButton*>(QString::fromLatin1(name));
    REQUIRE(result != nullptr);
    return result;
}

QDialogButtonBox* buttonBox(QWidget& dialog) {
    auto* result = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
    REQUIRE(result != nullptr);
    return result;
}

} // namespace

TEST_CASE("The export chooser checks every row and returns the checked ones",
          "[gui][linetype][dialog][export]") {
    (void)lc::test::application();
    const std::vector<LC_LineType> entries{
        entry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks")),
        entry(QStringLiteral("VENDOR_DOT"), {0.0, -5.0}, QString()),
        entry(QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0},
              QStringLiteral("Dash dot")),
    };
    LC_DlgExportLineTypes dialog(nullptr, entries, RS2::Millimeter);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    REQUIRE(tree->topLevelItemCount() == 3);
    for (int i = 0; i < 3; ++i) {
        INFO("row " << i);
        CHECK(tree->topLevelItem(i)->text(0) == entries[static_cast<std::size_t>(i)].name);
        CHECK(tree->topLevelItem(i)->text(2) == entries[static_cast<std::size_t>(i)].description);
        CHECK(tree->topLevelItem(i)->checkState(0) == Qt::Checked);
        CHECK(!tree->topLevelItem(i)->icon(1).isNull());
    }

    button(dialog, "tbClearAll")->click();
    CHECK(dialog.chosenEntries().empty());
    CHECK_FALSE(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());

    button(dialog, "tbSelectAll")->click();
    REQUIRE(dialog.chosenEntries().size() == 3);
    CHECK(dialog.chosenEntries().at(0).name == QStringLiteral("VENDOR_TAB"));
    CHECK(dialog.chosenEntries().at(1).name == QStringLiteral("VENDOR_DOT"));
    CHECK(dialog.chosenEntries().at(2).name == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());

    tree->topLevelItem(1)->setCheckState(0, Qt::Unchecked);
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 2);
    CHECK(chosen.at(0).name == QStringLiteral("VENDOR_TAB"));
    CHECK(chosen.at(1).name == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());
}
