/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD.org
** Copyright (C) 2026 Dongxu Li (github.com/dxli)
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License
** as published by the Free Software Foundation; either version 2
** of the License, or (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
**
****************************************************************************/

// LC_LineTypeList seeds the 35 built-in linetypes from
// LC_LineTypeNames::builtinMetrics(), the table that also drives the head of
// RS_FilterDXFRW::writeLTypes(). These tests pin the seed, the table (the
// group 40 literal of each old writeLType() call, not a re-sum), find() by
// folded key, the twin rule of add(), and that the list owns its entries.

#include <cstring>
#include <iterator>
#include <set>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "lc_filtertestsupport.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "rs.h"
#include "rs_graphic.h"

namespace {

// The 35 writeLType() calls at the head of writeLTypes() as of 86d2c9325
// (rs_filterdxfrw.cpp:19100-19169), in call order: name, group 73 and the
// group 40 literal. dxf_roundtrip_tests.cpp pins the same rows through the
// writer; this file pins the table they now come from.
struct HeadRow {
    RS2::LineType type;
    const char* name;
    int size;
    double length;
};

const HeadRow kHeadRows[] = {
    {RS2::SolidLine, "CONTINUOUS", 0, 0.0},
    {RS2::LineByLayer, "ByLayer", 0, 0.0},
    {RS2::LineByBlock, "ByBlock", 0, 0.0},
    {RS2::DotLine, "DOT", 2, 6.35},
    {RS2::DotLineTiny, "DOTTINY", 2, 0.9525},
    {RS2::DotLine2, "DOT2", 2, 3.175},
    {RS2::DotLineX2, "DOTX2", 2, 12.7},
    {RS2::DashLine, "DASHED", 2, 19.05},
    {RS2::DashLineTiny, "DASHEDTINY", 2, 2.8575},
    {RS2::DashLine2, "DASHED2", 2, 9.525},
    {RS2::DashLineX2, "DASHEDX2", 2, 38.1},
    {RS2::HiddenLine, "HIDDEN", 2, 9.525},
    {RS2::HiddenLineTiny, "HIDDENTINY", 2, 1.42875},
    {RS2::HiddenLine2, "HIDDEN2", 2, 4.7625},
    {RS2::HiddenLineX2, "HIDDENX2", 2, 19.05},
    {RS2::DashDotLine, "DASHDOT", 4, 25.4},
    {RS2::DashDotLineTiny, "DASHDOTTINY", 4, 3.81},
    {RS2::DashDotLine2, "DASHDOT2", 4, 12.7},
    {RS2::DashDotLineX2, "DASHDOTX2", 4, 50.8},
    {RS2::DivideLine, "DIVIDE", 6, 31.75},
    {RS2::DivideLineTiny, "DIVIDETINY", 6, 4.7625},
    {RS2::DivideLine2, "DIVIDE2", 6, 15.875},
    {RS2::DivideLineX2, "DIVIDEX2", 6, 63.5},
    {RS2::BorderLine, "BORDER", 6, 44.45},
    {RS2::BorderLineTiny, "BORDERTINY", 6, 6.6675},
    {RS2::BorderLine2, "BORDER2", 6, 22.225},
    {RS2::BorderLineX2, "BORDERX2", 6, 88.9},
    {RS2::CenterLine, "CENTER", 4, 50.8},
    {RS2::CenterLineTiny, "CENTERTINY", 4, 7.62},
    {RS2::CenterLine2, "CENTER2", 4, 28.575},
    {RS2::CenterLineX2, "CENTERX2", 4, 101.6},
    {RS2::PhantomLine, "PHANTOM", 6, 63.5},
    {RS2::PhantomLineTiny, "PHANTOMTINY", 6, 9.525},
    {RS2::PhantomLine2, "PHANTOM2", 6, 31.75},
    {RS2::PhantomLineX2, "PHANTOMX2", 6, 127.0},
};

bool sameBits(double a, double b) {
    return std::memcmp(&a, &b, sizeof(double)) == 0;
}

// Counts live instances so a test can tell whether the list freed an entry.
// Like every entry these tests add, it stands for an archived LTYPE record.
class CountedLineType final : public LC_LineType {
public:
    CountedLineType(const QString& name, int& liveCount)
        : LC_LineType(name), m_liveCount{liveCount} {
        hasImportedRecord = true;
        ++m_liveCount;
    }
    ~CountedLineType() override { --m_liveCount; }

private:
    int& m_liveCount;
};

// An entry as the import will make it from an archived LTYPE record.
LC_LineType* makeRecord(const QString& name, std::vector<double> pattern,
                        const QString& description = QString()) {
    auto* entry = new LC_LineType(name);
    entry->description = description;
    entry->pattern = std::move(pattern);
    entry->hasImportedRecord = true;
    return entry;
}

} // namespace

TEST_CASE("LC_LineTypeList seeds the 35 built-ins in writeLTypes() order",
          "[linetype][list][seed]") {
    LC_LineTypeList list;
    REQUIRE(list.count() == 35);
    CHECK(list.at(0)->name == "CONTINUOUS");
    CHECK(list.at(1)->name == "ByLayer");
    CHECK(list.at(2)->name == "ByBlock");
    CHECK(list.at(34)->name == "PHANTOMX2");

    const auto& rows = LC_LineTypeNames::builtinMetrics();
    REQUIRE(rows.size() == list.count());
    for (unsigned i = 0; i < list.count(); ++i) {
        const LC_LineType* entry = list.at(i);
        REQUIRE(entry != nullptr);
        INFO("entry " << i << " " << entry->name.toStdString());
        CHECK(entry->name == LC_LineTypeNames::lineTypeToName(rows[i].type));
        CHECK(entry->description == QString::fromUtf8(rows[i].description));
        CHECK(entry->pattern == rows[i].pattern);
        CHECK(entry->origin == LC_LineType::Origin::BuiltIn);
        CHECK_FALSE(entry->hasImportedRecord);
        CHECK(entry->key() == LC_LineTypeNames::foldName(entry->name));
    }
    CHECK_FALSE(list.isModified());
}

TEST_CASE("LC_LineTypeNames::builtinMetrics lists the 35 rows of writeLTypes()' head",
          "[linetype][metrics]") {
    const auto& rows = LC_LineTypeNames::builtinMetrics();
    REQUIRE(rows.size() == std::size(kHeadRows));

    std::set<QString> names;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const HeadRow& head = kHeadRows[i];
        const QString name = LC_LineTypeNames::lineTypeToName(rows[i].type);
        INFO("row " << i << " " << head.name);
        CHECK(rows[i].type == head.type);
        CHECK(name == head.name);
        CHECK_FALSE(name.isEmpty());
        CHECK(names.insert(name).second);
        CHECK(rows[i].description != nullptr);
        CHECK(rows[i].pattern.size() == static_cast<std::size_t>(head.size));
        // The double the old call passed, which a DWG stores as is.
        CHECK(sameBits(rows[i].length, head.length));
    }

    // The three rows without dashes are written whole from an imported record
    // (writeLType()'s `ltype = *source`); they were "Solid line", "" and "".
    CHECK(QString::fromUtf8(rows[0].description) == "Solid line");
    CHECK(QString::fromUtf8(rows[1].description).isEmpty());
    CHECK(QString::fromUtf8(rows[2].description).isEmpty());
    for (std::size_t i = 0; i < 3; ++i) {
        INFO("row " << i);
        CHECK(rows[i].pattern.empty());
        CHECK(rows[i].length == 0.0);
    }
    // Every other row has dashes: the walk's family lookup needs them.
    for (std::size_t i = 3; i < rows.size(); ++i) {
        INFO("row " << i);
        CHECK_FALSE(rows[i].pattern.empty());
        CHECK(rows[i].length > 0.0);
    }
}

