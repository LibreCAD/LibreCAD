/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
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

// The MTEXT formatting commands that RS_MText does not apply yet: height,
// tracking, oblique angle, colour, alignment in the line, underline, overline,
// strike through and the fonts of a file. They are not drawn either, and the
// groups "{...}" that a DXF file puts around them end what is inside.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QString>

#include <vector>

#include "rs_filterdxfrw.h"
#include "rs_fontlist.h"
#include "rs_insert.h"
#include "rs_mtext.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {

class SourceFonts {
public:
    SourceFonts() {
        static int argc = 1;
        static char arg0[] = "librecad_tests";
        static char* argv[] = {arg0, nullptr};
        static QCoreApplication* app = QCoreApplication::instance()
            ? QCoreApplication::instance()
            : new QCoreApplication(argc, argv);
        static bool settingsReady = [] {
            QCoreApplication::setOrganizationName("LibreCAD");
            QCoreApplication::setApplicationName("LibreCAD-tests");
            RS_Settings::init("LibreCAD", "LibreCAD-tests");
            RS_SYSTEM->init("LibreCAD", "tests", "librecad", "librecad_tests");
            return true;
        }();
        (void)app;
        (void)settingsReady;

        LC_GROUP_GUARD("Paths");
        m_previous = LC_GET_STR("Fonts", "");
        LC_SET("Fonts", QStringLiteral(LIBRECAD_SOURCE_DIR "/librecad/support/fonts"));
        RS_FONTLIST->clearFonts();
        RS_FONTLIST->init();
    }

    ~SourceFonts() {
        LC_GROUP_GUARD("Paths");
        LC_SET("Fonts", m_previous);
        RS_FONTLIST->clearFonts();
        RS_FONTLIST->init();
    }

private:
    QString m_previous;
};

RS_MTextData textData(const QString& text) {
    return RS_MTextData(RS_Vector(0.0, 0.0), 9.0, 0.0, RS_MTextData::VATop,
                        RS_MTextData::HALeft, RS_MTextData::LeftToRight,
                        RS_MTextData::Exact, 1.0, text, "standard", 0.0,
                        RS2::Update);
}

// The letters drawn, from the left, stacks included.
QString drawnLetters(const RS_EntityContainer& container) {
    QString letters;
    for (const RS_Entity* entity : container) {
        if (entity->rtti() == RS2::EntityInsert) {
            letters += static_cast<const RS_Insert*>(entity)->getName();
        }
        else if (entity->isContainer()) {
            letters += drawnLetters(*static_cast<const RS_EntityContainer*>(entity));
        }
    }
    return letters;
}

// The width factor of each letter drawn, from the left.
std::vector<double> letterWidthFactors(const RS_EntityContainer& container) {
    std::vector<double> factors;
    for (const RS_Entity* entity : container) {
        if (entity->rtti() == RS2::EntityInsert) {
            const RS_Vector scale = static_cast<const RS_Insert*>(entity)->getScale();
            factors.push_back(scale.x / scale.y);
        }
        else if (entity->isContainer()) {
            const auto nested = letterWidthFactors(*static_cast<const RS_EntityContainer*>(entity));
            factors.insert(factors.end(), nested.begin(), nested.end());
        }
    }
    return factors;
}

// The lines of an MText, each one a container of its letters.
int lineCount(const RS_MText& mtext) {
    int lines = 0;
    for (const RS_Entity* entity : mtext) {
        if (entity->isContainer()) {
            ++lines;
        }
    }
    return lines;
}

// @p text is drawn the way @p expected is: the same letters in the same places.
void checkDrawnAs(const QString& text, const QString& expected) {
    INFO(text.toStdString() << " drawn as " << expected.toStdString());
    const RS_MText mtext(nullptr, textData(text));
    const RS_MText reference(nullptr, textData(expected));
    CHECK(drawnLetters(mtext) == drawnLetters(reference));
    CHECK(mtext.getUsedTextWidth() == Catch::Approx(reference.getUsedTextWidth()));
    CHECK(mtext.getMin().x == Catch::Approx(reference.getMin().x));
    CHECK(mtext.getMax().x == Catch::Approx(reference.getMax().x));
    CHECK(lineCount(mtext) == lineCount(reference));
}

