// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 librecad.org
// Copyright (C) 2026 Dongxu Li (github.com/dxli)

// The language combos of the Welcome and Options dialogs hold the canonical
// codes RS_System::initLanguageList() makes of the catalog names ("en_US" for
// librecad_en.qm), so their defaults must be chosen by code, not by the text of
// a bare code ("English" matches no item).

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFont>
#include <QLabel>
#include <QLocale>
#include <QPixmap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariant>

#include <utility>

#include "lc_actiontestsupport.h"
#include "lc_releasechecker.h"
#include "lc_settingguard.h"
#include "qg_dlginitial.h"
#include "qg_dlgoptionsgeneral.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {

// Puts back the settings, default locale and language list a test case changes.
class LanguageFixture {
public:
    LanguageFixture() {
        for (const QString& key : m_keys) {
            m_values << RS_SETTINGS->getSettings()->value(key);
        }
    }

    ~LanguageFixture() {
        for (qsizetype i = 0; i < m_keys.size(); ++i) {
            const QStringList groupAndKey = m_keys.at(i).split('/');
            const auto guard = RS_SETTINGS->beginGroupGuard(groupAndKey.first());
            if (m_values.at(i).isValid()) {
                RS_SETTINGS->write(groupAndKey.last(), m_values.at(i));
            }
            else {
                RS_SETTINGS->remove(groupAndKey.last());
            }
        }
        QLocale::setDefault(m_locale);
        RS_SYSTEM->initLanguageList();
    }

    // initLanguageList() reads only the names of the catalogs in Paths/Translations,
    // so the files need not exist.
    static void listCatalogs(const QStringList& names) {
        QStringList files;
        for (const QString& name : names) {
            files << QStringLiteral("/nonexistent/librecad_%1.qm").arg(name);
        }
        LC_SET_ONE("Paths", "Translations", files.join(';'));
        RS_SYSTEM->initLanguageList();
    }

    // Some of the catalogs a release ships.
    static void listShippedCatalogs() {
        listCatalogs({"ar", "de", "en", "en_au", "es", "es_ar", "zh_cn", "zh_tw"});
    }

private:
    const QLocale m_locale;
    const QStringList m_keys{"Paths/Translations", "Appearance/Language",
                             "Appearance/LanguageCmd", "Defaults/Unit", "Startup/CheckForNewVersions"};
    QVariantList m_values;
};

} // namespace

TEST_CASE("Language codes match the canonical language list", "[translation][language-selection]") {
    const QStringList listed{"ar_EG", "de_DE", "en_US", "en_AU", "es_ES", "es_AR", "zh_CN", "zh_TW"};

    CHECK(RS_System::matchLanguage(listed, "en_US") == "en_US");
    CHECK(RS_System::matchLanguage(listed, "en-au") == "en_AU");
    CHECK(RS_System::matchLanguage(listed, "es_AR") == "es_AR");

    // bare codes, as stored before the list held canonical codes
    CHECK(RS_System::matchLanguage(listed, "en") == "en_US");
    CHECK(RS_System::matchLanguage(listed, "de") == "de_DE");
    CHECK(RS_System::matchLanguage(listed, "es") == "es_ES");
    CHECK(RS_System::matchLanguage(listed, "ar") == "ar_EG");

    // regions without a catalog of their own, as QLocale::uiLanguages() gives them
    CHECK(RS_System::matchLanguage(listed, "de-AT") == "de_DE");
    CHECK(RS_System::matchLanguage(listed, "ar_SA") == "ar_EG");
    CHECK(RS_System::matchLanguage(listed, "zh-Hant-HK") == "zh_TW");
    CHECK(RS_System::matchLanguage(listed, "zh-Hans-CN") == "zh_CN");
    CHECK(RS_System::matchLanguage(QStringList{"en_AU"}, "en") == "en_AU");

    CHECK(RS_System::matchLanguage(listed, "fr_FR").isEmpty());
    CHECK(RS_System::matchLanguage(listed, "").isEmpty());
    CHECK(RS_System::matchLanguage(listed, "C").isEmpty());
    CHECK(RS_System::matchLanguage(QStringList{}, "en").isEmpty());
}