TEST_CASE("LC_LineTypeList::namesOutsideR12 lists the names an R12 symbol table cannot hold",
          "[linetype][list][name]") {
    LC_LineTypeList list;
    CHECK(list.namesOutsideR12().isEmpty());

    REQUIRE(list.add(makeRecord(QStringLiteral("VENDOR_TAB"), {10.0, -5.0})) != nullptr);
    REQUIRE(list.add(makeRecord(QStringLiteral("Vendor tab"), {2.0, -2.0})) != nullptr);
    const QString tooLong(40, QChar(u'A'));
    REQUIRE(list.add(makeRecord(tooLong, {1.0, -1.0})) != nullptr);

    const QStringList names = list.namesOutsideR12();
    REQUIRE(names.size() == 2);
    CHECK(names[0] == QStringLiteral("Vendor tab"));
    CHECK(names[1] == tooLong);
}

TEST_CASE("LC_LineTypeList::find resolves a name by its folded key",
          "[linetype][list][fold]") {
    LC_LineTypeList list;
    LC_LineType* dashed = list.find(QStringLiteral("DASHED"));
    REQUIRE(dashed != nullptr);
    CHECK(dashed == list.at(7));

    // ASCII case and blanks around the name do not make another name: the
    // pen trims, LC_LineTypeNames::foldName folds a-z.
    CHECK(list.find(QStringLiteral("dashed")) == dashed);
    CHECK(list.find(QStringLiteral(" Dashed ")) == dashed);
    CHECK(list.find(QStringLiteral("DASHED2")) != dashed);
    CHECK(list.find(QStringLiteral("DASHED2")) != nullptr);
    CHECK(list.find(QStringLiteral("BYLAYER")) == list.at(1));
    CHECK(list.find(QStringLiteral("bylayer")) == list.at(1));
    CHECK(list.find(QStringLiteral("NO_SUCH")) == nullptr);
    CHECK(list.find(QString()) == nullptr);

    // NFC and NFD spellings of one name fold alike.
    const QString nfc = QString::fromUtf16(u"\u00D6lfarbe");
    const QString nfd = QString::fromUtf16(u"O\u0308lfarbe");
    REQUIRE(nfc != nfd);
    LC_LineType* custom = list.add(makeRecord(nfc, {5.0, -2.5}));
    REQUIRE(custom != nullptr);
    CHECK(list.count() == 36);
    CHECK(list.find(nfd) == custom);
    CHECK(list.find(QString::fromUtf16(u"\u00D6LFARBE")) == custom);
    CHECK(custom->key() == LC_LineTypeNames::foldName(nfd));
    // foldName folds a-z only (rs_pen folds the same way), so a lower-case
    // O-umlaut is another key.
    CHECK(list.find(QString::fromUtf16(u"\u00F6lfarbe")) == nullptr);
}

TEST_CASE("LC_LineTypeList::add keeps one entry per key: unpadded, then byte order, then the later one",
          "[linetype][list][twin]") {
    // The archive's own order (std::map<std::string, DRW_LType>, overwritten
    // on a repeated name), applied to each pair so arrival order is moot.
    struct Twin {
        QString name;
        double dash;
    };
    const auto check = [](const Twin& first, const Twin& second,
                          const Twin& winner) {
        LC_LineTypeList list;
        LC_LineType* survivor = list.add(
            makeRecord(first.name, {first.dash, -first.dash},
                       QString::number(first.dash)));
        REQUIRE(survivor != nullptr);
        CHECK(list.add(makeRecord(second.name, {second.dash, -second.dash},
                                  QString::number(second.dash))) == survivor);
        CHECK(list.count() == 36);
        // Spelling, dashes and description move as one unit.
        CHECK(survivor->name == winner.name);
        CHECK(survivor->pattern ==
              std::vector<double>{winner.dash, -winner.dash});
        CHECK(survivor->description == QString::number(winner.dash));
        CHECK(survivor->origin == LC_LineType::Origin::Imported);
        CHECK(survivor->hasImportedRecord);
        CHECK(list.find(QStringLiteral("vendor")) == survivor);
    };
    const Twin upper{QStringLiteral("VENDOR"), 2.0};
    const Twin mixed{QStringLiteral("Vendor"), 1.0};
    const Twin padded{QStringLiteral(" VENDOR"), 3.0};
    const Twin padded2{QStringLiteral("  vendor"), 4.0};
    const Twin upperAgain{QStringLiteral("VENDOR"), 5.0};

    SECTION("case-only twins: the byte-order-first spelling, either way") {
        check(mixed, upper, upper);
        check(upper, mixed, upper);
    }
    SECTION("a padded spelling loses to an unpadded one even when its bytes sort first") {
        check(padded, upper, upper);
        check(upper, padded, upper);
    }
    SECTION("two padded spellings: byte order") {
        check(padded, padded2, padded2);
        check(padded2, padded, padded2);
    }
    SECTION("the same spelling twice: the later record, as the archive overwrites") {
        check(upper, upperAgain, upperAgain);
    }
}

