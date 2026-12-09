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

#include <stdexcept>

#include <QApplication>
#include <QCoreApplication>
#include <QComboBox>
#include <QFile>
#include <QPushButton>
#include <QMessageBox>
#include <QTimer>
#include <QTranslator>
#include <QSettings>
#include <QScopeGuard>
#include <QTemporaryDir>

#include "lc_actiontestsupport.h"
#include "lc_testsettingsisolation.h"
#include "qg_dlgoptionsgeneral.h"
#include "lc_settingguard.h"
#include "lc_defaultactioncontext.h"
#include "lc_graphicviewport.h"
#include "lc_snapmanager.h"
#include "qg_actionhandler.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "comboboxoption.h"
#include "lc_propertieseditingwidget_spline.h"
#include "rs_spline.h"
#include "rs_settings.h"
#include "rs_system.h"

TEST_CASE("Settings reset confirmation is translated", "[translation][settings]") {
    REQUIRE(lc::test::SettingsIsolation::isActive());
    REQUIRE(lc::test::application() != nullptr);
    const auto restoreGroup = RS_SETTINGS->beginGroupGuard(QString{});
    class TestTranslator final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (qstrcmp(context, "QG_DlgOptionsGeneral") != 0) return {};
            if (qstrcmp(source, "Preferences") == 0) return QStringLiteral("localized preferences");
            if (qstrcmp(source, "Please restart the application to apply all changes.") == 0) {
                return QStringLiteral("localized restart message");
            }
            return {};
        }
    } translator;
    REQUIRE(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    const bool saveAllowed = RS_Settings::saveIsAllowed;
    const auto restoreSaveAllowed = qScopeGuard([saveAllowed] { RS_Settings::saveIsAllowed = saveAllowed; });
    QG_DlgOptionsGeneral dialog;
    QString message;
    QString title;
    QTimer closeDialog;
    closeDialog.setSingleShot(true);
    QObject::connect(&closeDialog, &QTimer::timeout, &closeDialog, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            message = box->text();
            title = box->windowTitle();
            box->accept();
        }
    });
    closeDialog.start(0);
    REQUIRE(QMetaObject::invokeMethod(&dialog, "on_pb_clear_geometry_clicked", Qt::DirectConnection));
    CHECK(message == QStringLiteral("localized restart message"));
#if !defined(Q_OS_MACOS)
    CHECK(title == QStringLiteral("localized preferences"));
#endif
    CHECK_FALSE(RS_Settings::saveIsAllowed);
}

TEST_CASE("Spacebar reports entering and leaving temporary free snap", "[translation][snap]") {
    REQUIRE(lc::test::application() != nullptr);
    const auto restoreGroup = RS_SETTINGS->beginGroupGuard(QString{});
    class CommandMessages final : public RS_DialogFactoryInterface {
    public:
        CommandMessages() : previous(RS_DialogFactory::instance()->getFactoryObject()) {
            RS_DialogFactory::instance()->setFactoryObject(this);
        }
        ~CommandMessages() override { RS_DialogFactory::instance()->setFactoryObject(previous); }
        void commandMessage(const QString& message) override { messages << message; }
        QStringList messages;
    private:
        RS_DialogFactoryInterface* previous;
    } messages;

    lc::test::SettingGuard setting(RS_SETTINGS, "Keyboard", "ToggleFreeSnapOnSpace");
    setting.set(true);
    RS_Graphic graphic;
    lc::test::TestGraphicView view;
    graphic.initForNewDocument();
    view.setDocument(&graphic);
    QG_ActionHandler handler(nullptr);
    LC_DefaultActionContext context(&handler);
    LC_SnapManager snapManager(nullptr);
    handler.setActionContext(&context);
    handler.setDocumentAndView(&graphic, &view);
    handler.setSnapManager(&snapManager);

    // The command expects the Keyboard/... key from the root, regardless of
    // group changes during fixture construction.
    const auto commandGroup = RS_SETTINGS->beginGroupGuard(QString{});
    CHECK(RS_SETTINGS->readBoolSingle("Keyboard", "ToggleFreeSnapOnSpace"));
    CHECK(RS_SETTINGS->readBool("Keyboard/ToggleFreeSnapOnSpace"));
    REQUIRE(handler.command(QString()));
    REQUIRE(messages.messages.size() == 1);
    CHECK(messages.messages[0] == QG_ActionHandler::tr("Spacebar: temporarily set snapping mode to free snapping"));
    REQUIRE(handler.command(QString()));
    REQUIRE(messages.messages.size() == 2);
    CHECK(messages.messages[1] == QG_ActionHandler::tr("Spacebar: restored snapping mode to normal"));
}