TEST_CASE("Welcome dialog preselects and saves a listed language", "[gui][language-selection]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    LanguageFixture::listShippedCatalogs();
    const QStringList languages = RS_SYSTEM->getLanguageList();
    REQUIRE(languages.contains("en_US"));
    REQUIRE(RS_System::matchLanguage(languages, "sw").isEmpty());

    // the GUI follows the preferred language, falling back to English; commands stay English
    const std::pair<const char*, const char*> cases[] = {
        {"en_US", "en_US"}, {"de_AT", "de_DE"}, {"sw_KE", "en_US"}};
    for (const auto& [locale, gui] : cases) {
        INFO("default locale " << locale);
        QLocale::setDefault(QLocale(locale));
        QG_DlgInitial dialog;

        CHECK(dialog.cbLanguage->currentIndex() >= 0);
        CHECK(dialog.cbLanguageCmd->currentIndex() >= 0);
        CHECK(dialog.cbLanguage->currentData().toString() == gui);
        CHECK(dialog.cbLanguageCmd->currentData().toString() == "en_US");

        LC_SET_ONE("Appearance", "Language", QString{});
        LC_SET_ONE("Appearance", "LanguageCmd", QString{});
        dialog.ok();
        CHECK(LC_GET_ONE_STR("Appearance", "Language", "") == gui);
        CHECK(LC_GET_ONE_STR("Appearance", "LanguageCmd", "") == "en_US");
    }
}

TEST_CASE("Welcome shares the startup version check with Preferences", "[gui][startup][issue2394]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    LC_SET_ONE("Startup", "CheckForNewVersions", true);
    QG_DlgInitial dialog;
    auto* choice = dialog.findChild<QCheckBox*>("cbCheckNewVersion");
    REQUIRE(choice != nullptr);
    if (LC_ReleaseChecker::runsFromStorePackage()) {
        CHECK(choice->isHidden());
        return;
    }
    REQUIRE_FALSE(choice->isHidden());
    CHECK(choice->isChecked());
    choice->setChecked(false);
    dialog.ok();
    CHECK_FALSE(LC_GET_ONE_BOOL("Startup", "CheckForNewVersions", true));

    QG_DlgInitial reopened;
    auto* saved = reopened.findChild<QCheckBox*>("cbCheckNewVersion");
    REQUIRE(saved != nullptr);
    CHECK_FALSE(saved->isChecked());
    saved->setChecked(true);
    reopened.reject();
    CHECK_FALSE(LC_GET_ONE_BOOL("Startup", "CheckForNewVersions", true));
}

TEST_CASE("Options dialog selects the stored language by its code", "[gui][language-selection]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    LanguageFixture::listShippedCatalogs();

    // "en" is the item the Options dialog adds ahead of the listed languages
    const std::pair<const char*, const char*> cases[] = {
        {"de_DE", "de_DE"}, {"de", "de_DE"}, {"en_US", "en_US"},
        {"en", "en"}, {"", "en"}, {"xx", "en"}};
    for (const auto& [stored, selected] : cases) {
        INFO("stored language \"" << stored << '"');
        LC_SET_ONE("Appearance", "Language", QString(stored));
        LC_SET_ONE("Appearance", "LanguageCmd", QString(stored));
        QG_DlgOptionsGeneral dialog;

        CHECK(dialog.cbLanguage->currentData().toString() == selected);
        CHECK(dialog.cbLanguageCmd->currentData().toString() == selected);
    }
}

TEST_CASE("A canonical language code loads the catalog of its language", "[translation][language-selection]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    LC_SET_ONE("Paths", "Translations", QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));

    // "de_DE" is what either dialog stores for librecad_de.qm
    RS_SYSTEM->loadTranslation("de_DE", "de_DE");
    CHECK(QCoreApplication::translate("QG_DlgInitial", "Welcome") == "Willkommen");

    RS_SYSTEM->loadTranslation("en_US", "en_US");
    CHECK(QCoreApplication::translate("QG_DlgInitial", "Welcome") == "Welcome");
}

TEST_CASE("Fresh desktop profiles stay opted out across Welcome and restart", "[gui][startup][issue2394]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    {
        auto group = RS_SETTINGS->beginGroupGuard("Startup");
        RS_SETTINGS->remove("CheckForNewVersions");
    }
    QG_DlgInitial welcome;
    auto* choice = welcome.findChild<QCheckBox*>("cbCheckNewVersion");
    REQUIRE(choice);
    if (LC_ReleaseChecker::runsFromStorePackage()) {
        CHECK(choice->isHidden());
        welcome.ok();
        CHECK_FALSE(RS_SETTINGS->getSettings()->contains("Startup/CheckForNewVersions"));
        return;
    }
    CHECK_FALSE(choice->isChecked());
    bool enabled = false;
    SECTION("Accepting the default") {
        welcome.ok();
    }
    SECTION("Dismissing an unsaved change") {
        choice->setChecked(true);
        welcome.reject();
    }
    SECTION("Opting in") {
        enabled = true;
        choice->setChecked(true);
        welcome.ok();
    }
    // Read the backing store directly. A cached default alone cannot survive a restart.
    CHECK(LC_ReleaseChecker::shouldCheckOnStartup(welcome.result() == QDialog::Accepted, false) == enabled);
    REQUIRE(RS_SETTINGS->getSettings()->contains("Startup/CheckForNewVersions"));
    CHECK(RS_SETTINGS->getSettings()->value("Startup/CheckForNewVersions").toBool() == enabled);
    CHECK(LC_ReleaseChecker::shouldCheckOnStartup(true, false) == enabled);
    QG_DlgOptionsGeneral preferences;
    CHECK(preferences.cbCheckNewVersion->isChecked() == enabled);
}

