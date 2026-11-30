// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreCAD.org
// Copyright (C) 2026 Dongxu Li

// MText indentation and drawing direction regressions. Compare glyph
// positions to a control so no glyph outlines need to be copied here.

#include <algorithm>
#include <cmath>
#include <vector>

#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <QtWidgets>

#include "qg_dlgmtext.h"
#include "rs_debug.h"
#include "rs_filterdxfrw.h"
#include "rs_font.h"
#include "rs_fontlist.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_mtext.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {

struct InkSpan {
    QString name;
    double left = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double originX = 0.0;
};

RS_MTextData textData(const QString& text, RS_MTextData::HAlign halign = RS_MTextData::HALeft,
                      RS_MTextData::MTextDrawingDirection direction = RS_MTextData::LeftToRight,
                      double height = 9.0, RS_MTextData::VAlign valign = RS_MTextData::VATop)
{
    return {RS_Vector(0.0, 0.0), height, 100.0, valign, halign, direction, RS_MTextData::Exact,
            1.0, text, "standard", 0.0, RS2::Update};
}

// What one line of the text draws, in drawing order.
std::vector<InkSpan> inkOf(RS_MText& text, int index = 0)
{
    std::vector<InkSpan> spans;
    auto* line = dynamic_cast<RS_EntityContainer*>(text.entityAt(index));
    if (line == nullptr)
        return spans;
    for (RS_Entity* entity : *line) {
        const auto* letter = dynamic_cast<RS_Insert*>(entity);
        const QString name = letter ? letter->getName() : QStringLiteral("<stack>");
        const double originX = letter ? letter->getInsertionPoint().x : 0.0;
        spans.push_back({name, entity->getMin().x, entity->getMax().x, entity->getMin().y, originX});
    }
    return spans;
}

bool near(double a, double b, double tolerance = 1e-9)
{
    return std::abs(a - b) <= tolerance;
}

// True if a line draws what a line of control draws, dx further right.
bool sameInk(RS_MText& text, RS_MText& control, double dx = 0.0, int index = 0)
{
    const auto ink = inkOf(text, index);
    const auto expected = inkOf(control, index);
    if (ink.empty() || ink.size() != expected.size())
        return false;
    for (std::size_t i = 0; i < ink.size(); ++i) {
        if (ink[i].name != expected[i].name || !near(ink[i].left, expected[i].left + dx)
            || !near(ink[i].right, expected[i].right + dx) || !near(ink[i].bottom, expected[i].bottom))
            return false;
    }
    return true;
}

double wordSpacing(double height = 9.0)
{
    return RS_FONTLIST->requestFont("standard")->getWordSpacing() * height / 9.0;
}

} // namespace

