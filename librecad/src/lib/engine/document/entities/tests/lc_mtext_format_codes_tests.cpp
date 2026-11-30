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

// The MTEXT formatting commands in RS_MText: the width factor "\W" is
// applied; height, tracking, oblique angle, colour, alignment in the line,
// underline, overline, strike through and the fonts of a file are not applied
// yet, and not drawn either. A group "{...}" ends what is set inside it.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QString>

#include <cmath>
#include <vector>

#include "lc_filtertestsupport.h"
#include "lc_sourcefonts.h"
#include "rs_filterdxfrw.h"
#include "rs_insert.h"
#include "rs_modification.h"
#include "rs_mtext.h"

namespace {

// The fonts of the source tree, with the log kept to warnings.
struct Fonts {
    bool m_settings = lc::test::ensureSettings();
    lc::test::QuietLog m_quiet;
    lc::test::SourceFonts m_fonts;
};

RS_MTextData textData(const QString& text) {
    return RS_MTextData(RS_Vector(0.0, 0.0), 9.0, 0.0, RS_MTextData::VATop,
                        RS_MTextData::HALeft, RS_MTextData::LeftToRight,
                        RS_MTextData::Exact, 1.0, text, "standard", 0.0,
                        RS2::Update);
}

double textWidth(const QString& text) {
    return RS_MText(nullptr, textData(text)).getUsedTextWidth();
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

// The width factor of each letter drawn, from the left, stacks included: the
// horizontal scale of its insert over the vertical one.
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

void checkLetterWidths(const QString& text, const std::vector<double>& expected) {
    INFO(text.toStdString());
    const auto factors = letterWidthFactors(RS_MText(nullptr, textData(text)));
    REQUIRE(factors.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        INFO("letter " << i);
        CHECK(factors[i] == Catch::Approx(expected[i]));
    }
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
    CHECK(mtext.getMin().y == Catch::Approx(reference.getMin().y));
}

} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText applies the \\W width factor", "[mtext][format][width]") {
    const Fonts fonts;
    const double plain = textWidth("AB CD");
    REQUIRE(plain > 0.0);

    CHECK(textWidth("\\W1;AB CD") == Catch::Approx(plain));
    CHECK(textWidth("\\W2;AB CD") == Catch::Approx(2.0 * plain));
    CHECK(textWidth("\\W0.5;AB CD") == Catch::Approx(0.5 * plain));
    // relative to the current factor
    CHECK(textWidth("\\W2;\\W0.5x;AB CD") == Catch::Approx(plain));
    // a command that sets no width leaves it as it was
    CHECK(textWidth("\\W0;AB CD") == Catch::Approx(plain));
    CHECK(textWidth("\\W-2;AB CD") == Catch::Approx(plain));
    CHECK(textWidth("\\W2;\\W0x;AB CD") == Catch::Approx(2.0 * plain));
    // a tab of a right-to-left line is as wide as its spaces
    const auto rightToLeft = [](const QString& text) {
        auto data = textData(text);
        data.drawingDirection = RS_MTextData::RightToLeft;
        return RS_MText(nullptr, data).getUsedTextWidth();
    };
    CHECK(rightToLeft("\\W0.5;A\tB") == Catch::Approx(0.5 * rightToLeft("A\tB")));
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText ends a \\W and a font with the group they are in", "[mtext][format][width]") {
    const Fonts fonts;
    // raw braces scope formatting and do not become glyphs
    checkLetterWidths("{\\W0.5;AB}CD", {0.5, 0.5, 1.0, 1.0});
    checkLetterWidths("\\W0.5;{AB}CD", {0.5, 0.5, 0.5, 0.5});
    checkLetterWidths("{{\\W0.5;A}\\W2;B}C", {0.5, 2.0, 1.0});
    // "\}" is a brace of the text: it closes no group
    checkLetterWidths("{\\W0.5;A\\}B}C", {0.5, 0.5, 0.5, 1.0});
    // an unmatched closing brace is ignored, and a new line keeps the width
    checkLetterWidths("\\W0.5;A}B", {0.5, 0.5});
    checkLetterWidths("\\W0.5;A\\PB", {0.5, 0.5});

    // the font of "\f{...}" ends with its group as well
    const double grouped = textWidth("{\\f{romant}W}W");
    CHECK(grouped == Catch::Approx(textWidth("\\f{romant}W\\f{standard}W")));
    CHECK(grouped != Catch::Approx(textWidth("\\f{romant}WW")));
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws a stack at the width factor", "[mtext][format][width]") {
    const Fonts fonts;
    const double stack = textWidth("\\S1^2;");
    REQUIRE(stack > 0.0);

