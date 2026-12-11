// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 librecad.org

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEvent>
#include <QTabBar>
#include <QTranslator>

#include "drw_objects.h"
#include "lc_actiontestsupport.h"
#include "lc_layouttabbar.h"
#include "rs_graphic.h"

namespace {
class LayoutTranslator : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* sourceText,
                      const char* = nullptr, int = -1) const override {
        if (QByteArray(context) != "LC_LayoutTabBar") return {};
        if (QByteArray(sourceText) == "Model") return "Translated model";
        if (QByteArray(sourceText) == "(unnamed)") return "Translated unnamed";
        return {};
    }
};

class InstalledTranslator {
public:
    explicit InstalledTranslator(QTranslator* translator) : m_translator(translator) {
        QCoreApplication::installTranslator(m_translator);
    }
    ~InstalledTranslator() { QCoreApplication::removeTranslator(m_translator); }
private:
    QTranslator* m_translator;
};
} // namespace

TEST_CASE("Layout tabs translate built-in labels while preserving handles", "[translation][layout]") {
    REQUIRE(lc::test::application() != nullptr);
    RS_Graphic graphic;
    DRW_Layout unnamed;
    unnamed.handle = 0x20;
    unnamed.name = "";
    graphic.dwgAdvancedMetadata().addLayout(unnamed);
    DRW_Layout named;
    named.handle = 0x30;
    named.name = "Customer layout";
    graphic.dwgAdvancedMetadata().addLayout(named);

    LC_LayoutTabBar widget;
    widget.setGraphic(&graphic);
    auto* tabs = widget.findChild<QTabBar*>("layoutTabBar");
    REQUIRE(tabs != nullptr);
    REQUIRE(tabs->count() == 3);
    CHECK(tabs->tabText(0) == "Model");
    CHECK(tabs->tabText(1) == "(unnamed)");
    CHECK(tabs->tabText(2) == "Customer layout");

    REQUIRE(QMetaObject::invokeMethod(tabs, "tabBarClicked", Q_ARG(int, 1)));
    REQUIRE(graphic.activeLayoutHandle() == 0x20);

    LayoutTranslator translator;
    InstalledTranslator installed(&translator);
    QEvent languageChange(QEvent::LanguageChange);
    QCoreApplication::sendEvent(&widget, &languageChange);
    CHECK(tabs->tabText(0) == "Translated model");
    CHECK(tabs->tabText(1) == "Translated unnamed");
    CHECK(tabs->tabText(2) == "Customer layout");
    CHECK(tabs->currentIndex() == 1);
    CHECK(graphic.activeLayoutHandle() == 0x20);
    REQUIRE(QMetaObject::invokeMethod(tabs, "tabBarClicked", Q_ARG(int, 0)));
    CHECK(graphic.activeLayoutHandle() == 0);
}
