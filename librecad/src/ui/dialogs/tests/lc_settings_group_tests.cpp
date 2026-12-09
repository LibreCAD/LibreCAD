// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreCAD.org

#include <catch2/catch_test_macros.hpp>

#include <QSize>
#include <QString>

#include "dxf_format.h"
#include "lc_actiontestsupport.h"
#include "lc_dialog.h"
#include "lc_settingguard.h"
#include "qg_dlgoptionsgeneral.h"
#include "rs_settings.h"

namespace {
class PositionDialog : public LC_Dialog {
public:
    PositionDialog() : LC_Dialog(nullptr, "SettingsGroupTest") {}
    using LC_Dialog::loadDialogPosition;
};
}

TEST_CASE("Application preferences preserve the caller's settings group", "[settings][translation]") {
    REQUIRE(lc::test::application() != nullptr);
    auto* settings = RS_SETTINGS;
    lc::test::SettingGuard callerProbe(settings, "SettingsGroupCaller", "Probe");
    lc::test::SettingGuard keyboardProbe(settings, "Keyboard", "Probe");
    lc::test::SettingGuard appearanceProbe(settings, "Appearance", "Probe");
    lc::test::SettingGuard toggle(settings, "Keyboard", "ToggleFreeSnapOnSpace");
    lc::test::SettingGuard pointMode(settings, "Appearance", "RefPointType");
    lc::test::SettingGuard pointSize(settings, "Appearance", "RefPointSize");
    lc::test::SettingGuard language(settings, "Appearance", "Language");
    lc::test::SettingGuard commandLanguage(settings, "Appearance", "LanguageCmd");
    callerProbe.set(QStringLiteral("caller"));
    keyboardProbe.set(QStringLiteral("keyboard"));
    appearanceProbe.set(QStringLiteral("appearance"));
    toggle.set(true);
    pointMode.set(DXF_FORMAT_PDMode_CentreCross);
    pointSize.set(QStringLiteral("7.5"));
    language.set(QStringLiteral("en"));
    commandLanguage.set(QStringLiteral("en"));

    const auto caller = settings->beginGroupGuard(QStringLiteral("SettingsGroupCaller"));
    QG_DlgOptionsGeneral dialog;
    CHECK(settings->readStr(QStringLiteral("Probe")) == QStringLiteral("caller"));
    CHECK(dialog.cbToggleFreeSnapOnSpace->isChecked());
    CHECK(dialog.bCross->isChecked());
    CHECK(dialog.rbAbsSize->isChecked());
    CHECK(dialog.lePointSize->text() == QStringLiteral("7.5"));
    CHECK(dialog.cbLanguage->currentData().toString() == QStringLiteral("en"));
    CHECK(dialog.cbLanguageCmd->currentData().toString() == QStringLiteral("en"));
}

TEST_CASE("Loading dialog geometry preserves the caller's settings group", "[settings][translation]") {
    REQUIRE(lc::test::application() != nullptr);
    auto* settings = RS_SETTINGS;
    lc::test::SettingGuard callerProbe(settings, "SettingsGroupCaller", "Probe");
    lc::test::SettingGuard appearanceProbe(settings, "Appearance", "Probe");
    lc::test::SettingGuard persist(settings, "Appearance", "PersistDialogPositions");
    lc::test::SettingGuard sizeOnly(settings, "Appearance", "PersistDialogRestoreSizeOnly");
    lc::test::SettingGuard hasPosition(settings, "DlgSettingsGroupTest", "hasPosition");
    lc::test::SettingGuard x(settings, "DlgSettingsGroupTest", "X");
    lc::test::SettingGuard y(settings, "DlgSettingsGroupTest", "Y");
    lc::test::SettingGuard width(settings, "DlgSettingsGroupTest", "Width");
    lc::test::SettingGuard height(settings, "DlgSettingsGroupTest", "Height");
    callerProbe.set(QStringLiteral("caller"));
    appearanceProbe.set(QStringLiteral("appearance"));
    sizeOnly.set(false);
    hasPosition.set(true);
    x.set(50);
    y.set(60);
    width.set(325);
    height.set(255);

    for (const bool enabled : {false, true}) {
        INFO("persistent dialog positions " << enabled);
        persist.set(enabled);
        PositionDialog dialog;
        const QSize originalSize = dialog.size();
        const auto caller = settings->beginGroupGuard(QStringLiteral("SettingsGroupCaller"));
        dialog.loadDialogPosition();
        CHECK(settings->readStr(QStringLiteral("Probe")) == QStringLiteral("caller"));
        CHECK(dialog.size() == (enabled ? QSize(325, 255) : originalSize));
    }
}
