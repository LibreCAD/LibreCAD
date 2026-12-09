// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 librecad.org

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEvent>
#include <QScopeGuard>
#include <QTranslator>

#include "lc_actiontestsupport.h"
#include "qg_widthbox.h"

namespace {
class WidthTranslator final : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (qstrcmp(context, "QObject") != 0) return {};
        if (qstrcmp(source, "-Unchanged-") == 0) return QStringLiteral("translated unchanged");
        if (qstrcmp(source, "By Layer") == 0) return QStringLiteral("translated by layer");
        if (qstrcmp(source, "By Block") == 0) return QStringLiteral("translated by block");
        if (qstrcmp(source, "Default") == 0) return QStringLiteral("translated default");
        if (qstrcmp(source, "0.00mm") == 0) return QStringLiteral("translated numeric width");
        return {};
    }
};

int widthIndex(const QG_WidthBox& box, RS2::LineWidth width) {
    for (int i = 0; i < box.count(); ++i) {
        if (box.itemData(i).toInt() == static_cast<int>(width)) return i;
    }
    return -1;
}

void changeLanguage(QG_WidthBox& box) {
    QEvent event(QEvent::LanguageChange);
    QCoreApplication::sendEvent(&box, &event);
}
} // namespace

TEST_CASE("Width labels follow translator changes without changing the pen", "[translation][width]") {
    REQUIRE(lc::test::application() != nullptr);
    for (const bool showUnchanged : {false, true}) {
        CAPTURE(showUnchanged);
        QG_WidthBox existing(true, showUnchanged);
        const int byLayer = widthIndex(existing, RS2::WidthByLayer);
        const int byBlock = widthIndex(existing, RS2::WidthByBlock);
        const int numeric = widthIndex(existing, RS2::Width00);
        const int unchanged = widthIndex(existing, RS2::WidthUnchanged);
        REQUIRE(byLayer >= 0);
        REQUIRE(byBlock >= 0);
        REQUIRE(numeric >= 0);
        REQUIRE((unchanged >= 0) == showUnchanged);
        existing.setWidth(RS2::Width05);
        const int selected = existing.currentIndex();
        const QString originalByLayer = existing.itemText(byLayer);
        const QString originalNumeric = existing.itemText(numeric);
        int changedSignals = 0;
        int indexSignals = 0;
        int textSignals = 0;
        QObject::connect(&existing, &QG_WidthBox::widthChanged, [&changedSignals](RS2::LineWidth) { ++changedSignals; });
        QObject::connect(&existing, &QComboBox::currentIndexChanged, [&indexSignals](int) { ++indexSignals; });
        QObject::connect(&existing, &QComboBox::currentTextChanged, [&textSignals](const QString&) { ++textSignals; });

        WidthTranslator translator;
        REQUIRE(QCoreApplication::installTranslator(&translator));
        bool installed = true;
        const auto removeTranslator = qScopeGuard([&] {
            if (installed) QCoreApplication::removeTranslator(&translator);
        });
        changeLanguage(existing);
        CHECK(existing.itemText(byLayer) == QStringLiteral("translated by layer"));
        CHECK(existing.itemText(byBlock) == QStringLiteral("translated by block"));
        CHECK(existing.itemText(numeric) == QStringLiteral("translated numeric width"));
        if (showUnchanged) CHECK(existing.itemText(unchanged) == QStringLiteral("translated unchanged"));
        CHECK(existing.currentIndex() == selected);
        CHECK(existing.getWidth() == RS2::Width05);
        CHECK(changedSignals == 0);
        CHECK(indexSignals == 0);
        CHECK(textSignals == 0);

        QG_WidthBox newlyCreated(true, showUnchanged);
        CHECK(newlyCreated.itemText(widthIndex(newlyCreated, RS2::WidthByLayer)) == QStringLiteral("translated by layer"));
        CHECK(newlyCreated.itemText(widthIndex(newlyCreated, RS2::Width00)) == QStringLiteral("translated numeric width"));
        const int newSelection = newlyCreated.currentIndex();
        const bool newUnchanged = newlyCreated.isUnchanged();
        CHECK(newUnchanged == showUnchanged);
        int newSignals = 0;
        QObject::connect(&newlyCreated, &QG_WidthBox::widthChanged, [&newSignals](RS2::LineWidth) { ++newSignals; });
        existing.setLayerWidth(RS2::Width01);
        CHECK(existing.itemText(byLayer) == QStringLiteral("translated by layer"));
        if (showUnchanged) CHECK(existing.itemText(unchanged) == QStringLiteral("translated unchanged"));
        CHECK(existing.currentIndex() == selected);
        CHECK(existing.getWidth() == RS2::Width05);
        CHECK(changedSignals == 1);
        changedSignals = indexSignals = textSignals = 0;

        REQUIRE(QCoreApplication::removeTranslator(&translator));
        installed = false;
        changeLanguage(existing);
        changeLanguage(newlyCreated);
        CHECK(newlyCreated.currentIndex() == newSelection);
        CHECK(newlyCreated.isUnchanged() == newUnchanged);
        CHECK(newSignals == 0);
        CHECK(existing.itemText(byLayer) == originalByLayer);
        CHECK(existing.itemText(numeric) == originalNumeric);
        CHECK(existing.currentIndex() == selected);
        CHECK(existing.getWidth() == RS2::Width05);
        CHECK(changedSignals == 0);
        CHECK(indexSignals == 0);
        CHECK(textSignals == 0);
    }
}
