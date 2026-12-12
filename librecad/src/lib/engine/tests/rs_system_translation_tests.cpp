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
#include "lc_graphicviewport.h"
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
            if (qstrcmp(source, "You must restart LibreCAD to see the changes.") == 0) {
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

TEST_CASE("Spline degree errors use the translated message", "[translation][spline]") {
    REQUIRE(lc::test::application() != nullptr);
    class TestTranslator final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (qstrcmp(context, "LC_PropertiesEditingWidgetSpline") == 0 &&
                qstrcmp(source, "Degree must be 1-6") == 0) {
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

TEST_CASE("Spline properties display a high degree without changing the spline", "[spline][properties]") {
    REQUIRE(lc::test::application() != nullptr);
    for (int value : {4, 5, 6}) {
        INFO("degree " << value);
        RS_SplineData data(value, false);
        data.controlPoints = {{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 2}, {5, 1}, {6, 0}};
        data.controlPoints.resize(value + 1);
        data.weights.assign(value + 1, 1.0);
        data.knotslist.assign(value + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), value + 1, 1.0);
        RS_Spline spline(nullptr, data);
        const auto before = RS_Spline::geometryFingerprint(spline.getData());
        LC_PropertiesEditingWidgetSpline widget;
        bool showedWarning = false;
        QTimer closeDialog;
        QObject::connect(&closeDialog, &QTimer::timeout, &closeDialog, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                showedWarning = true;
                box->accept();
            }
        });
        closeDialog.start(0);
        widget.setEntity(&spline);
        closeDialog.stop();
        auto* degree = widget.findChild<QComboBox*>(QStringLiteral("cbDegree"));
        REQUIRE(degree);
        CHECK_FALSE(showedWarning);
        CHECK(degree->currentText() == QString::number(value));
        CHECK_FALSE(degree->model()->flags(degree->model()->index(value - 1, 0)).testFlag(Qt::ItemIsEnabled));
        CHECK(spline.getDegree() == value);
        CHECK(RS_Spline::geometryFingerprint(spline.getData()) == before);
        degree->setCurrentIndex(2);
        CHECK(spline.getDegree() == 3);
    }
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

TEST_CASE("Spanish regional locales fall back to shared Spanish", "[translation]") {
    CHECK(RS_System::translationLocaleFallbacks("es_AR") == (QStringList{"es", "es_AR"}));
    CHECK(RS_System::translationLocaleFallbacks("es-ES") == (QStringList{"es", "es_ES"}));
    CHECK(RS_System::translationLocaleFallbacks("ES_mx") == (QStringList{"es", "es_MX"}));
    CHECK(RS_System::translationLocaleFallbacks("es") == QStringList{"es"});
}

TEST_CASE("Non-Spanish regional locales do not inherit Spanish or base catalogs", "[translation]") {
    CHECK(RS_System::translationLocaleFallbacks("fr_CA") == QStringList{"fr_CA"});
    CHECK(RS_System::translationLocaleFallbacks("en") == QStringList{"en"});
    CHECK(RS_System::translationLocaleFallbacks("").isEmpty());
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

    const auto checkTranslatedLabels = [](bool regionalDrafts) {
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
            const QString expected = QString::fromUtf8(regionalDrafts ? label.source : label.expected);
            CHECK(QCoreApplication::translate(label.context, label.source) == expected);
        }
    };

    RS_SYSTEM->loadTranslation("xy_ZZ", "xy_ZZ");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == QString::fromUtf8("Cuadro de grupo"));
    CHECK(QCoreApplication::translate("LC_ActionBlockInsert", "Not a valid expression") == QString::fromUtf8("No es una expresión válida"));
    // A missing regional GUI string inherits the base catalog.
    CHECK(QCoreApplication::translate("QObject", "entity") == QString::fromUtf8("entidad"));
    // Command catalogs retain QTranslator's filename fallback semantics. On a
    // case-sensitive filesystem, loading the lowercase regional filename can
    // select the base file before the uppercase spelling is attempted.
    QTranslator commandBaseline;
    REQUIRE(commandBaseline.load("librecad_xy_zz.qm", directory.path()));
    const auto expectedCommand = [&commandBaseline](const char* source, const char* disambiguation = nullptr) {
        const QString translated = commandBaseline.translate("QObject", source, disambiguation);
        return translated.isEmpty() ? QString::fromUtf8(source) : translated;
    };
    CHECK(RS_SYSTEM->translateCommand("entity", nullptr, "QObject") == expectedCommand("entity"));
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == expectedCommand("snapgrid", "snap - grid"));
    // Production QMs include unfinished translations: preserve and use both
    // source-identical regional drafts and meaningful localized drafts.
    CHECK(QCoreApplication::translate("LC_AlignOptionsFiller", "Top") == QStringLiteral("Top"));
    CHECK(QCoreApplication::translate("LC_ActionBlockInsert", "Enter angle:") == QString::fromUtf8("Ingrese el ángulo:"));
    checkTranslatedLabels(true);

    // Exercise the exact lowercase regional command catalog as well, including
    // on case-sensitive filesystems where the uppercase spelling differs.
    const QString lowercaseRegion = directory.filePath("librecad_xy_zz.qm");
    if (!QFile::exists(lowercaseRegion)) {
        REQUIRE(QFile::copy(translations + "librecad_es_ar.qm", lowercaseRegion));
    }
    RS_SYSTEM->loadTranslation("xy_ZZ", "xy_ZZ");
    CHECK(RS_SYSTEM->translateCommand("entity", nullptr, "QObject") == "entity");
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");

    // Mexican Spanish retains the same source-identical regional drafts.
    REQUIRE(QFile::copy(translations + "librecad_es_mx.qm", directory.filePath("librecad_xy_MX.qm")));
    RS_SYSTEM->loadTranslation("xy_MX", "xy_MX");
    checkTranslatedLabels(true);
    CHECK(QCoreApplication::translate("LC_AlignOptionsFiller", "Top") == QString::fromUtf8("Superior"));

    RS_SYSTEM->loadTranslation("xy", "xy");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == "Caja de grupo");
    checkTranslatedLabels(false);
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "forzaralarejilla");

    // For script-qualified locales, retain the original QTranslator filename
    // fallback rather than introducing a new language-only override.
    REQUIRE(QFile::copy(translations + "librecad_de.qm", directory.filePath("librecad_xy_latn.qm")));
    QTranslator baseline;
    REQUIRE(baseline.load("librecad_xy_latn_zz.qm", directory.path()));
    REQUIRE(baseline.translate("ComboBoxOption", "GroupBox") == "Gruppenrahmen");
    RS_SYSTEM->loadTranslation("xy_Latn_ZZ", "xy_Latn_ZZ");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == baseline.translate("ComboBoxOption", "GroupBox"));

    RS_SYSTEM->loadTranslation("en_US", "en_US");
    CHECK(QCoreApplication::translate("ComboBoxOption", "GroupBox") == "GroupBox");
    CHECK(RS_SYSTEM->translateCommand("snapgrid", "snap - grid") == "snapgrid");
}