class LC_MTextIndentationTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Settings are only read, under a name of their own.
        QCoreApplication::setOrganizationName("LibreCAD-MTextIndentationTests");
        QCoreApplication::setApplicationName("layout");
        QCoreApplication::setApplicationVersion("2.2.1");
        RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
        RS_SETTINGS->init(qApp->organizationName(), qApp->applicationName());
        RS_SYSTEM->init("LibreCAD", "2.2.1", "librecad", QString(LIBRECAD_TEST_SOURCE_DIR) + "/unix");
        RS_FONTLIST->init();
        // The build puts the font where an application that is run in place looks for it.
        QVERIFY2(RS_FONTLIST->requestFont("standard") != nullptr,
                 "resources/fonts/standard.lff is expected next to the test");
    }

    void leadingSpacesIndentALeftAlignedLine()
    {
        for (const double height : {9.0, 2.5}) {
            RS_MText control(nullptr, textData("ABC", RS_MTextData::HALeft, RS_MTextData::LeftToRight, height));
            QVERIFY(near(control.getMin().x, 0.0));
            for (const int count : {1, 4}) {
                const double indentation = count * wordSpacing(height);
                RS_MText indented(nullptr, textData(QString(count, ' ') + "ABC", RS_MTextData::HALeft,
                                                    RS_MTextData::LeftToRight, height));
                QVERIFY(sameInk(indented, control, indentation));
                QVERIFY(near(indented.getMin().x, indentation));
                // The width counts from the insertion point: it is what a file declares.
                QVERIFY(near(indented.getUsedTextWidth(), control.getUsedTextWidth() + indentation));
                QCOMPARE(indented.getUsedTextHeight(), control.getUsedTextHeight());
                QCOMPARE(indented.getText(), QString(count, ' ') + "ABC");
            }
        }
        for (const auto valign : {RS_MTextData::VATop, RS_MTextData::VAMiddle, RS_MTextData::VABottom}) {
            RS_MText control(nullptr, textData("ABC", RS_MTextData::HALeft, RS_MTextData::LeftToRight, 9.0, valign));
            RS_MText indented(nullptr, textData("    ABC", RS_MTextData::HALeft, RS_MTextData::LeftToRight, 9.0, valign));
            QVERIFY(sameInk(indented, control, 4 * wordSpacing()));
        }
    }

    void indentationBelongsToOneLineAndToItsLeadingSpaces()
    {
        RS_MText control(nullptr, textData("ABC\nDEF"));
        for (const QString& lineBreak : {QStringLiteral("\n"), QStringLiteral("\\P")}) {
            RS_MText text(nullptr, textData("ABC" + lineBreak + "    DEF"));
            QCOMPARE(text.count(), 2u);
            QVERIFY(sameInk(text, control, 0.0, 0));
            QVERIFY(sameInk(text, control, 4 * wordSpacing(), 1));
        }
        RS_MText plain(nullptr, textData("ABC"));
        RS_MText trailing(nullptr, textData("ABC    "));
        QVERIFY(sameInk(trailing, plain));
        QVERIFY(near(trailing.getUsedTextWidth(), plain.getUsedTextWidth()));
        RS_MText words(nullptr, textData("A B"));
        RS_MText wider(nullptr, textData("  A   B"));
        QCOMPARE(inkOf(wider).size(), std::size_t(2));
        QVERIFY(near(inkOf(wider)[0].left, inkOf(words)[0].left + 2 * wordSpacing()));
        QVERIFY(near(inkOf(wider)[1].left, inkOf(words)[1].left + 4 * wordSpacing()));
    }

    void otherAlignmentsAndRightToLeftTextStayWhereTheyAre()
    {
        for (const auto halign : {RS_MTextData::HACenter, RS_MTextData::HARight}) {
            RS_MText plain(nullptr, textData("ABC", halign));
            RS_MText blanks(nullptr, textData("    ABC  ", halign));
            QVERIFY(sameInk(blanks, plain));
            QVERIFY(near(blanks.getUsedTextWidth(), plain.getUsedTextWidth()));
        }
        RS_MText plain(nullptr, textData("ABC", RS_MTextData::HALeft, RS_MTextData::RightToLeft));
        for (const QString& content : {QStringLiteral("    ABC"), QStringLiteral("ABC    "), QStringLiteral("  ABC  ")}) {
            RS_MText blanks(nullptr, textData(content, RS_MTextData::HALeft, RS_MTextData::RightToLeft));
            QVERIFY2(sameInk(blanks, plain), qPrintable(content));
            QVERIFY(near(blanks.getUsedTextWidth(), plain.getUsedTextWidth()));
        }
    }

    void rightToLeftParagraphKeepsLeftToRightRuns()
    {
        for (const QString& content : {QStringLiteral("Pump P-101"), QStringLiteral("Pump (P-101)")}) {
            auto data = textData(content);
            RS_MText control(nullptr, data);
            data.drawingDirection = RS_MTextData::RightToLeft;
            RS_MText rtl(nullptr, data);
            QVERIFY2(sameInk(rtl, control), qPrintable(content));
            QCOMPARE(rtl.getText(), content);
        }

        auto data = textData(QStringLiteral("\u05d0\u05d1 P-101."), RS_MTextData::HALeft, RS_MTextData::RightToLeft);
        data.style = "unicode";
        RS_MText mixed(nullptr, data);
        auto ink = inkOf(mixed);
        std::sort(ink.begin(), ink.end(),
            [](const InkSpan& a, const InkSpan& b) { return a.left < b.left; });
        QString visualOrder;
        for (const auto& glyph : ink)
            visualOrder += glyph.name;
        QCOMPARE(visualOrder, QStringLiteral(".P-101\u05d1\u05d0"));
    }

    void thaiMarksStayWithTheirBaseInRightToLeftParagraph()
    {
        // A Thai base, a combining vowel, a tone mark and the next base.
        auto data = textData(QStringLiteral("\u0e1b\u0e31\u0e4a\u0e21"), RS_MTextData::HALeft, RS_MTextData::RightToLeft);
        data.style = "unicode";
        RS_MText marked(nullptr, data);
        const auto ink = inkOf(marked);
        QCOMPARE(ink.size(), std::size_t(4));
        for (int i = 0; i < data.text.size(); ++i)
            QCOMPARE(ink[i].name, data.text.mid(i, 1));
        QVERIFY(near(ink[1].originX, ink[0].originX));
        QVERIFY(near(ink[2].originX, ink[0].originX));
        QVERIFY(ink[3].originX > ink[0].originX);

        data.text = QStringLiteral("\u0e1b\u0e21");
        RS_MText unmarked(nullptr, data);
        const auto control = inkOf(unmarked);
        QCOMPARE(control.size(), std::size_t(2));
        QVERIFY(near(ink[3].originX - ink[0].originX, control[1].originX - control[0].originX));
    }

    void dialogPreservesDrawingDirectionUntilExplicitlyChanged()
    {
        const QString content = QStringLiteral("Pump P-101\n\u0e1b\u0e31\u0e4a\u0e21\u0e19\u0e49\u0e33 1");
        for (const auto direction : {RS_MTextData::ByStyle, RS_MTextData::TopToBottom}) {
            RS_MText text(nullptr, textData(content, RS_MTextData::HALeft, direction));
            QG_DlgMText dialog;
            dialog.setText(text, false);

            QVERIFY(dialog.rbLeftToRight->isChecked());
            QCOMPARE(text.getDrawingDirection(), direction);
            dialog.updateText();
            QCOMPARE(text.getDrawingDirection(), direction);
            QCOMPARE(text.getText(), content);

            dialog.rbRightToLeft->click();
            QCOMPARE(dialog.teText->layoutDirection(), Qt::RightToLeft);
            QCOMPARE(dialog.teText->toPlainText(), content);
            QCOMPARE(text.getDrawingDirection(), direction);
            dialog.updateText();
            QCOMPARE(text.getDrawingDirection(), RS_MTextData::RightToLeft);
            QCOMPARE(text.getText(), content);

            dialog.setText(text, false);
            QVERIFY(dialog.rbRightToLeft->isChecked());
            QCOMPARE(dialog.teText->toPlainText(), content);
        }
    }

    void dxfRoundTripPreservesDirectionAndLogicalText()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString content = QStringLiteral("Pump P-101");
        const QRegularExpression marker(QStringLiteral("(?m)^1001\nLibreCad\n1071\n *([0-9]+) *$"));

        for (const auto direction : {RS_MTextData::ByStyle, RS_MTextData::RightToLeft}) {
            const QString path = directory.filePath(QStringLiteral("%1.dxf").arg(direction));
            RS_Graphic graphic;
            graphic.newDoc();
            auto* text = new RS_MText(&graphic, textData(content, RS_MTextData::HALeft, direction));
            text->setLayerToActive();
            graphic.addEntity(text);
            QVERIFY(RS_FilterDXFRW().fileExport(graphic, path, RS2::FormatDXFRW));

            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
            const auto match = marker.match(QString::fromLatin1(file.readAll()));
            if (direction == RS_MTextData::RightToLeft)
                QCOMPARE(match.captured(1), QStringLiteral("2"));
            else
                QVERIFY(!match.hasMatch());

            RS_Graphic reopened;
            reopened.newDoc();
            QVERIFY(RS_FilterDXFRW().fileImport(reopened, path, RS2::FormatDXFRW));
            const auto* restored = dynamic_cast<RS_MText*>(reopened.entityAt(0));
            QVERIFY(restored != nullptr);
            QCOMPARE(restored->getDrawingDirection(), direction);
            QCOMPARE(restored->getText(), content);
        }
    }

    void stackedTextMakesRoomForASpaceInFrontOfAPart()
    {
        // A part is drawn at height 4 in the frame of the line.
        const double indentation = wordSpacing(4.0);
        RS_MText plain(nullptr, textData("X\\S1^2;Y"));
        RS_MText blank(nullptr, textData("X\\S 1^ 2;Y"));
        const auto plainInk = inkOf(plain); // X, numerator, denominator, Y
        const auto blankInk = inkOf(blank);
        QCOMPARE(plainInk.size(), std::size_t(4));
        QCOMPARE(blankInk.size(), std::size_t(4));
        QVERIFY(near(blankInk[1].left, plainInk[1].left + indentation));
        // The space after "^" belongs to the divider.
        QVERIFY(near(blankInk[2].left, plainInk[2].left));
        // What follows keeps its distance from the part that reaches furthest.
        QVERIFY(near(blankInk[3].left - blankInk[1].right, plainInk[3].left - plainInk[2].right));
        QVERIFY(blankInk[1].right < blankInk[3].left);
    }
};

QTEST_MAIN(LC_MTextIndentationTests)
#include "mtext_indentation_tests.moc"