TEST_CASE("Spline degree errors use the translated message", "[translation][spline]") {
    REQUIRE(lc::test::application() != nullptr);
    class TestTranslator final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (qstrcmp(context, "LC_PropertiesEditingWidgetSpline") == 0 &&
                qstrcmp(source, "Degree must be 1-3") == 0) {
                return QStringLiteral("localized spline degree");
            }
            return {};
        }
    } translator;
    REQUIRE(QCoreApplication::installTranslator(&translator));
    struct RemoveTranslator {
        QTranslator* translator;
        ~RemoveTranslator() { QCoreApplication::removeTranslator(translator); }
    } cleanup{&translator};

    RS_Spline spline(nullptr, RS_SplineData(3, false));
    LC_PropertiesEditingWidgetSpline widget;
    widget.setEntity(&spline);
    QString displayed;
    QTimer closeDialog;
    closeDialog.setSingleShot(true);
    QObject::connect(&closeDialog, &QTimer::timeout, &closeDialog, [&displayed] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            displayed = box->text();
            box->accept();
        }
    });
    closeDialog.start(0);
    REQUIRE(QMetaObject::invokeMethod(&widget, "onDegreeIndexChanged", Q_ARG(int, -1)));
    CHECK(displayed == QStringLiteral("localized spline degree"));
    CHECK(spline.getDegree() == 3);
}

TEST_CASE("Unexpected spline errors retain details in a translated warning", "[translation][spline]") {
    REQUIRE(lc::test::application() != nullptr);
    class TestTranslator final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (qstrcmp(context, "LC_PropertiesEditingWidgetSpline") == 0 &&
                qstrcmp(source, "The spline operation could not be completed.") == 0) {
                return QStringLiteral("localized spline error");
            }
            return {};
        }
    } translator;
    REQUIRE(QCoreApplication::installTranslator(&translator));
    struct RemoveTranslator {
        QTranslator* translator;
        ~RemoveTranslator() { QCoreApplication::removeTranslator(translator); }
    } cleanup{&translator};

    class FailingSpline final : public RS_Spline {
    public:
        FailingSpline() : RS_Spline(nullptr, RS_SplineData(3, false)) {}
        void update() override {
            if (fail) throw std::runtime_error("unexpected <node> & detail");
            RS_Spline::update();
        }
        bool fail = false;
    } spline;
    LC_PropertiesEditingWidgetSpline widget;
    widget.setEntity(&spline);
    spline.fail = true;

    QString displayed;
    QString details;
    QTimer closeDialog;
    closeDialog.setSingleShot(true);
    QObject::connect(&closeDialog, &QTimer::timeout, &closeDialog, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            displayed = box->text();
            details = box->detailedText();
            box->accept();
        }
    });
    closeDialog.start(0);
    REQUIRE(QMetaObject::invokeMethod(&widget, "onClosedToggled", Q_ARG(bool, true)));
    CHECK(displayed == QStringLiteral("localized spline error"));
    CHECK(details == QStringLiteral("unexpected <node> & detail"));
}