void checkLetterWidths(const QString& text, const std::vector<double>& expected) {
    INFO(text.toStdString());
    const RS_MText mtext(nullptr, textData(text));
    const auto factors = letterWidthFactors(mtext);
    REQUIRE(factors.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        INFO("letter " << i);
        CHECK(factors[i] == Catch::Approx(expected[i]));
    }
}

} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText does not draw the format commands it does not apply", "[mtext][format]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    // alignment in the line; a leading one is the vertical alignment instead
    checkDrawnAs(R"(X\A1;Y)", "XY");
    checkDrawnAs(R"(X\A0;Y\A2;Z)", "XYZ");
    // tracking
    checkDrawnAs(R"(\T1.5;ABC)", "ABC");
    checkDrawnAs(R"(\T2x;AB)", "AB");
    // oblique angle
    checkDrawnAs(R"(\Q15;ABC)", "ABC");
    checkDrawnAs(R"(\Q-10.5;AB)", "AB");
    // height
    checkDrawnAs(R"(\H2.5;Big)", "Big");
    checkDrawnAs(R"(\H2x;Big)", "Big");
    // colour by index and by value
    checkDrawnAs(R"(\C1;Red)", "Red");
    checkDrawnAs(R"(\c16711680;Blue)", "Blue");
    // underline, overline and strike through, on and off
    checkDrawnAs(R"(\LUnder\l line)", "Under line");
    checkDrawnAs(R"(\OOver\o line)", "Over line");
    checkDrawnAs(R"(\KStrike\k out)", "Strike out");
    // the fonts of a file
    checkDrawnAs(R"(\fArial|b0|i0|c0|p34;Plain)", "Plain");
    checkDrawnAs(R"(\Fromans.shx;Plain)", "Plain");
    checkDrawnAs(R"(\fArial;x)", "x");
    // in groups, as a DXF file holds them
    checkDrawnAs(R"({\H2x;Big}small)", "Bigsmall");
    checkDrawnAs(R"({\fArial|b1|i0|c0|p34;Bold} {\C1;red})", "Bold red");
    checkDrawnAs(R"({\H0.7x;\C3;\T1.1;\Q12;\Lmixed\l})", "mixed");
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws an incomplete format command as text", "[mtext][format]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    // each is drawn as it is when its backslash is escaped
    for (const char* text : {R"(C:\Temp)", R"(\Home)", R"(\H;x)", R"(\H2)", R"(\Hx;)", R"(\T;)",
                             R"(\Q15x;)", R"(\Qa;)", R"(\A3;x)", R"(\A1x;)", R"(\C;x)", R"(\c1.5;)",
                             R"(\fArial)", R"(\fA\B;)", R"(\fA{x};)", R"(\F{name})",
                             R"(C:\files\x)"}) {
        const QString source = QString::fromUtf8(text);
        QString escaped = source;
        escaped.replace(QLatin1Char('\\'), QLatin1StringView(R"(\\)"));
        checkDrawnAs(source, escaped);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText starts a new line at a column break and at \\X", "[mtext][format]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    checkDrawnAs(R"(A\NB)", R"(A\PB)");
    checkDrawnAs(R"(12.5\Xmax)", R"(12.5\Pmax)");
    const RS_MText columns(nullptr, textData(R"(A\NB\NC)"));
    CHECK(lineCount(columns) == 3);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws \\~ as a space", "[mtext][format]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    checkDrawnAs(R"(A\~B)", "A B");
    checkLetterWidths(R"(\W0.5;A\~B)", {0.5, 0.5});
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws the letters that toPlainLine() reads", "[mtext][format]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    for (const char* text : {R"(\A1;Middle)", R"(X\A1;Y)", R"(\T1.5;\Q15;\H2x;\C1;\c255;ABC)",
                             R"({\fArial|b0|i0|c0|p34;\W0.8;Title} {\H2x;{\LU}V}W)",
                             R"(\LUnder\l\OOver\o\KStrike\k)", R"(\Fromans.shx;A\NB\XC)",
                             R"(\pxqc;{\C1;centred} \W2x;wide)", R"(C:\Temp\H;\Q15x;)"}) {
        const QString source = QString::fromUtf8(text);
        INFO(text);
        const RS_MText mtext(nullptr, textData(source));
        CHECK(drawnLetters(mtext) == RS_MText::toPlainLine(source).remove(QLatin1Char(' ')));
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("An MTEXT group of a DXF file ends the width factor in it", "[mtext][format][width][dxf]") {
    SourceFonts fonts;
    REQUIRE(RS_FONTLIST->requestFont("standard") != nullptr);

    // the text as RS_FilterDXFRW reads it from the file
    const auto fromFile = [](const char* text) {
        return RS_FilterDXFRW::toNativeString(QString::fromUtf8(text));
    };
    checkLetterWidths(fromFile(R"({\C1;\W0.8;A}B)"), {0.8, 1.0});
    checkLetterWidths(fromFile(R"({\fArial|b0|i0|c0|p34;\W0.5;AB}C)"), {0.5, 0.5, 1.0});
    checkLetterWidths(fromFile(R"({\H2x;\W0.5;{\LU}V}W)"), {0.5, 0.5, 1.0});
    checkLetterWidths(fromFile(R"(A{\H0.7x;\W2;\S1^ 2;}B)"), {1.0, 2.0, 2.0, 1.0});
}
