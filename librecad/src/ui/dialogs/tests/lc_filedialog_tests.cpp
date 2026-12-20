/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 Dongxu Li (github.com/dxli)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 * USA.
 * ********************************************************************************
 */

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include "lc_actiontestsupport.h"
#include "lc_appwindowdialogsinvoker.h"
#include "lc_settingguard.h"
#include "qg_dlgoptionsgeneral.h"
#include "qg_filedialog.h"

TEST_CASE("Opening a template keeps the drawing and template folders separate", "[gui][file-dialog][issue987]") {
    REQUIRE(lc::test::application() != nullptr);
    QTemporaryDir drawings;
    QTemporaryDir templates;
    REQUIRE(drawings.isValid());
    REQUIRE(templates.isValid());
    QFile file(templates.filePath("border.dxf"));
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.close();

    using lc::test::SettingGuard;
    SettingGuard open(RS_SETTINGS, "Paths", "Open");
    SettingGuard filter(RS_SETTINGS, "Paths", "OpenFilter");
    SettingGuard save(RS_SETTINGS, "Paths", "Save");
    SettingGuard folder(RS_SETTINGS, "Paths", "OpenTemplate");
    SettingGuard templateFilter(RS_SETTINGS, "Paths", "OpenTemplateFilter");
    open.set(drawings.path());
    filter.set(QStringLiteral("drawing filter"));
    save.set(drawings.path());
    folder.set(drawings.path());
    templateFilter.set(QString{});

    QString chosenFilter;
    QG_FileDialog picker(nullptr, {}, QG_FileDialog::TemplateFile);
    picker.setOption(QFileDialog::DontUseNativeDialog);
    QTimer::singleShot(0, &picker, [&] {
        picker.setDirectory(templates.path());
        chosenFilter = picker.nameFilters().filter("*.dxf").value(1);
        picker.selectNameFilter(chosenFilter);
        picker.selectFile(file.fileName());
        static_cast<QDialog&>(picker).accept();
    });
    QTimer::singleShot(5000, &picker, &QDialog::reject);
    REQUIRE(QFileInfo(picker.getOpenFile()) == QFileInfo(file));
    REQUIRE_FALSE(chosenFilter.isEmpty());
    CHECK(LC_GET_ONE_STR("Paths", "Open", "") == drawings.path());
    CHECK(LC_GET_ONE_STR("Paths", "OpenFilter", "") == "drawing filter");
    CHECK(LC_GET_ONE_STR("Paths", "Save", "") == drawings.path());
    CHECK(LC_GET_ONE_STR("Paths", "OpenTemplate", "") == templates.path());
    CHECK(LC_GET_ONE_STR("Paths", "OpenTemplateFilter", "") == chosenFilter);

    QString initialFolder;
    QString initialFilter;
    QG_FileDialog next(nullptr, {}, QG_FileDialog::TemplateFile);
    next.setOption(QFileDialog::DontUseNativeDialog);
    QTimer::singleShot(0, &next, [&] {
        initialFolder = next.directory().canonicalPath();
        initialFilter = next.selectedNameFilter();
        next.setDirectory(drawings.path());
        next.selectNameFilter(next.nameFilters().first());
        next.reject();
    });
    CHECK(next.getOpenFile().isEmpty());
    CHECK(initialFolder == QDir(templates.path()).canonicalPath());
    CHECK(initialFilter == chosenFilter);
    CHECK(LC_GET_ONE_STR("Paths", "OpenTemplate", "") == templates.path());
    CHECK(LC_GET_ONE_STR("Paths", "OpenTemplateFilter", "") == chosenFilter);
}

TEST_CASE("A template folder is remembered only after a selection", "[gui][file-dialog][issue987]") {
    REQUIRE(lc::test::application() != nullptr);
    QTemporaryDir first;
    QTemporaryDir second;
    REQUIRE(first.isValid());
    REQUIRE(second.isValid());
    QFile file(second.filePath("title block.dxf"));
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.close();

    using lc::test::SettingGuard;
    SettingGuard open(RS_SETTINGS, "Paths", "Open");
    SettingGuard folder(RS_SETTINGS, "Paths", "OpenTemplate");
    SettingGuard filter(RS_SETTINGS, "Paths", "OpenTemplateFilter");
    SettingGuard qtDialog(RS_SETTINGS, "Defaults", "UseQtFileOpenDialog");
    qtDialog.set(true);
    {
        LC_GROUP_GUARD("Paths");
        LC_REMOVE("OpenTemplate");
        LC_REMOVE("OpenTemplateFilter");
    }

    QG_DlgOptionsGeneral options;
    options.leTemplate->setText("existing.dxf");
    LC_AppWindowDialogsInvoker dialogs(nullptr);
    QString start;
    QString selection;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &options, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (auto* picker = qobject_cast<QFileDialog*>(dialog)) {
            start = picker->directory().canonicalPath();
            if (!selection.isEmpty()) {
                // Qt leaves a focused filename editor alone when selectFile() runs.
                picker->setFocus();
                picker->selectFile(selection);
                dialog->accept();
            }
        }
        if (dialog->isVisible()) dialog->reject();
    });
    driver.start(10);
    SECTION("Canceling the first visit keeps following the drawing folder") {
        open.set(first.path());
        options.btTemplate->click();
        CHECK(start == QDir(first.path()).canonicalPath());
        CHECK(options.leTemplate->text() == "existing.dxf");
        CHECK_FALSE(RS_SETTINGS->getSettings()->contains("Paths/OpenTemplate"));
        CHECK_FALSE(RS_SETTINGS->getSettings()->contains("Paths/OpenTemplateFilter"));
        open.set(second.path());
        CHECK(dialogs.requestTemplateFileName().isEmpty());
        CHECK(start == QDir(second.path()).canonicalPath());
    }
    SECTION("Accepting the initial folder persists it across restarts") {
        open.set(second.path());
        selection = file.fileName();
        REQUIRE(QFileInfo(dialogs.requestTemplateFileName()) == QFileInfo(file));
        CHECK(start == QDir(second.path()).canonicalPath());
        // Check the backing store independently of the in-process cache.
        CHECK(RS_SETTINGS->getSettings()->value("Paths/OpenTemplate").toString() == second.path());
        CHECK_FALSE(RS_SETTINGS->getSettings()->value("Paths/OpenTemplateFilter").toString().isEmpty());

        open.set(first.path());
        selection.clear();
        options.btTemplate->click();
        CHECK(start == QDir(second.path()).canonicalPath());
        CHECK(options.leTemplate->text() == "existing.dxf");
    }
    SECTION("A missing template folder falls back without replacing the saved path") {
        open.set(first.path());
        const QString missing = second.filePath("missing");
        folder.set(missing);
        CHECK(dialogs.requestTemplateFileName().isEmpty());
        CHECK(start == QDir(first.path()).canonicalPath());
        CHECK(LC_GET_ONE_STR("Paths", "OpenTemplate", "") == missing);
    }
}