TEST_CASE("Out-of-range zoom reports a translated diagnostic", "[translation][viewport]") {
    REQUIRE(lc::test::application() != nullptr);
    class ZoomTranslator final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (qstrcmp(context, "LC_GraphicViewport") == 0 &&
                qstrcmp(source, "Requested zooming factor out of range. Zooming not changed") == 0) {
                return QStringLiteral("localized zoom error");
            }
            return {};
        }
    } translator;
    REQUIRE(QCoreApplication::installTranslator(&translator));
    struct RemoveTranslator {
        QTranslator* translator;
        ~RemoveTranslator() { QCoreApplication::removeTranslator(translator); }
    } cleanup{&translator};
    class MessageFactory final : public RS_DialogFactoryInterface {
    public:
        QString message;
        void commandMessage(const QString& text) override { message = text; }
    } factory;
    struct FactoryGuard {
        RS_DialogFactoryInterface* previous = RS_DialogFactory::instance()->getFactoryObject();
        explicit FactoryGuard(RS_DialogFactoryInterface* factory) { RS_DialogFactory::instance()->setFactoryObject(factory); }
        ~FactoryGuard() { RS_DialogFactory::instance()->setFactoryObject(previous); }
    } guard{&factory};
    LC_GraphicViewport viewport;
    viewport.setSize(800, 600);
    const RS_Vector factor = viewport.getFactor();
    viewport.zoomWindow(RS_Vector(2000., 0.), RS_Vector(2000.001, 0.00075));
    CHECK(factory.message == QStringLiteral("localized zoom error"));
    CHECK(viewport.getFactor().x == factor.x);
}

TEST_CASE("Regional locales fall back to their base language", "[translation]") {
    CHECK(RS_System::translationLocaleFallbacks("es_AR") == (QStringList{"es", "es_AR"}));
    CHECK(RS_System::translationLocaleFallbacks("es-ES") == (QStringList{"es", "es_ES"}));
    CHECK(RS_System::translationLocaleFallbacks("ES_mx") == (QStringList{"es", "es_MX"}));
    CHECK(RS_System::translationLocaleFallbacks("es") == QStringList{"es"});
    CHECK(RS_System::translationLocaleFallbacks("de_DE") == (QStringList{"de", "de_DE"}));
    CHECK(RS_System::translationLocaleFallbacks("fr_CA") == (QStringList{"fr", "fr_CA"}));
    CHECK(RS_System::translationLocaleFallbacks("ja-JP") == (QStringList{"ja", "ja_JP"}));
    CHECK(RS_System::translationLocaleFallbacks("zh_CN") == (QStringList{"zh", "zh_CN"}));
    CHECK(RS_System::translationLocaleFallbacks("sr-latn-rs") == (QStringList{"sr_Latn", "sr_Latn_RS"}));
    CHECK(RS_System::translationLocaleFallbacks("sr-Cyrl-RS") == (QStringList{"sr", "sr_Cyrl", "sr_Cyrl_RS"}));
    CHECK(RS_System::translationLocaleFallbacks("sr-Arab-RS") == (QStringList{"sr_Arab", "sr_Arab_RS"}));
    CHECK(RS_System::translationLocaleFallbacks("sr-Zzzz-RS") == (QStringList{"sr_Zzzz", "sr_Zzzz_RS"}));
    CHECK(RS_System::translationLocaleFallbacks("sr_RS") == (QStringList{"sr", "sr_RS"}));
    CHECK(RS_System::translationLocaleFallbacks("sr_ME") == (QStringList{"sr", "sr_ME"}));
    CHECK(RS_System::translationLocaleFallbacks("en") == QStringList{"en"});
    CHECK(RS_System::translationLocaleFallbacks("").isEmpty());
}