    checkLetterWidths("\\W0.5;\\S1^2;", {0.5, 0.5});
    CHECK(textWidth("\\W2;\\S1^2;") == Catch::Approx(2.0 * stack));
    // the parts get the factor itself, not a rounded one
    CHECK(textWidth("\\W0.0000001;\\S1^2;") == Catch::Approx(0.0000001 * stack));
    for (const double factor : {0.741473, 0.8, 1.0 / 3.0, 0.0000001, 123.456}) {
        const QString command = RS_MText::widthFactorCommand(factor);
        INFO(command.toStdString());
        CHECK_FALSE(command.contains(QLatin1Char('e')));
        CHECK(command.mid(2, command.size() - 3).toDouble() == factor);
    }
    CHECK(RS_MText::widthFactorCommand(1.0).isEmpty());
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("Exploding \\W text into letters keeps their width and their glyphs", "[mtext][format][width]") {
    const Fonts fonts;
    // the letters "\" and "{" are codes when they stand alone; a turned text
    // keeps the factor as it was written
    auto data = textData("\\W0.8;A\\\\\\{");
    data.angle = M_PI / 6.0;
    RS_MText mtext(nullptr, data);
    REQUIRE(drawnLetters(mtext) == "A\\{");
    LC_DocumentModificationBatch ctx;
    REQUIRE(RS_Modification::explodeTextIntoLetters({&mtext}, ctx));
    QString letters;
    for (const RS_Entity* entity : std::as_const(ctx.entitiesToAdd)) {
        const auto* letter = dynamic_cast<const RS_MText*>(entity);
        REQUIRE(letter != nullptr);
        CHECK(letter->getText().startsWith("\\W0.8;"));
        letters += drawnLetters(*letter);
        const auto factors = letterWidthFactors(*letter);
        REQUIRE(factors.size() == 1);
        CHECK(factors.front() == Catch::Approx(0.8));
    }
    CHECK(letters == "A\\{");
    qDeleteAll(ctx.entitiesToAdd);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText does not draw the format commands it does not apply", "[mtext][format]") {
    const Fonts fonts;
    // alignment in the line; a leading one is the vertical alignment instead
    checkDrawnAs(R"(X\A1;Y)", "XY");
    // tracking, oblique angle, height, colour by index and by value
    checkDrawnAs(R"(\T1.5;A\T2x;B)", "AB");
    checkDrawnAs(R"(\Q15;A\Q-10.5;B)", "AB");
    checkDrawnAs(R"(\H2.5;A\H2x;B)", "AB");
    checkDrawnAs(R"(\C1;A\c16711680;B)", "AB");
    // underline, overline and strike through, on and off
    checkDrawnAs(R"(\LUnder\l \OOver\o \KStrike\k)", "Under Over Strike");
    // the fonts of a file
    checkDrawnAs(R"(\fArial|b0|i0|c0|p34;A\Fromans.shx;B)", "AB");
    // as a DXF file holds them
    checkDrawnAs(R"({\fArial|b1|i0|c0|p34;Bold} {\H0.7x;\C3;\T1.1;\Q12;\Lmixed\l})", "Bold mixed");
    // a nonbreaking space has the same width and glyphs as a regular space
    checkDrawnAs(R"(A\~B)", "A B");
    // a column break and the part below a dimension line start a new line
    checkDrawnAs(R"(A\NB\XC)", R"(A\PB\PC)");
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws an incomplete format command as text", "[mtext][format]") {
    const Fonts fonts;
    // each is drawn as it is when its backslash is escaped
    for (const char* text : {R"(C:\Temp)", R"(\Home)", R"(\H;x)", R"(\H2)", R"(\Q15x;)", R"(\A3;x)",
                             R"(\A1x;)", R"(\C;x)", R"(\c1.5;)", R"(\fArial)", R"(\fA\B;)", R"(\F{name})",
                             R"(C:\files\x)", R"(\Work)", R"(\W;ork)", R"(\W0.5ork)", R"(12.5\f)"}) {
        const QString source = QString::fromUtf8(text);
        QString escaped = source;
        escaped.replace(QLatin1Char('\\'), QLatin1StringView(R"(\\)"));
        checkDrawnAs(source, escaped);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_MText draws the letters that toPlainLine() reads", "[mtext][format]") {
    const Fonts fonts;
    for (const char* text : {R"(\A1;Middle)", R"(\T1.5;\Q15;\H2x;\C1;\c255;ABC)",
                             R"({\fArial|b0|i0|c0|p34;\W0.8;Title} {\H2x;{\LU}V}W)",
                             R"(\LUnder\l\OOver\o\KStrike\k)", R"(\Fromans.shx;A\NB\XC)",
                             R"(\pxqc;{\C1;centred} \W2x;wide)", R"(C:\Temp\H;\Q15x;)"}) {
        const QString source = QString::fromUtf8(text);
        INFO(text);
        CHECK(drawnLetters(RS_MText(nullptr, textData(source))) ==
              RS_MText::toPlainLine(source).remove(QLatin1Char(' ')));
    }
    // a line break is a space there
    CHECK(RS_MText::toPlainLine(R"(12.5\Xmax\Nmin)") == "12.5 max min");
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("An MTEXT group of a DXF file ends the width factor in it", "[mtext][format][width][dxf]") {
    const Fonts fonts;
    // the text as RS_FilterDXFRW reads it from the file
    const auto fromFile = [](const char* text) {
        return RS_FilterDXFRW::toNativeString(QString::fromUtf8(text));
    };
    checkLetterWidths(fromFile(R"({\C1;\W0.8;A}B)"), {0.8, 1.0});
    checkLetterWidths(fromFile(R"({\fArial|b0|i0|c0|p34;\W0.5;AB}C)"), {0.5, 0.5, 1.0});
    checkLetterWidths(fromFile(R"({\H2x;\W0.5;{\LU}V}W)"), {0.5, 0.5, 1.0});
    checkLetterWidths(fromFile(R"(A{\H0.7x;\W2;\S1^ 2;}B)"), {1.0, 2.0, 2.0, 1.0});
}
