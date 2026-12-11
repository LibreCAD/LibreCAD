// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>

#include <QComboBox>
#include <QCoreApplication>
#include <QLineEdit>
#include <QMap>
#include <QScopeGuard>
#include <QSettings>
#include <QTranslator>

#include "lc_actiontestsupport.h"
#include "lc_testsettingsisolation.h"
#include "qg_dlgimageoptions.h"
#include "rs_settings.h"

namespace {
class ImageOptionsTranslator final : public QTranslator {
public:
    explicit ImageOptionsTranslator(const QString& text) : m_text(text) {}
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (qstrcmp(context, "QG_ImageOptionsDialog") == 0 && qstrcmp(source, "auto") == 0) {
            return m_text;
        }
        return {};
    }
private:
    QString m_text;
};
}

TEST_CASE("Image export automatic resolution is independent of the translated label", "[translation][image-export]") {
    REQUIRE(lc::test::SettingsIsolation::isActive());
    REQUIRE(lc::test::application() != nullptr);
    const QStringList keys{"UseResolution", "Resolution", "Width", "Height", "BorderLeftRight",
                           "BorderTopBottom", "BorderSameSize", "BlackBackground", "BlackWhite"};
    QMap<QString, QVariant> previous;
    for (const auto& key : keys) {
        const QString path = QStringLiteral("/Export/") + key;
        if (RS_SETTINGS->getSettings()->contains(path)) previous.insert(key, RS_SETTINGS->getSettings()->value(path));
    }
    const auto restoreSettings = qScopeGuard([&] {
        const auto guard = RS_SETTINGS->beginGroupGuard("Export");
        for (const auto& key : keys) {
            if (previous.contains(key)) RS_SETTINGS->write(key, previous.value(key));
            else RS_SETTINGS->remove(key);
        }
    });
    const auto setResolution = [](const QString& value) {
        const auto guard = RS_SETTINGS->beginGroupGuard("Export");
        RS_SETTINGS->write("UseResolution", true);
        RS_SETTINGS->write("Resolution", value);
    };
    const auto savedResolution = [] {
        const auto guard = RS_SETTINGS->beginGroupGuard("Export");
        return RS_SETTINGS->readStr("Resolution");
    };
    const auto savedUseResolution = [] {
        const auto guard = RS_SETTINGS->beginGroupGuard("Export");
        return RS_SETTINGS->readBool("UseResolution");
    };

    ImageOptionsTranslator first(QStringLiteral("automatic-first"));
    ImageOptionsTranslator second(QStringLiteral("automatic-second"));
    REQUIRE(QCoreApplication::installTranslator(&first));
    const auto removeTranslators = qScopeGuard([&] {
        QCoreApplication::removeTranslator(&second);
        QCoreApplication::removeTranslator(&first);
    });

    setResolution(QStringLiteral("2"));
    {
        QG_ImageOptionsDialog dialog;
        dialog.setGraphicSize(RS_Vector(100, 50));
        auto* resolution = dialog.findChild<QComboBox*>("cbResolution");
        auto* width = dialog.findChild<QLineEdit*>("leWidth");
        REQUIRE(resolution != nullptr);
        REQUIRE(width != nullptr);
        CHECK(dialog.getSize() == QSize(200, 100));
        width->setText(QStringLiteral("321"));
        CHECK(resolution->currentIndex() == 0);
        CHECK(resolution->currentText() == QStringLiteral("automatic-first"));
        CHECK(dialog.getSize() == QSize(321, 100));
        dialog.ok();
        CHECK(savedResolution() == QStringLiteral("auto"));
        CHECK_FALSE(savedUseResolution());
    }

    // The automatic item remains selected when the next dialog uses another language.
    REQUIRE(QCoreApplication::removeTranslator(&first));
    REQUIRE(QCoreApplication::installTranslator(&second));
    setResolution(QStringLiteral("auto"));
    {
        QG_ImageOptionsDialog dialog;
        auto* resolution = dialog.findChild<QComboBox*>("cbResolution");
        REQUIRE(resolution != nullptr);
        CHECK(resolution->currentIndex() == 0);
        CHECK(resolution->currentText() == QStringLiteral("automatic-second"));
        dialog.setGraphicSize(RS_Vector(100, 50));
        CHECK(dialog.getSize() == QSize(100, 50));
        dialog.ok();
        CHECK(savedResolution() == QStringLiteral("auto"));
        CHECK(savedUseResolution());
    }

    // An editable combo can retain index zero while the user enters an expression.
    setResolution(QStringLiteral("auto"));
    {
        QG_ImageOptionsDialog dialog;
        dialog.setGraphicSize(RS_Vector(100, 50));
        auto* resolution = dialog.findChild<QComboBox*>("cbResolution");
        REQUIRE(resolution != nullptr);
        resolution->setEditText(QStringLiteral("2+3"));
        CHECK(resolution->currentIndex() == 0);
        CHECK(dialog.getSize() == QSize(500, 250));
        dialog.ok();
        CHECK(savedResolution() == QStringLiteral("2+3"));
        CHECK(savedUseResolution());
    }

    // English installations continue to select the same automatic item.
    REQUIRE(QCoreApplication::removeTranslator(&second));
    setResolution(QStringLiteral("2"));
    {
        QG_ImageOptionsDialog dialog;
        dialog.setGraphicSize(RS_Vector(100, 50));
        auto* resolution = dialog.findChild<QComboBox*>("cbResolution");
        auto* width = dialog.findChild<QLineEdit*>("leWidth");
        REQUIRE(resolution != nullptr);
        REQUIRE(width != nullptr);
        width->setText(QStringLiteral("321"));
        CHECK(resolution->currentIndex() == 0);
        CHECK(resolution->currentText() == QStringLiteral("auto"));
        CHECK(dialog.getSize() == QSize(321, 100));
    }
}