TEST_CASE("Explicit scripts only match compatible language catalogs", "[translation]") {
    CHECK(RS_System::matchLanguage({"zh_CN"}, "zh-Hant-HK").isEmpty());
    CHECK(RS_System::matchLanguage({"zh_TW"}, "zh-Hans-CN").isEmpty());
    CHECK(RS_System::matchLanguage({"zh_CN", "zh_TW"}, "zh-Hant-HK") == "zh_TW");
    CHECK(RS_System::matchLanguage({"zh_HK", "zh_CN"}, "zh-Hans-HK") == "zh_CN");
    // Script subtags are case-insensitive, even when Qt expects title case.
    CHECK(RS_System::matchLanguage({"zh_TW"}, "zh-hant-cn") == "zh_TW");
    CHECK(RS_System::matchLanguage({"sr_Latn_RS"}, "sr-latn-me") == "sr_Latn_RS");
    CHECK(RS_System::matchLanguage({"sr_RS", "sr_Latn_RS"}, "sr-Arab-RS").isEmpty());
    CHECK(RS_System::matchLanguage({"sr_Arab"}, "sr-Arab-RS") == "sr_Arab");
    CHECK(RS_System::matchLanguage({"sr_Arab_RS"}, "sr-Arab-RS") == "sr_Arab_RS");
    CHECK(RS_System::matchLanguage({"sr_RS", "sr_Latn_RS"}, "sr-Zzzz-RS").isEmpty());
    CHECK(RS_System::matchLanguage({"sr_Zzzz_RS"}, "sr-Zzzz-RS").isEmpty());
    CHECK(RS_System::matchLanguage({"en_AU"}, "en") == "en_AU");
    CHECK(RS_System::matchLanguage({"de_DE"}, "de_AT") == "de_DE");
}

TEST_CASE("Explicit script catalogs do not inherit an incompatible base", "[translation][language-selection]") {
    REQUIRE(lc::test::application() != nullptr);
    const auto rootGroup = RS_SETTINGS->beginGroupGuard(QString{});
    QSettings* settings = RS_SETTINGS->getSettings();
    const QVariant oldPath = settings->value("Paths/Translations");
    const QVariant oldLanguage = settings->value("Appearance/Language");
    const QVariant oldCommandLanguage = settings->value("Appearance/LanguageCmd");
    const auto restore = qScopeGuard([&] {
        const auto setOrRemove = [settings](const char* key, const QVariant& value) {
            if (value.isValid()) settings->setValue(key, value);
            else settings->remove(key);
        };
        setOrRemove("Paths/Translations", oldPath);
        setOrRemove("Appearance/Language", oldLanguage);
        setOrRemove("Appearance/LanguageCmd", oldCommandLanguage);
        RS_SYSTEM->initLanguageList();
        RS_SYSTEM->loadTranslation(oldLanguage.toString(), oldCommandLanguage.toString());
    });
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString built = QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR "/");
    const QString base = directory.filePath("librecad_sr.qm");
    const QString latin = directory.filePath("librecad_sr_Latn_RS.qm");
    const QString cyrillic = directory.filePath("librecad_sr_Cyrl_RS.qm");
    REQUIRE(QFile::copy(built + "script_base_sr.qm", base));
    REQUIRE(QFile::copy(built + "script_base_sr.qm", cyrillic));
    REQUIRE(QFile::copy(built + "script_region_sr_latn_rs.qm", latin));

    // Discovery and Preferences retain the script even when Qt's locale.name()
    // would reduce both catalogs to the same sr_RS code.
    LC_SET_ONE("Paths", "Translations", base + ';' + latin + ';' + cyrillic);
    RS_SYSTEM->initLanguageList();
    const QStringList languages = RS_SYSTEM->getLanguageList();
    REQUIRE(languages.contains("sr_RS"));
    REQUIRE(languages.contains("sr_Latn_RS"));
    REQUIRE(languages.contains("sr_Cyrl_RS"));
    CHECK(RS_System::matchLanguage(languages, "sr-Latn-RS") == "sr_Latn_RS");
    LC_SET_ONE("Appearance", "Language", QStringLiteral("sr_Latn_RS"));
    LC_SET_ONE("Appearance", "LanguageCmd", QStringLiteral("sr_Latn_RS"));
    QG_DlgOptionsGeneral preferences;
    CHECK(preferences.cbLanguage->currentData().toString() == "sr_Latn_RS");
    CHECK(preferences.cbLanguageCmd->currentData().toString() == "sr_Latn_RS");
    // Qt gives these two distinct catalogs the same human-readable locale name.
    // Both GUI and command language selectors must make them distinguishable.
    for (const QComboBox* combo : {preferences.cbLanguage, preferences.cbLanguageCmd}) {
        const int baseIndex = combo->findData("sr_RS");
        const int scriptIndex = combo->findData("sr_Cyrl_RS");
        REQUIRE(baseIndex >= 0);
        REQUIRE(scriptIndex >= 0);
        CHECK(combo->itemText(scriptIndex) != combo->itemText(baseIndex));
        CHECK(combo->itemText(scriptIndex).contains("sr_Cyrl_RS"));
    }

    LC_SET_ONE("Paths", "Translations", directory.path());
    // This is the direct load path used by the saved startup settings.
    RS_SYSTEM->loadTranslation("sr_Latn_RS", "sr_Latn_RS");
    CHECK(QCoreApplication::translate("ScriptProbe", "Shared") == "Latinica");
    CHECK(QCoreApplication::translate("ScriptProbe", "Base only") == "Base only");
    CHECK(RS_SYSTEM->translateCommand("line", "draw line") == "line");
    // Qt can silently substitute Cyrillic for an unsupported Arabic script.
    // Unknown and incompatible explicit scripts must not inherit that base.
    for (const QString& language : {QStringLiteral("sr_Arab_RS"), QStringLiteral("sr_Zzzz_RS")}) {
        INFO(language.toStdString());
        RS_SYSTEM->loadTranslation(language, language);
        CHECK(QCoreApplication::translate("ScriptProbe", "Base only") == "Base only");
        CHECK(RS_SYSTEM->translateCommand("line", "draw line") == "line");
    }

    // Explicitly compatible scripts and ordinary region codes retain the base.
    for (const QString& language : {QStringLiteral("sr_Cyrl_RS"), QStringLiteral("sr_RS"), QStringLiteral("sr_ME")}) {
        INFO(language.toStdString());
        RS_SYSTEM->loadTranslation(language, language);
        CHECK(QCoreApplication::translate("ScriptProbe", "Base only") == QString::fromUtf8("Основни текст"));
        CHECK(RS_SYSTEM->translateCommand("line", "draw line") == QString::fromUtf8("линија"));
    }
}