TEST_CASE("Automatic release checks respect prior choices, dismissal and Store updates", "[startup][issue2394]") {
    REQUIRE(lc::test::application() != nullptr);
    lc::test::SettingGuard check(RS_SETTINGS, "Startup", "CheckForNewVersions");
    {
        auto group = RS_SETTINGS->beginGroupGuard("Startup");
        RS_SETTINGS->remove("CheckForNewVersions");
    }
    // Established profiles skip Welcome and historically default to checking.
    CHECK(LC_ReleaseChecker::shouldCheckOnStartup(true, false));
    check.set(false);
    CHECK_FALSE(LC_ReleaseChecker::shouldCheckOnStartup(true, false));
    check.set(true);
    CHECK_FALSE(LC_ReleaseChecker::shouldCheckOnStartup(false, false));
    CHECK_FALSE(LC_ReleaseChecker::shouldCheckOnStartup(true, true));
    CHECK(LC_ReleaseChecker::shouldCheckOnStartup(true, false));
}

TEST_CASE("Welcome leaves room for the instructions at large font sizes", "[gui][startup][issue2394]") {
    REQUIRE(lc::test::application() != nullptr);
    LanguageFixture fixture;
    LanguageFixture::listShippedCatalogs();
    QG_DlgInitial welcome;
    QFont font = welcome.font();
    font.setPixelSize(24);
    welcome.setFont(font);
    // The offscreen test target does not bundle the application's intro image.
    QPixmap logo(73, 335);
    logo.fill(Qt::transparent);
    welcome.setPixmap(logo);
    welcome.show();
    auto* text = welcome.findChild<QLabel*>("lWelcome");
    REQUIRE(text);
    REQUIRE(text->hasHeightForWidth());
    CHECK(text->height() >= text->heightForWidth(text->width()));
}

TEST_CASE("Welcome remembers the update decision in a new process", "[gui][startup][issue2394]") {
    REQUIRE(lc::test::application() != nullptr);
    if (LC_ReleaseChecker::runsFromStorePackage()) {
        return;
    }
    for (const auto& action : {QStringLiteral("dismiss"), QStringLiteral("enable")}) {
        QTemporaryDir profile;
        REQUIRE(profile.isValid());
        for (const auto& phase : {QStringLiteral("welcome"), QStringLiteral("restart")}) {
            INFO(action.toStdString() << " / " << phase.toStdString());
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("LC_TEST_WELCOME_PROFILE", profile.path());
            env.insert("LC_TEST_WELCOME_ACTION", action);
            env.insert("LC_TEST_WELCOME_PHASE", phase);
            QProcess child;
            child.setProcessEnvironment(env);
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("[welcome_restart_probe]")});
            const bool finished = child.waitForFinished(30000);
            INFO(child.readAllStandardOutput().toStdString());
            REQUIRE(finished);
            REQUIRE(child.exitStatus() == QProcess::NormalExit);
            REQUIRE(child.exitCode() == 0);
        }
    }
}

// Only these two invocations share settings. The parent owns the temporary profile.
TEST_CASE("Welcome restart probe", "[.][welcome_restart_probe]") {
    const auto profile = qEnvironmentVariable("LC_TEST_WELCOME_PROFILE");
    if (profile.isEmpty()) {
        return;
    }
    REQUIRE(lc::test::application() != nullptr);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile);
    RS_Settings::init("LibreCAD", "Welcome-tests");
    const bool enable = qEnvironmentVariable("LC_TEST_WELCOME_ACTION") == "enable";
    if (qEnvironmentVariable("LC_TEST_WELCOME_PHASE") == "welcome") {
        QG_DlgInitial welcome;
        auto* choice = welcome.findChild<QCheckBox*>("cbCheckNewVersion");
        REQUIRE(choice);
        REQUIRE_FALSE(choice->isChecked());
        choice->setChecked(true);
        if (enable) {
            auto* ok = welcome.buttonBox->button(QDialogButtonBox::Ok);
            REQUIRE(ok);
            QTimer::singleShot(0, ok, &QPushButton::click);
        }
        else {
            QTimer::singleShot(0, &welcome, &QDialog::close);
        }
        REQUIRE(welcome.exec() == (enable ? QDialog::Accepted : QDialog::Rejected));
        RS_SETTINGS->getSettings()->sync();
        REQUIRE(RS_SETTINGS->getSettings()->status() == QSettings::NoError);
    } else {
        REQUIRE(RS_SETTINGS->getSettings()->contains("Startup/CheckForNewVersions"));
        CHECK(LC_ReleaseChecker::shouldCheckOnStartup(true) == enable);
    }
}