TEST_CASE("LC_LineTypeList::add on a built-in: dashes replace the seed, a name-only record keeps it",
          "[linetype][list][twin]") {
    LC_LineTypeList list;
    LC_LineType* seed = list.find(QStringLiteral("DASHED"));
    REQUIRE(seed != nullptr);
    const std::vector<double> literal = seed->pattern;
    const QString description = seed->description;
    REQUIRE(literal == std::vector<double>{12.7, -6.35});

    SECTION("a record with dashes replaces the seed's dashes and description") {
        CHECK(list.add(makeRecord(QStringLiteral("DASHED"), {64.0, -32.0},
                                  QStringLiteral("File dashed"))) == seed);
        CHECK(list.count() == 35);
        CHECK(seed->name == "DASHED");
        CHECK(seed->pattern == std::vector<double>{64.0, -32.0});
        CHECK(seed->description == "File dashed");
        CHECK(seed->origin == LC_LineType::Origin::BuiltIn);
        CHECK(seed->hasImportedRecord);
    }
    SECTION("a record without dashes names the built-in but does not erase it") {
        // What writeLType() does with such a record: keeps the literal dashes.
        CHECK(list.add(makeRecord(QStringLiteral("DASHED"), {})) == seed);
        CHECK(list.count() == 35);
        CHECK(seed->pattern == literal);
        CHECK(seed->description == description);
        CHECK(seed->origin == LC_LineType::Origin::BuiltIn);
        CHECK(seed->hasImportedRecord);
    }
    SECTION("a record without dashes under another spelling takes the spelling, not the dashes") {
        // writeLType() writes such a record under its own name with the
        // literal dashes; the entry shows the same.
        CHECK(list.add(makeRecord(QStringLiteral("Dashed"), {})) == seed);
        CHECK(seed->name == "Dashed");
        CHECK(seed->pattern == literal);
        CHECK(seed->description == description);
        CHECK(list.find(QStringLiteral("DASHED")) == seed);
    }
    SECTION("two eligible records: the byte-order-first spelling wins either way") {
        // "DASHED" sorts before "dashed"; both pass tableNameEquals, so the
        // table and writeLType()'s substitution pick the same record.
        for (const bool upperFirst : {true, false}) {
            INFO("upper first " << upperFirst);
            LC_LineTypeList fresh;
            LC_LineType* entry = fresh.find(QStringLiteral("DASHED"));
            REQUIRE(entry != nullptr);
            LC_LineType* upper = makeRecord(QStringLiteral("DASHED"), {2.0, -2.0});
            LC_LineType* lower = makeRecord(QStringLiteral("dashed"), {1.0, -1.0});
            CHECK(fresh.add(upperFirst ? upper : lower) == entry);
            CHECK(fresh.add(upperFirst ? lower : upper) == entry);
            CHECK(fresh.count() == 35);
            CHECK(entry->name == "DASHED");
            CHECK(entry->pattern == std::vector<double>{2.0, -2.0});
            CHECK(entry->origin == LC_LineType::Origin::BuiltIn);
            CHECK(entry->hasImportedRecord);
        }
    }
    SECTION("a name-only record for a built-in without dashes is taken whole") {
        // writeLType() has no literal to keep for CONTINUOUS: ltype = *source.
        LC_LineType* continuous = list.find(QStringLiteral("CONTINUOUS"));
        REQUIRE(continuous != nullptr);
        CHECK(list.add(makeRecord(QStringLiteral("CONTINUOUS"), {})) == continuous);
        CHECK(continuous->description.isEmpty());
        CHECK(continuous->pattern.empty());
        CHECK(continuous->hasImportedRecord);
    }
    SECTION("a padded record is the writer's own LTYPE: the built-in stays as it is") {
        // tableNameEquals() wants the built-in's length, so writeLType() keeps
        // the literal and writeLTypes()' tail emits " DASHED" as a record.
        CHECK(list.add(makeRecord(QStringLiteral(" DASHED"), {9.0, -9.0})) == seed);
        CHECK(list.count() == 35);
        CHECK(seed->name == "DASHED");
        CHECK(seed->pattern == literal);
        CHECK(seed->description == description);
        CHECK_FALSE(seed->hasImportedRecord);
        CHECK_FALSE(list.isModified());
        // Nor does it keep the first eligible record from taking the seed.
        CHECK(list.add(makeRecord(QStringLiteral("Dashed"), {1.0, -1.0})) == seed);
        CHECK(seed->name == "Dashed");
        CHECK(seed->pattern == std::vector<double>{1.0, -1.0});
        CHECK(seed->hasImportedRecord);
    }
    SECTION("a non-ASCII spelling that folds to a built-in's key is no record for it either") {
        // NFC folds U+212A KELVIN SIGN to K; the writer's byte compare does not.
        LC_LineType* byBlock = list.find(QStringLiteral("ByBlock"));
        REQUIRE(byBlock != nullptr);
        LC_LineType* kelvin = makeRecord(QString::fromUtf16(u"ByBloc\u212A"), {1.0, -1.0});
        CHECK(list.add(kelvin) == byBlock);
        CHECK(list.count() == 35);
        CHECK(byBlock->name == "ByBlock");
        CHECK_FALSE(byBlock->hasImportedRecord);
    }
}