TEST_CASE("Translated device labels preserve their saved identifiers", "[translation][device]") {
    REQUIRE(lc::test::application() != nullptr);
    ComboBoxOption options(nullptr);
    options.setOptionsList({{QString::fromUtf8("Ratón"), "Mouse"},
                            {"Tableta", "Tablet"},
                            {QString::fromUtf8("Panel táctil"), "Trackpad"},
                            {QString::fromUtf8("Pantalla táctil"), "Touchscreen"}});
    auto* combo = options.findChild<QComboBox*>("comboBox");
    auto* save = options.findChild<QPushButton*>("pushButton");
    REQUIRE(combo != nullptr);
    REQUIRE(save != nullptr);
    QString saved;
    QObject::connect(&options, &ComboBoxOption::optionToSave, [&saved](const QString& value) { saved = value; });
    const QStringList ids{"Mouse", "Tablet", "Trackpad", "Touchscreen"};
    for (int i = 0; i < ids.size(); ++i) {
        options.setCurrentOption(ids[i]);
        CHECK(combo->currentIndex() == i);
        const int next = (i + 1) % ids.size();
        combo->setCurrentIndex(next);
        REQUIRE(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, next)));
        REQUIRE(save->isEnabled());
        save->click();
        CHECK(saved == ids[next]);
    }
}

TEST_CASE("Regional catalogs override their base and missing messages fall back", "[translation]") {
    REQUIRE(lc::test::application() != nullptr);
    struct RestoreTranslations {
        const QVariant oldPath = RS_SETTINGS->getSettings()->value("Paths/Translations");
        const QString language = LC_GET_ONE_STR("Appearance", "Language", "en_US");
        const QString commandLanguage = LC_GET_ONE_STR("Appearance", "LanguageCmd", "en_US");
        ~RestoreTranslations() {
            {
                const auto guard = RS_SETTINGS->beginGroupGuard("Paths");
                if (oldPath.isValid()) {
                    RS_SETTINGS->write("Translations", oldPath);
                } else {
                    RS_SETTINGS->remove("Translations");
                }
            }
            RS_SYSTEM->loadTranslation(language, commandLanguage);
        }
    } restore;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString translations = QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR "/");
    // Use an unused locale to avoid installed catalogs taking precedence.
    REQUIRE(QFile::copy(translations + "librecad_es.qm", directory.filePath("librecad_xy.qm")));
    REQUIRE(QFile::copy(translations + "librecad_es_ar.qm", directory.filePath("librecad_xy_ZZ.qm")));
    LC_SET_ONE("Paths", "Translations", directory.path());

    const auto checkTranslatedLabels = [] {
        struct Label { const char* context; const char* source; const char* expected; };
        const Label labels[] = {
            {"LC_ActionModifyCut", "At:", "En:"},
            {"LC_CircleByArcOptionsWidget", "Pen:", "Pluma:"},
            {"LC_DuplicateOptionsWidget", "Pen:", "Pluma:"},
            {"LC_EntityMetaUIUtils", "Arc", "Arco"},
            {"LC_MatchDescriptorArc", "Arc", "Arco"},
            {"LC_MatchDescriptorDimBase", "Fit", "Ajuste"},
            {"LC_MatchDescriptorText", "Fit", "Ajuste"},
            {"LC_MenuFactoryGraphicView", "Arc", "Arco"},
            {"LC_PolylineOptionsFiller", "Arc", "Arco"},
            {"LC_PropertiesProviderDimBase", "Fit", "Ajuste"},
            {"LC_PropertiesProviderText", "Fit", "Ajuste"},
            {"LC_TextPropertiesEditingWidget", "Fit", "Ajustar"},
        };
        for (const auto& label : labels) {
            INFO(label.context << ": " << label.source);
            CHECK(QCoreApplication::translate(label.context, label.source) == QString::fromUtf8(label.expected));
        }
    };

    RS_SYSTEM->loadTranslation("xy_ZZ", "xy_ZZ");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == QString::fromUtf8("Cuadro de grupo"));
    CHECK(QCoreApplication::translate("LC_ActionBlockInsert", "Not a valid expression") == QString::fromUtf8("No es una expresión válida"));
    // Production QMs include unfinished translations. An English-only draft in
    // the region must not hide a finished base translation, while a useful
    // regional draft must remain available.
    CHECK(QCoreApplication::translate("LC_AlignOptionsFiller", "Top") == QString::fromUtf8("Superior"));
    CHECK(QCoreApplication::translate("LC_ActionBlockInsert", "Enter angle:") == QString::fromUtf8("Ingrese el ángulo:"));
    checkTranslatedLabels();
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");

    // Mexican Spanish also inherits finished base text in these contexts.
    REQUIRE(QFile::copy(translations + "librecad_es_mx.qm", directory.filePath("librecad_xy_MX.qm")));
    RS_SYSTEM->loadTranslation("xy_MX", "xy_MX");
    checkTranslatedLabels();

    RS_SYSTEM->loadTranslation("xy", "xy");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == "Caja de grupo");
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "forzaralarejilla");

    // An absent region inherits the script catalog before the base language.
    // Mixed-case filenames are the conventional form for script subtags.
    REQUIRE(QFile::copy(translations + "librecad_es_ar.qm", directory.filePath("librecad_xy_Latn.qm")));
    RS_SYSTEM->loadTranslation("xy_Latn_ZZ", "xy_Latn_ZZ");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == QString::fromUtf8("Cuadro de grupo"));
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");

    // An exact region takes priority over its script and base catalogs.
    REQUIRE(QFile::copy(translations + "librecad_de.qm", directory.filePath("librecad_xy_Latn_ZZ.qm")));
    RS_SYSTEM->loadTranslation("xy_Latn_ZZ", "xy_Latn_ZZ");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == "Gruppenrahmen");
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");

    RS_SYSTEM->loadTranslation("en_US", "en_US");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == "GroupBox");
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");
}