TEST_CASE("LC_LineTypeList::patternMatchesSeed compares the canonical dashes with the seed",
          "[linetype][list][seed]") {
    SECTION("a built-in's own values match") {
        LC_LineType entry(QStringLiteral("HIDDEN"));
        entry.pattern = {6.35, -3.175};
        CHECK(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("a redefinition does not") {
        LC_LineType entry(QStringLiteral("HIDDEN"));
        entry.pattern = {64.0, -32.0};
        CHECK_FALSE(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("values that differ in the twelfth decimal still match") {
        LC_LineType entry(QStringLiteral("DASHED"));
        entry.pattern = {12.7 + 1e-12, -6.35 - 1e-12};
        CHECK(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("a vendor name has no seed") {
        LC_LineType entry(QStringLiteral("VENDOR_TAB"));
        entry.pattern = {10.0, -5.0};
        CHECK_FALSE(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("a name-only record has no dashes") {
        LC_LineType entry(QStringLiteral("HIDDEN"));
        CHECK_FALSE(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("a line type without dashes has no seed to match") {
        LC_LineType entry(QStringLiteral("BYLAYER"));
        entry.pattern = {5.0, -5.0};
        CHECK_FALSE(LC_LineTypeList::patternMatchesSeed(entry));
    }
    SECTION("an alias compares with the seed of the enum it names") {
        LC_LineType entry(QStringLiteral("ACAD_ISO02W100"));
        entry.pattern = {12.7, -6.35};
        CHECK(LC_LineTypeList::patternMatchesSeed(entry));
        entry.pattern = {5.0, -5.0};
        CHECK_FALSE(LC_LineTypeList::patternMatchesSeed(entry));
    }
}

TEST_CASE("An entry redefines a built-in only with other dashes",
          "[linetype][list][seed]") {
    SECTION("an untouched seed does not") {
        LC_LineTypeList list;
        const LC_LineType* dashed = list.find(QStringLiteral("DASHED"));
        REQUIRE(dashed != nullptr);
        CHECK_FALSE(LC_LineTypeList::redefinesBuiltIn(*dashed));
    }
    SECTION("a vendor name does not") {
        LC_LineType entry(QStringLiteral("VENDOR_TAB"));
        entry.pattern = {10.0, -5.0};
        CHECK_FALSE(LC_LineTypeList::redefinesBuiltIn(entry));
    }
    SECTION("a built-in record without dashes does not") {
        LC_LineType entry(QStringLiteral("DASHED"));
        CHECK_FALSE(LC_LineTypeList::redefinesBuiltIn(entry));
    }
    SECTION("dashes on CONTINUOUS do not") {
        LC_LineType entry(QStringLiteral("CONTINUOUS"));
        entry.pattern = {10.0, -5.0};
        CHECK_FALSE(LC_LineTypeList::redefinesBuiltIn(entry));
    }
    SECTION("other dashes on DASHED do") {
        LC_LineType entry(QStringLiteral("DASHED"));
        entry.pattern = {64.0, -32.0};
        CHECK(LC_LineTypeList::redefinesBuiltIn(entry));
    }
    SECTION("other dashes on HIDDEN do") {
        LC_LineType entry(QStringLiteral("HIDDEN"));
        entry.pattern = {64.0, -32.0};
        CHECK(LC_LineTypeList::redefinesBuiltIn(entry));
    }
}

TEST_CASE("LC_LineTypeList owns the entries it keeps and frees the ones it merges",
          "[linetype][list][ownership]") {
    int live = 0;
    {
        LC_LineTypeList list;
        auto* kept = new CountedLineType(QStringLiteral("VENDOR"), live);
        kept->pattern = {2.0, -2.0};
        REQUIRE(list.add(kept) == kept);
        REQUIRE(list.count() == 36);
        REQUIRE(live == 1);

        // A twin that loses is freed on the spot, the entry untouched.
        auto* loser = new CountedLineType(QStringLiteral("Vendor"), live);
        loser->pattern = {1.0, -1.0};
        REQUIRE(live == 2);
        CHECK(list.add(loser) == kept);
        CHECK(live == 1);
        CHECK(kept->pattern == std::vector<double>{2.0, -2.0});

        // A twin that wins is merged into the entry and freed: the entry
        // keeps its address, so pointers into the list stay valid.
        auto* winner = new CountedLineType(QStringLiteral("VENDOR"), live);
        winner->pattern = {4.0, -4.0};
        CHECK(list.add(winner) == kept);
        CHECK(live == 1);
        CHECK(kept->pattern == std::vector<double>{4.0, -4.0});

        CHECK(list.add(kept) == kept);
        CHECK(live == 1);
        CHECK(list.add(nullptr) == nullptr);
        CHECK(list.count() == 36);
    }
    CHECK(live == 0);
}

TEST_CASE("LC_LineTypeList::clear frees the custom entries and reseeds the built-ins",
          "[linetype][list][ownership]") {
    int live = 0;
    LC_LineTypeList list;
    auto* custom = new CountedLineType(QStringLiteral("VENDOR"), live);
    custom->pattern = {2.0, -2.0};
    REQUIRE(list.add(custom) == custom);
    LC_LineType* dashed = list.find(QStringLiteral("DASHED"));
    REQUIRE(dashed != nullptr);
    REQUIRE(list.add(makeRecord(QStringLiteral("DASHED"), {64.0, -32.0})) == dashed);
    REQUIRE(dashed->hasImportedRecord);
    REQUIRE(live == 1);

    list.clear();
    CHECK(live == 0);
    CHECK(list.count() == 35);
    CHECK(list.find(QStringLiteral("VENDOR")) == nullptr);
    dashed = list.find(QStringLiteral("DASHED"));
    REQUIRE(dashed != nullptr);
    CHECK(dashed == list.at(7));
    CHECK(dashed->pattern == std::vector<double>{12.7, -6.35});
    CHECK(dashed->origin == LC_LineType::Origin::BuiltIn);
    CHECK_FALSE(dashed->hasImportedRecord);

    // initForNewDocument() may run more than once on a drawing.
    list.clear();
    CHECK(list.count() == 35);
    CHECK(list.at(0)->name == "CONTINUOUS");
}

TEST_CASE("LC_LineTypeList starts clean and add() dirties it as RS_LayerList::add does",
          "[linetype][list]") {
    LC_LineTypeList list;
    CHECK_FALSE(list.isModified());
    list.setModified(true);
    CHECK(list.isModified());
    list.setModified(false);
    CHECK_FALSE(list.isModified());

    // A new entry dirties the list like a new layer does; the drawing
    // clears the flag when a load ends.
    list.add(makeRecord(QStringLiteral("VENDOR"), {2.0, -2.0}));
    CHECK(list.isModified());
    list.setModified(false);
    list.add(makeRecord(QStringLiteral("Vendor"), {1.0, -1.0}));
    CHECK_FALSE(list.isModified());
    // The same record again, byte for byte.
    list.add(makeRecord(QStringLiteral("VENDOR"), {2.0, -2.0}));
    CHECK_FALSE(list.isModified());
    list.add(makeRecord(QStringLiteral("DASHED"), {64.0, -32.0}));
    CHECK(list.isModified());
}

TEST_CASE("LC_LineTypeList marks an imported seed as modified even when its metrics match",
          "[linetype][list][seed]") {
    LC_LineTypeList list;
    const LC_LineType* seed = list.find(QStringLiteral("DASHED"));
    REQUIRE(seed != nullptr);
    list.add(makeRecord(seed->name, seed->pattern, seed->description));
    CHECK(seed->hasImportedRecord);
    CHECK(list.isModified());

    list.setModified(false);
    list.add(makeRecord(seed->name, seed->pattern, seed->description));
    CHECK_FALSE(list.isModified());
}

// Document ownership needs settings only; reuse the headless DXF lane's setup.
TEST_CASE("A drawing holds the seeded line type list and initForNewDocument() reseeds it",
          "[linetype][list][graphic]") {
    (void)lc::test::ensureSettings();
    int live = 0;
    {
        RS_Graphic graphic;
        // From birth: the clipboard's drawing never sees initForNewDocument().
        REQUIRE(graphic.countLineTypes() == 35);
        CHECK(graphic.lineTypeAt(0)->name == "CONTINUOUS");
        CHECK(graphic.findLineType(QStringLiteral(" dashed ")) == graphic.lineTypeAt(7));
        CHECK(graphic.findLineType(QStringLiteral("NO_SUCH")) == nullptr);

        graphic.initForNewDocument();
        REQUIRE(graphic.countLineTypes() == 35);
        CHECK_FALSE(graphic.isModified());

        auto* custom = new CountedLineType(QStringLiteral("VENDOR"), live);
        custom->pattern = {2.0, -2.0};
        REQUIRE(graphic.addLineType(custom) == custom);
        LC_LineType* dashed = graphic.findLineType(QStringLiteral("DASHED"));
        REQUIRE(dashed != nullptr);
        REQUIRE(graphic.addLineType(makeRecord(QStringLiteral("DASHED"), {64.0, -32.0})) == dashed);
        CHECK(graphic.countLineTypes() == 36);
        CHECK(dashed->hasImportedRecord);
        REQUIRE(live == 1);

        // File > New on an open window, more than once: the custom entry is
        // freed, the built-in is the seed again, the drawing is clean.
        graphic.initForNewDocument();
        graphic.initForNewDocument();
        CHECK(live == 0);
        CHECK(graphic.countLineTypes() == 35);
        CHECK(graphic.findLineType(QStringLiteral("VENDOR")) == nullptr);
        dashed = graphic.findLineType(QStringLiteral("DASHED"));
        REQUIRE(dashed != nullptr);
        CHECK(dashed == graphic.lineTypeAt(7));
        CHECK(dashed->pattern == std::vector<double>{12.7, -6.35});
        CHECK(dashed->origin == LC_LineType::Origin::BuiltIn);
        CHECK_FALSE(dashed->hasImportedRecord);
        CHECK_FALSE(graphic.isModified());

        REQUIRE(graphic.addLineType(new CountedLineType(QStringLiteral("VENDOR"), live)) != nullptr);
        REQUIRE(live == 1);
    }
    // The drawing frees the entries it still holds.
    CHECK(live == 0);
}

TEST_CASE("A drawing's line type list is part of its modified flag",
          "[linetype][list][graphic]") {
    (void)lc::test::ensureSettings();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    REQUIRE_FALSE(graphic.isModified());

    // A record dirties the drawing; marking the drawing saved reaches the list.
    LC_LineType* vendor = graphic.addLineType(makeRecord(QStringLiteral("VENDOR"), {2.0, -2.0}));
    REQUIRE(vendor != nullptr);
    CHECK(graphic.isModified());
    graphic.markSaved(QDateTime::currentDateTime());
    CHECK_FALSE(graphic.isModified());
    CHECK(graphic.findLineType(QStringLiteral("VENDOR")) == vendor);

    // A merge that changes nothing is no edit; one that does is.
    graphic.addLineType(makeRecord(QStringLiteral("Vendor"), {1.0, -1.0}));
    CHECK_FALSE(graphic.isModified());
    graphic.addLineType(makeRecord(QStringLiteral("DASHED"), {64.0, -32.0}));
    CHECK(graphic.isModified());
    graphic.setModified(false);
    CHECK_FALSE(graphic.isModified());
}

TEST_CASE("RS_Graphic::addLineType returns the entry that holds the key",
          "[linetype][list][graphic]") {
    (void)lc::test::ensureSettings();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    LC_LineType* vendor = graphic.addLineType(
        makeRecord(QStringLiteral("VENDOR"), {2.0, -2.0}, QStringLiteral("Vendor")));
    REQUIRE(vendor != nullptr);
    CHECK(graphic.countLineTypes() == 36);
    CHECK(vendor->origin == LC_LineType::Origin::Imported);

    // A twin merges into the entry it shares a key with and is freed, as a
    // duplicate layer is by RS_LayerList::add(); the entry keeps its address.
    CHECK(graphic.addLineType(makeRecord(QStringLiteral("Vendor"), {1.0, -1.0})) == vendor);
    CHECK(graphic.countLineTypes() == 36);
    CHECK(vendor->name == "VENDOR");
    CHECK(vendor->pattern == std::vector<double>{2.0, -2.0});
    CHECK(vendor->description == "Vendor");
    CHECK(graphic.findLineType(QStringLiteral(" vendor ")) == vendor);
    CHECK(graphic.addLineType(nullptr) == nullptr);
    CHECK(graphic.countLineTypes() == 36);
}

TEST_CASE("LC_LineTypeList::merge copies the line types it lacks and keeps its own",
          "[linetype][list][merge]") {
    int live = 0;
    {
        LC_LineTypeList source;
        auto* lib = new CountedLineType(QStringLiteral("VENDOR_LIB"), live);
        lib->description = QStringLiteral("Vendor library");
        lib->pattern = {2.0, -2.0};
        lib->hasImportedRecord = true;
        REQUIRE(source.add(lib) == lib);
        source.add(makeRecord(QStringLiteral(" VENDOR_PAD"), {4.0, -4.0}));
        source.add(makeRecord(QStringLiteral("VENDOR_BARE"), {}));
        source.add(makeRecord(QStringLiteral("VENDOR_BOTH"), {1.0, -1.0}, QStringLiteral("Theirs")));
        source.add(makeRecord(QStringLiteral("VENDOR_NAMED"), {3.0, -3.0}, QStringLiteral("Theirs")));
        source.add(makeRecord(QStringLiteral("VENDOR_NONE"), {}));
        // a library that redefines built-ins, one of them without dashes here
        source.add(makeRecord(QStringLiteral("HIDDEN"), {9.0, -9.0}));
        source.add(makeRecord(QStringLiteral("CONTINUOUS"), {1.0, -1.0}));
        REQUIRE(source.count() == 41);
        source.setModified(false);

        LC_LineTypeList destination;
        // a spelling the source's would outrank in add(), and dashes of its own
        LC_LineType* both = destination.add(makeRecord(QStringLiteral("Vendor_both"), {5.0, -5.0},
                                                       QStringLiteral("Ours")));
        // records that only name a line type
        LC_LineType* named = destination.add(makeRecord(QStringLiteral("Vendor_named"), {},
                                                        QStringLiteral("Ours")));
        LC_LineType* none = destination.add(makeRecord(QStringLiteral("VENDOR_NONE"), {}));
        const std::vector<double> hiddenSeed = destination.find(QStringLiteral("HIDDEN"))->pattern;
        REQUIRE(destination.count() == 38);
        destination.setModified(false);

        destination.merge(source);

        CHECK(destination.isModified());
        CHECK(destination.count() == 41);
        // What it lacks comes as a copy, spelt and described as it was, with
        // no record of this drawing behind it.
        const LC_LineType* copy = destination.find(QStringLiteral("vendor_lib"));
        REQUIRE(copy != nullptr);
        CHECK(copy != lib);
        CHECK(live == 1);
        CHECK(copy->name == "VENDOR_LIB");
        CHECK(copy->description == "Vendor library");
        CHECK(copy->pattern == std::vector<double>{2.0, -2.0});
        CHECK(copy->origin == LC_LineType::Origin::Imported);
        CHECK_FALSE(copy->hasImportedRecord);
        REQUIRE(destination.find(QStringLiteral("VENDOR_PAD")) != nullptr);
        CHECK(destination.find(QStringLiteral("VENDOR_PAD"))->name == " VENDOR_PAD");
        const LC_LineType* bare = destination.find(QStringLiteral("VENDOR_BARE"));
        REQUIRE(bare != nullptr);
        CHECK(bare->pattern.empty());
        CHECK_FALSE(bare->hasImportedRecord);
        CHECK(destination.at(38) == copy); // in the source's order, after its own
        // A definition of its own wins, whatever the spellings.
        CHECK(destination.find(QStringLiteral("VENDOR_BOTH")) == both);
        CHECK(both->name == "Vendor_both");
        CHECK(both->description == "Ours");
        CHECK(both->pattern == std::vector<double>{5.0, -5.0});
        // A name without dashes takes the definition, and nothing else of it.
        CHECK(destination.find(QStringLiteral("VENDOR_NAMED")) == named);
        CHECK(named->pattern == std::vector<double>{3.0, -3.0});
        CHECK(named->name == "Vendor_named");
        CHECK(named->description == "Ours");
        CHECK(named->hasImportedRecord);
        CHECK(none->pattern.empty());
        // A built-in never travels, redefined or not.
        const LC_LineType* hidden = destination.find(QStringLiteral("HIDDEN"));
        CHECK(hidden == destination.at(11));
        CHECK(hidden->pattern == hiddenSeed);
        CHECK(hidden->origin == LC_LineType::Origin::BuiltIn);
        CHECK_FALSE(hidden->hasImportedRecord);
        CHECK(destination.at(0)->pattern.empty());

        // The source is as it was; merging again, or into itself, changes nothing.
        CHECK(source.count() == 41);
        CHECK(source.find(QStringLiteral("VENDOR_LIB")) == lib);
        CHECK_FALSE(source.isModified());
        destination.setModified(false);
        destination.merge(source);
        destination.merge(destination);
        CHECK_FALSE(destination.isModified());
        // Taking dashes alone is a change too.
        named->pattern.clear();
        destination.merge(source);
        CHECK(destination.isModified());
        CHECK(named->pattern == std::vector<double>{3.0, -3.0});
        destination.setModified(false);
        destination.merge(source);
        CHECK_FALSE(destination.isModified());
        CHECK(destination.count() == 41);
    }
    CHECK(live == 0);
}

TEST_CASE("LC_LineTypeList::merge by name copies the definitions the names find",
          "[linetype][list][merge]") {
    LC_LineTypeList source;
    const LC_LineType* theirs = source.add(makeRecord(QStringLiteral("VENDOR_PEN"), {1.0, -1.0},
                                                      QStringLiteral("Theirs")));
    source.add(makeRecord(QStringLiteral("VENDOR_OWN"), {3.0, -3.0}, QStringLiteral("Theirs")));
    source.add(makeRecord(QStringLiteral("VENDOR_NAMED"), {4.0, -4.0}, QStringLiteral("Theirs")));
    source.add(makeRecord(QStringLiteral("VENDOR_BARE"), {}));
    source.add(makeRecord(QStringLiteral("VENDOR_OTHER"), {6.0, -6.0}));
    source.add(makeRecord(QStringLiteral("HIDDEN"), {9.0, -9.0}));
    source.setModified(false);

    LC_LineTypeList destination;
    LC_LineType* own = destination.add(makeRecord(QStringLiteral("Vendor_own"), {5.0, -5.0},
                                                  QStringLiteral("Ours")));
    LC_LineType* named = destination.add(makeRecord(QStringLiteral("Vendor_named"), {}, QStringLiteral("Ours")));
    const std::vector<double> hiddenSeed = destination.find(QStringLiteral("HIDDEN"))->pattern;
    destination.setModified(false);

    // a name twice, by two spellings; a built-in's; one the source lacks
    const std::vector<QString> names{QStringLiteral("VENDOR_PEN"), QStringLiteral(" vendor_pen "),
                                     QStringLiteral("vendor_own"), QStringLiteral("VENDOR_NAMED"),
                                     QStringLiteral("VENDOR_BARE"), QStringLiteral("hidden"),
                                     QStringLiteral("VENDOR_GONE")};
    destination.merge(source, names);

    CHECK(destination.isModified());
    CHECK(destination.count() == 38);
    const LC_LineType* pen = destination.find(QStringLiteral("VENDOR_PEN"));
    REQUIRE(pen != nullptr);
    CHECK(pen != theirs);
    CHECK(pen->name == "VENDOR_PEN");
    CHECK(pen->description == "Theirs");
    CHECK(pen->pattern == std::vector<double>{1.0, -1.0});
    CHECK_FALSE(pen->hasImportedRecord);
    // no name asked for it
    CHECK(destination.find(QStringLiteral("VENDOR_OTHER")) == nullptr);
    // merge()'s rules: its own stays, a record that only names takes the dashes
    CHECK(own->name == "Vendor_own");
    CHECK(own->pattern == std::vector<double>{5.0, -5.0});
    CHECK(named->name == "Vendor_named");
    CHECK(named->description == "Ours");
    CHECK(named->pattern == std::vector<double>{4.0, -4.0});
    // nothing to bring: no dashes, a built-in, no entry
    CHECK(destination.find(QStringLiteral("VENDOR_BARE")) == nullptr);
    CHECK(destination.find(QStringLiteral("HIDDEN"))->pattern == hiddenSeed);
    CHECK(destination.find(QStringLiteral("VENDOR_GONE")) == nullptr);

    CHECK_FALSE(source.isModified());
    destination.setModified(false);
    destination.merge(source, names);
    destination.merge(source, {});
    CHECK_FALSE(destination.isModified());
    CHECK(destination.count() == 38);
}

TEST_CASE("LC_LineTypeList::remove deletes an entry and refuses a name it lacks",
          "[linetype][list][remove]") {
    int live = 0;
    {
        LC_LineTypeList list;
        auto* vendor = new CountedLineType(QStringLiteral("VENDOR_TAB"), live);
        vendor->pattern = {10.0, -5.0};
        REQUIRE(list.add(vendor) == vendor);
        REQUIRE(live == 1);
        list.setModified(false);

        CHECK(list.remove(QStringLiteral(" vendor_tab ")));
        CHECK(list.find(QStringLiteral("VENDOR_TAB")) == nullptr);
        CHECK(live == 0);
        CHECK(list.isModified());
        CHECK(list.isRemoved(QStringLiteral("VENDOR_TAB")));

        list.setModified(false);
        CHECK_FALSE(list.remove(QStringLiteral("VENDOR_TAB")));
        CHECK_FALSE(list.remove(QStringLiteral("VENDOR_MISSING")));
        CHECK_FALSE(list.isModified());
        CHECK(list.count() == 35);
    }
    CHECK(live == 0);
}

TEST_CASE("LC_LineTypeList::remove refuses a built-in name",
          "[linetype][list][remove]") {
    LC_LineTypeList list;
    list.setModified(false);
    for (const char* name : {"DASHED", "dashed", "BYLAYER", "ByBlock", "CONTINUOUS"}) {
        INFO("name " << name);
        CHECK_FALSE(list.remove(QString::fromUtf8(name)));
    }
    CHECK(list.count() == 35);
    CHECK_FALSE(list.isModified());
    CHECK_FALSE(list.isRemoved(QStringLiteral("DASHED")));
}

TEST_CASE("LC_LineTypeList::rename renames an entry and records the old key",
          "[linetype][list][rename]") {
    LC_LineTypeList list;
    auto* vendor = makeRecord(QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                              QStringLiteral("Tab marks"));
    REQUIRE(list.add(vendor) == vendor);
    list.setModified(false);

    CHECK(list.rename(QStringLiteral(" vendor_tab "), QStringLiteral(" VENDOR_LONG ")));
    CHECK(vendor->name == "VENDOR_LONG");
    CHECK(vendor->pattern == std::vector<double>{10.0, -5.0});
    CHECK(vendor->description == "Tab marks");
    CHECK_FALSE(vendor->hasImportedRecord);
    CHECK(list.isModified());
    CHECK(list.find(QStringLiteral("VENDOR_TAB")) == nullptr);
    CHECK(list.find(QStringLiteral("VENDOR_LONG")) == vendor);
    CHECK(list.isRemoved(QStringLiteral("VENDOR_TAB")));
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_LONG")));
    CHECK(list.count() == 36);
}

TEST_CASE("LC_LineTypeList::rename refuses a name it may not take",
          "[linetype][list][rename]") {
    LC_LineTypeList list;
    auto* vendor = makeRecord(QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    auto* other = makeRecord(QStringLiteral("VENDOR_OTHER"), {2.0, -2.0});
    REQUIRE(list.add(vendor) == vendor);
    REQUIRE(list.add(other) == other);
    list.setModified(false);

    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_MISSING"), QStringLiteral("VENDOR_LONG")));
    CHECK_FALSE(list.rename(QStringLiteral("DASHED"), QStringLiteral("VENDOR_LONG")));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral("HIDDEN")));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QString()));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR:TAB")));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral("vendor_other")));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral("vendor_tab")));
    CHECK_FALSE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral(" VENDOR_TAB ")));
    CHECK(vendor->name == "VENDOR_TAB");
    CHECK(vendor->hasImportedRecord);
    CHECK_FALSE(list.isModified());
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_TAB")));
    CHECK(list.count() == 37);
}

TEST_CASE("LC_LineTypeList::isRemoved follows a new entry and clear",
          "[linetype][list][remove]") {
    LC_LineTypeList list;
    REQUIRE(list.add(makeRecord(QStringLiteral("VENDOR_TAB"), {10.0, -5.0})) != nullptr);
    REQUIRE(list.remove(QStringLiteral("VENDOR_TAB")));
    CHECK(list.isRemoved(QStringLiteral(" vendor_tab ")));
    // A name removed and created again is the table's.
    LC_LineType* again = list.add(makeRecord(QStringLiteral("VENDOR_TAB"), {20.0, -10.0}));
    REQUIRE(again != nullptr);
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_TAB")));
    // A rename records the old key only.
    REQUIRE(list.rename(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_LONG")));
    CHECK(list.isRemoved(QStringLiteral("VENDOR_TAB")));
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_LONG")));
    // clear() is a clean document.
    list.clear();
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_TAB")));
    CHECK_FALSE(list.isRemoved(QStringLiteral("VENDOR_LONG")));
    CHECK(list.count() == 35);
}

TEST_CASE("LC_LineTypeList::merge of one entry brings its dashes",
          "[linetype][list][merge]") {
    LC_LineTypeList list;
    list.setModified(false);
    const unsigned builtins = list.count();

    // A name the list lacks gains a copy, with no record of this drawing.
    LC_LineType incoming(QStringLiteral("VENDOR_TAB"));
    incoming.description = QStringLiteral("Tabulated");
    incoming.pattern = {10.0, -5.0};
    list.merge(incoming);
    CHECK(list.count() == builtins + 1);
    CHECK(list.isModified());
    const LC_LineType* copy = list.find(QStringLiteral("VENDOR_TAB"));
    REQUIRE(copy != nullptr);
    CHECK(copy != &incoming);
    CHECK(copy->name == QStringLiteral("VENDOR_TAB"));
    CHECK(copy->description == QStringLiteral("Tabulated"));
    CHECK(copy->pattern == std::vector<double>{10.0, -5.0});
    CHECK_FALSE(copy->hasImportedRecord);

    // An entry without dashes brings nothing.
    list.setModified(false);
    LC_LineType noDashes(QStringLiteral("VENDOR_EMPTY"));
    list.merge(noDashes);
    CHECK(list.find(QStringLiteral("VENDOR_EMPTY")) == nullptr);
    CHECK_FALSE(list.isModified());

    // A blank name brings nothing.
    LC_LineType blank(QStringLiteral("   "));
    blank.pattern = {1.0, -1.0};
    list.merge(blank);
    CHECK(list.count() == builtins + 1);
    CHECK_FALSE(list.isModified());

    // A record that only names a line type takes the dashes; its spelling and
    // its record stay its own.
    LC_LineType* naming = list.add(makeRecord(QStringLiteral("Vendor_named"), {},
                                              QStringLiteral("Ours")));
    REQUIRE(naming != nullptr);
    list.setModified(false);
    LC_LineType theirs(QStringLiteral("VENDOR_NAMED"));
    theirs.pattern = {4.0, -4.0};
    list.merge(theirs);
    CHECK(list.find(QStringLiteral("VENDOR_NAMED")) == naming);
    CHECK(naming->name == QStringLiteral("Vendor_named"));
    CHECK(naming->description == QStringLiteral("Ours"));
    CHECK(naming->pattern == std::vector<double>{4.0, -4.0});
    CHECK(list.isModified());

    // A definition of its own stays.
    list.setModified(false);
    LC_LineType weaker(QStringLiteral("VENDOR_TAB"));
    weaker.pattern = {1.0, -1.0};
    list.merge(weaker);
    const LC_LineType* kept = list.find(QStringLiteral("VENDOR_TAB"));
    REQUIRE(kept != nullptr);
    CHECK(kept->pattern == std::vector<double>{10.0, -5.0});
    CHECK_FALSE(list.isModified());
}

TEST_CASE("A drawing adopts a line type without becoming modified",
          "[linetype][list][graphic]") {
    (void)lc::test::ensureSettings();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setModified(false);
    REQUIRE_FALSE(graphic.isModified());

    LC_LineType entry(QStringLiteral("VENDOR_TAB"));
    entry.description = QStringLiteral("Tabulated");
    entry.pattern = {10.0, -5.0};
    LC_LineType* adopted = graphic.adoptLineType(entry);
    REQUIRE(adopted != nullptr);
    CHECK(adopted == graphic.findLineType(QStringLiteral("VENDOR_TAB")));
    CHECK(adopted->pattern == std::vector<double>{10.0, -5.0});
    CHECK(adopted->description == QStringLiteral("Tabulated"));
    CHECK_FALSE(adopted->hasImportedRecord);
    CHECK_FALSE(graphic.isModified());
    CHECK_FALSE(graphic.getLineTypeList().isModified());

    // The drawing's own definition wins.
    LC_LineType other(QStringLiteral("VENDOR_TAB"));
    other.pattern = {1.0, -1.0};
    LC_LineType* again = graphic.adoptLineType(other);
    REQUIRE(again != nullptr);
    CHECK(again == adopted);
    CHECK(again->pattern == std::vector<double>{10.0, -5.0});

    // A record that only names a line type takes the incoming dashes.
    RS_Graphic naming;
    naming.initForNewDocument();
    LC_LineType* spelling = naming.addLineType(makeRecord(QStringLiteral("vendor_tab"), {}));
    REQUIRE(spelling != nullptr);
    naming.setModified(false);
    LC_LineType* filled = naming.adoptLineType(entry);
    REQUIRE(filled != nullptr);
    CHECK(filled == spelling);
    CHECK(filled->name == QStringLiteral("vendor_tab"));
    CHECK(filled->pattern == std::vector<double>{10.0, -5.0});
    CHECK_FALSE(naming.isModified());
    CHECK_FALSE(naming.getLineTypeList().isModified());

    // A built-in is never altered.
    const LC_LineType* seedDashed = graphic.findLineType(QStringLiteral("DASHED"));
    REQUIRE(seedDashed != nullptr);
    const std::vector<double> seeded = seedDashed->pattern;
    LC_LineType builtin(QStringLiteral("DASHED"));
    builtin.pattern = {64.0, -32.0};
    LC_LineType* kept = graphic.adoptLineType(builtin);
    REQUIRE(kept == seedDashed);
    CHECK(kept->pattern == seeded);
    CHECK(kept->origin == LC_LineType::Origin::BuiltIn);
    CHECK_FALSE(graphic.isModified());
    CHECK_FALSE(graphic.getLineTypeList().isModified());

    // An entry without dashes, and one with a blank name, add nothing.
    const unsigned rows = graphic.countLineTypes();
    LC_LineType noDashes(QStringLiteral("VENDOR_DOT"));
    CHECK(graphic.adoptLineType(noDashes) == nullptr);
    CHECK(graphic.countLineTypes() == rows);
    LC_LineType blank(QStringLiteral("   "));
    blank.pattern = {1.0, -1.0};
    CHECK(graphic.adoptLineType(blank) == nullptr);
    CHECK(graphic.countLineTypes() == rows);
    CHECK_FALSE(graphic.isModified());

    // A drawing already modified stays modified.
    graphic.setModified(true);
    LC_LineType third(QStringLiteral("VENDOR_DOT"));
    third.pattern = {0.0, -5.0};
    CHECK(graphic.adoptLineType(third) != nullptr);
    CHECK(graphic.isModified());
}

TEST_CASE("LC_LineTypeList::redefine keeps the entry's spelling and import flags",
          "[linetype][linetypelist][redefine]") {
    LC_LineTypeList list;
    auto* entry = new LC_LineType(QStringLiteral("VENDOR_TAB"));
    entry->description = QStringLiteral("Tab marks");
    entry->pattern = {10.0, -5.0};
    entry->origin = LC_LineType::Origin::Imported;
    entry->hasImportedRecord = true;
    list.add(entry);
    list.setModified(false);

    REQUIRE(list.redefine(QStringLiteral("vendor_tab"), {20.0, -10.0},
                          QStringLiteral("Wider tab marks")));
    const LC_LineType* changed = list.find(QStringLiteral("VENDOR_TAB"));
    REQUIRE(changed != nullptr);
    CHECK(changed->name == QStringLiteral("VENDOR_TAB"));
    CHECK(changed->pattern == std::vector<double>{20.0, -10.0});
    CHECK(changed->description == QStringLiteral("Wider tab marks"));
    CHECK(changed->origin == LC_LineType::Origin::Imported);
    CHECK(changed->hasImportedRecord);
    CHECK(list.isModified());
}

TEST_CASE("LC_LineTypeList::redefine refuses a missing entry and built-in names",
          "[linetype][linetypelist][redefine]") {
    LC_LineTypeList list;
    list.setModified(false);
    const LC_LineType* dashed = list.find(QStringLiteral("DASHED"));
    REQUIRE(dashed != nullptr);
    const QString name = dashed->name;
    const std::vector<double> pattern = dashed->pattern;
    const QString description = dashed->description;

    const QStringList refused{
        QStringLiteral("VENDOR_MISSING"), QStringLiteral("DASHED"),
        QStringLiteral("dashed"), QStringLiteral(" DASHED "),
        QStringLiteral("BYLAYER"), QStringLiteral("ByBlock")};
    for (const QString& candidate : refused) {
        INFO("name " << candidate.toStdString());
        CHECK_FALSE(list.redefine(candidate, {1.0, -1.0}, QStringLiteral("changed")));
        CHECK_FALSE(list.isModified());
    }
    CHECK(dashed->name == name);
    CHECK(dashed->pattern == pattern);
    CHECK(dashed->description == description);
}
