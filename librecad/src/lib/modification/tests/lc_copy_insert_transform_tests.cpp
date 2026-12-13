/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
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
**********************************************************************/

// Issue #2957: a block instance keeps its transform (angle, scale, mirror, array) through
// copy and paste, so that what is pasted differs from what was copied by a translation
// only (or by the paste's own rotation and scale, when the paste is asked for them).

#include <catch2/catch_test_macros.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include "lc_actiontestsupport.h"
#include "lc_copyutils.h"
#include "lc_documentinvariants.h"
#include "lc_linetype.h"
#include "lc_offsetcurvetransform.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_clipboard.h"
#include "rs_hatch.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_point.h"
#include "rs_spline.h"

namespace {

struct Drawing {
    const bool m_qtReady{lc::test::application() != nullptr};
    RS_Graphic m_graphic;
    lc::test::TestGraphicView m_view;
    LC_ActionContext m_context;

    Drawing() {
        m_graphic.initForNewDocument();
        m_graphic.onLoadingCompleted();
        m_view.setDocument(&m_graphic);
        m_context.setDocumentAndView(&m_graphic, &m_view);
    }

    /// an "L" (no symmetry, so a wrong angle, scale or mirror shows in its geometry)
    RS_Block* addBlock(const QString& name, const std::function<void(RS_Block&)>& fill) {
        auto* block = new RS_Block(&m_graphic, RS_BlockData(name, RS_Vector{0, 0}, false));
        m_graphic.addBlock(block);
        fill(*block);
        return block;
    }

    RS_Block* addLBlock(const QString& name) {
        return addBlock(name, [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, RS_LineData(RS_Vector{0, 0}, RS_Vector{10, 0})));
            block.addEntity(new RS_Line(&block, RS_LineData(RS_Vector{0, 0}, RS_Vector{0, 4})));
            block.addEntity(new RS_Line(&block, RS_LineData(RS_Vector{10, 0}, RS_Vector{10, 1})));
        });
    }

    RS_Insert* addInsert(const QString& name, const RS_Vector& at, const double angle,
                         const RS_Vector& scale = RS_Vector{1, 1}, const int cols = 1, const int rows = 1,
                         const RS_Vector& spacing = RS_Vector{0, 0}) {
        auto* insert = new RS_Insert(&m_graphic, RS_InsertData(name, at, scale, angle, cols, rows, spacing));
        m_graphic.addEntity(insert);
        insert->update();
        return insert;
    }

    void modify(const std::function<void(LC_DocumentModificationBatch&)>& operation) {
        m_graphic.undoableModify(m_view.getViewPort(), [&](LC_DocumentModificationBatch& ctx) {
            operation(ctx);
            return true;
        });
    }

    QList<RS_Entity*> live(const RS2::EntityType type = RS2::EntityUnknown) const {
        QList<RS_Entity*> entities;
        for (RS_Entity* e : m_graphic) {
            if (e != nullptr && !e->isDeleted() && (type == RS2::EntityUnknown || e->rtti() == type)) {
                entities << e;
            }
        }
        return entities;
    }

    void copy(QList<RS_Entity*> entities, const RS_Vector& ref = RS_Vector{0, 0}) {
        m_graphic.select(entities, true);
        LC_CopyUtils::copy(ref, entities, &m_graphic);
        m_graphic.select(entities, false);
    }

    void paste(const LC_CopyUtils::RS_PasteData& data) {
        modify([&](LC_DocumentModificationBatch& ctx) {
            LC_CopyUtils::paste(data, &m_graphic, ctx);
            ctx.dontSetActiveLayerAndPen();
        });
    }
};

/// Catch::Approx(x).margin(m) still accepts a relative error of 1e-5 (its default epsilon), which
/// is 1e-3 at the coordinates used here: compare absolutely, to \p tolerance relative to \p expected
bool near(const double actual, const double expected, const double tolerance = 1e-9) {
    return std::abs(actual - expected) <= tolerance * std::max(1.0, std::abs(expected));
}

using Segment = std::pair<RS_Vector, RS_Vector>;

/// the end points of every line the insert expands to, in the insert's own order
void collectLines(const RS_Entity* e, std::vector<Segment>& out) {
    if (e->rtti() == RS2::EntityLine) {
        const auto* line = static_cast<const RS_Line*>(e);
        out.emplace_back(line->getStartpoint(), line->getEndpoint());
    }
    else if (e->isContainer()) {
        for (const RS_Entity* child : *static_cast<const RS_EntityContainer*>(e)) {
            if (child != nullptr && !child->isDeleted()) {
                collectLines(child, out);
            }
        }
    }
}

std::vector<Segment> linesOf(const RS_Entity* e) {
    std::vector<Segment> lines;
    collectLines(e, lines);
    return lines;
}

/// \p actual is \p expected moved by \p offset
void checkTranslated(const std::vector<Segment>& expected, const std::vector<Segment>& actual, const RS_Vector& offset) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        INFO("segment " << i);
        const RS_Vector start = expected[i].first + offset;
        const RS_Vector end = expected[i].second + offset;
        CHECK(near(actual[i].first.x, start.x));
        CHECK(near(actual[i].first.y, start.y));
        CHECK(near(actual[i].second.x, end.x));
        CHECK(near(actual[i].second.y, end.y));
    }
}

/// the angles agree modulo a full turn
void checkSameAngle(const double expected, const double actual) {
    CHECK(std::abs(std::remainder(actual - expected, 2.0 * M_PI)) < 1e-9);
}

RS_Insert* onlyNewInsert(Drawing& d, const RS_Insert* original) {
    RS_Insert* pasted = nullptr;
    int count = 0;
    for (RS_Entity* e : d.live(RS2::EntityInsert)) {
        if (e != original) {
            pasted = static_cast<RS_Insert*>(e);
            ++count;
        }
    }
    REQUIRE(count == 1);
    return pasted;
}

}

TEST_CASE("A pasted insert keeps the angle it was copied with", "[copy][paste][insert][2957]") {
    for (const double degrees : {0.0, 30.0, 90.0, 180.0, 270.0, -45.0, 359.0}) {
        INFO("angle " << degrees << " degrees");
        Drawing d;
        d.addLBlock("L");
        const double angle = RS_Math::deg2rad(degrees);
        const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle);
        const std::vector<Segment> before = linesOf(original);

        d.copy(d.live(RS2::EntityInsert));
        d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));

        const RS_Insert* pasted = onlyNewInsert(d, original);
        checkSameAngle(angle, pasted->getAngle());
        CHECK(near(pasted->getScale().x, 1.0));
        CHECK(near(pasted->getScale().y, 1.0));
        CHECK(near(pasted->getInsertionPoint().x, 105.0, 1e-9));
        CHECK(near(pasted->getInsertionPoint().y, 25.0, 1e-9));
        checkTranslated(before, linesOf(pasted), RS_Vector{100, 20});
        // and the original is untouched
        checkSameAngle(angle, original->getAngle());
        checkTranslated(before, linesOf(original), RS_Vector{0, 0});
    }
}

TEST_CASE("A pasted insert is offset by the reference point it was copied about", "[copy][paste][insert][2957]") {
    Drawing d;
    d.addLBlock("L");
    const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, RS_Math::deg2rad(30.0));
    const std::vector<Segment> before = linesOf(original);

    d.copy(d.live(RS2::EntityInsert), RS_Vector{5, 5});
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{200, -40}));

    const RS_Insert* pasted = onlyNewInsert(d, original);
    checkSameAngle(RS_Math::deg2rad(30.0), pasted->getAngle());
    // the reference point (5, 5) lands on the paste point
    checkTranslated(before, linesOf(pasted), RS_Vector{195, -45});
}

TEST_CASE("A pasted insert keeps its scale, mirror and array", "[copy][paste][insert][2957]") {
    struct Case {
        const char* m_name;
        RS_Vector m_scale;
        int m_cols;
        int m_rows;
        RS_Vector m_spacing;
    };
    const Case cases[] = {
        {"uniform scale", {2, 2}, 1, 1, {0, 0}},
        {"different scales", {2, 3}, 1, 1, {0, 0}},
        {"mirrored in x", {-1, 1}, 1, 1, {0, 0}},
        {"mirrored in y", {1, -2}, 1, 1, {0, 0}},
        {"array", {1, 1}, 3, 2, {15, 8}},
        {"scaled array", {1.5, 0.5}, 2, 3, {12, 9}},
    };
    for (const Case& c : cases) {
        for (const double degrees : {0.0, 35.0, 210.0}) {
            INFO(c.m_name << " at " << degrees << " degrees");
            Drawing d;
            d.addLBlock("L");
            const double angle = RS_Math::deg2rad(degrees);
            const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle, c.m_scale, c.m_cols, c.m_rows, c.m_spacing);
            const std::vector<Segment> before = linesOf(original);
            REQUIRE(!before.empty());

            d.copy(d.live(RS2::EntityInsert));
            d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));

            const RS_Insert* pasted = onlyNewInsert(d, original);
            checkSameAngle(angle, pasted->getAngle());
            CHECK(near(pasted->getScale().x, c.m_scale.x));
            CHECK(near(pasted->getScale().y, c.m_scale.y));
            CHECK(pasted->getCols() == c.m_cols);
            CHECK(pasted->getRows() == c.m_rows);
            CHECK(near(pasted->getSpacing().x, c.m_spacing.x));
            CHECK(near(pasted->getSpacing().y, c.m_spacing.y));
            checkTranslated(before, linesOf(pasted), RS_Vector{100, 20});
        }
    }
}

TEST_CASE("Pasting a selection keeps the inserts' angles relative to each other and to the rest", "[copy][paste][insert][2957]") {
    // the report: a whole collection of entities is copied and pasted elsewhere, and every
    // relative position and angle is expected to survive
    Drawing d;
    d.addLBlock("L");
    d.addBlock("T", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, RS_LineData(RS_Vector{-3, 0}, RS_Vector{3, 0})));
        block.addEntity(new RS_Line(&block, RS_LineData(RS_Vector{0, 0}, RS_Vector{0, 7})));
    });
    d.m_graphic.addEntity(new RS_Line(&d.m_graphic, RS_LineData(RS_Vector{0, 0}, RS_Vector{50, 10})));
    d.addInsert("L", RS_Vector{5, 5}, RS_Math::deg2rad(30.0));
    d.addInsert("T", RS_Vector{20, -8}, RS_Math::deg2rad(120.0), RS_Vector{2, 2});
    d.addInsert("L", RS_Vector{-14, 9}, 0.0);
    d.addInsert("T", RS_Vector{33, 33}, RS_Math::deg2rad(-75.0));

    std::vector<std::vector<Segment>> before;
    std::vector<double> angles;
    for (RS_Entity* e : d.live()) {
        before.push_back(linesOf(e));
        angles.push_back(e->rtti() == RS2::EntityInsert ? static_cast<RS_Insert*>(e)->getAngle() : 0.0);
    }
    const QList<RS_Entity*> sources = d.live();
    d.copy(sources, RS_Vector{7, 3});
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{300, 300}));

    const QList<RS_Entity*> all = d.live();
    REQUIRE(all.size() == 2 * sources.size());
    for (int i = 0; i < sources.size(); ++i) {
        INFO("entity " << i);
        const RS_Entity* copy = all.at(sources.size() + i);
        REQUIRE(copy->rtti() == sources.at(i)->rtti());
        if (copy->rtti() == RS2::EntityInsert) {
            checkSameAngle(angles[static_cast<std::size_t>(i)], static_cast<const RS_Insert*>(copy)->getAngle());
        }
        checkTranslated(before[static_cast<std::size_t>(i)], linesOf(copy), RS_Vector{293, 297});
    }
}

TEST_CASE("Pasting with a rotation adds it to the insert's own angle", "[copy][paste][insert][2957]") {
    for (const double pasteDegrees : {90.0, 25.0, -60.0}) {
        INFO("paste rotated by " << pasteDegrees);
        Drawing d;
        d.addLBlock("L");
        const double angle = RS_Math::deg2rad(30.0);
        const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle, RS_Vector{2, 2});
        const std::vector<Segment> before = linesOf(original);

        d.copy(d.live(RS2::EntityInsert));
        d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}, 1.0, RS_Math::deg2rad(pasteDegrees)));

        const RS_Insert* pasted = onlyNewInsert(d, original);
        checkSameAngle(angle + RS_Math::deg2rad(pasteDegrees), pasted->getAngle());
        // the same as rotating the copied geometry about the origin, then moving it
        std::vector<Segment> rotated = before;
        for (Segment& s : rotated) {
            s.first.rotate(RS_Vector{0, 0}, RS_Math::deg2rad(pasteDegrees));
            s.second.rotate(RS_Vector{0, 0}, RS_Math::deg2rad(pasteDegrees));
        }
        checkTranslated(rotated, linesOf(pasted), RS_Vector{100, 20});
    }
}

TEST_CASE("Pasting with a scale scales the insert's own scale", "[copy][paste][insert][2957]") {
    Drawing d;
    d.addLBlock("L");
    const double angle = RS_Math::deg2rad(30.0);
    const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle);
    const std::vector<Segment> before = linesOf(original);

    d.copy(d.live(RS2::EntityInsert));
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}, 2.5, 0.0));

    const RS_Insert* pasted = onlyNewInsert(d, original);
    checkSameAngle(angle, pasted->getAngle());
    CHECK(near(pasted->getScale().x, 2.5));
    CHECK(near(pasted->getScale().y, 2.5));
    std::vector<Segment> scaled = before;
    for (Segment& s : scaled) {
        s.first.scale(RS_Vector{0, 0}, RS_Vector{2.5, 2.5});
        s.second.scale(RS_Vector{0, 0}, RS_Vector{2.5, 2.5});
    }
    checkTranslated(scaled, linesOf(pasted), RS_Vector{100, 20});
}

TEST_CASE("A block inside a block keeps its angle when the outer insert is pasted", "[copy][paste][insert][2957]") {
    Drawing d;
    d.addLBlock("L");
    d.addBlock("Outer", [](RS_Block& block) {
        auto* inner = new RS_Insert(&block, RS_InsertData("L", RS_Vector{4, 2}, RS_Vector{1, 1}, RS_Math::deg2rad(40.0), 1, 1, RS_Vector{0, 0}));
        block.addEntity(inner);
    });
    const RS_Insert* original = d.addInsert("Outer", RS_Vector{5, 5}, RS_Math::deg2rad(70.0));
    const std::vector<Segment> before = linesOf(original);
    REQUIRE(!before.empty());

    d.copy(d.live(RS2::EntityInsert));
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));

    const RS_Insert* pasted = onlyNewInsert(d, original);
    checkSameAngle(RS_Math::deg2rad(70.0), pasted->getAngle());
    checkTranslated(before, linesOf(pasted), RS_Vector{100, 20});
}

TEST_CASE("An insert pasted into another drawing keeps its angle", "[copy][paste][insert][2957]") {
    Drawing source;
    source.addLBlock("L");
    const RS_Insert* original = source.addInsert("L", RS_Vector{5, 5}, RS_Math::deg2rad(30.0), RS_Vector{1.5, 1.5});
    const std::vector<Segment> before = linesOf(original);
    source.copy(source.live(RS2::EntityInsert));

    Drawing destination;
    destination.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));

    const QList<RS_Entity*> inserts = destination.live(RS2::EntityInsert);
    REQUIRE(inserts.size() == 1);
    const auto* pasted = static_cast<const RS_Insert*>(inserts.first());
    checkSameAngle(RS_Math::deg2rad(30.0), pasted->getAngle());
    CHECK(near(pasted->getScale().x, 1.5));
    checkTranslated(before, linesOf(pasted), RS_Vector{100, 20});
}

TEST_CASE("Pasting twice puts two identical inserts", "[copy][paste][insert][2957]") {
    Drawing d;
    d.addLBlock("L");
    const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, RS_Math::deg2rad(30.0));
    const std::vector<Segment> before = linesOf(original);
    d.copy(d.live(RS2::EntityInsert));
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 0}));
    d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{0, 100}));

    const QList<RS_Entity*> inserts = d.live(RS2::EntityInsert);
    REQUIRE(inserts.size() == 3);
    checkTranslated(before, linesOf(inserts.at(1)), RS_Vector{100, 0});
    checkTranslated(before, linesOf(inserts.at(2)), RS_Vector{0, 100});
    checkSameAngle(RS_Math::deg2rad(30.0), static_cast<const RS_Insert*>(inserts.at(1))->getAngle());
    checkSameAngle(RS_Math::deg2rad(30.0), static_cast<const RS_Insert*>(inserts.at(2))->getAngle());
}

TEST_CASE("An insert pastes with its angle and place at every whole degree", "[copy][paste][insert][2957]") {
    // a bare epsilon in the source-edit check refused the paste's move at about 6% of angles
    // (186, 204, 217, ... degrees), which left the copy stacked on the original
    int wrong = 0;
    for (int degrees = 0; degrees < 360; ++degrees) {
        Drawing d;
        d.addLBlock("L");
        const double angle = RS_Math::deg2rad(degrees);
        const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle);
        const std::vector<Segment> before = linesOf(original);
        d.copy(d.live(RS2::EntityInsert), RS_Vector{5, 5});
        d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));

        const RS_Insert* pasted = onlyNewInsert(d, original);
        bool ok = std::abs(std::remainder(pasted->getAngle() - angle, 2.0 * M_PI)) < 1e-9
            && std::abs(pasted->getInsertionPoint().x - 100.0) < 1e-9 && std::abs(pasted->getInsertionPoint().y - 20.0) < 1e-9;
        const std::vector<Segment> after = linesOf(pasted);
        ok = ok && after.size() == before.size();
        for (std::size_t i = 0; ok && i < before.size(); ++i) {
            ok = (after[i].first - (before[i].first + RS_Vector{95, 15})).squared() < 1e-12
                && (after[i].second - (before[i].second + RS_Vector{95, 15})).squared() < 1e-12;
        }
        if (!ok) {
            ++wrong;
            WARN("wrong at " << degrees << " degrees");
        }
    }
    CHECK(wrong == 0);
}

TEST_CASE("Nested inserts paste with their expansion across a grid of pairs of angles", "[copy][paste][insert][2957]") {
    // an outer insert at 70 degrees over an inner one at 40 pasted with no children: the
    // edits before the paste rebuilt the outer scale a ulp off 1, and the composed columns
    // then looked sheared to the expansion
    int wrong = 0;
    int cases = 0;
    for (int outerDegrees = 0; outerDegrees < 360; outerDegrees += 13) {
        for (int innerDegrees = 0; innerDegrees < 360; innerDegrees += 17) {
            Drawing d;
            d.addLBlock("L");
            d.addBlock("Outer", [innerDegrees](RS_Block& block) {
                block.addEntity(new RS_Insert(&block, RS_InsertData("L", RS_Vector{4, 2}, RS_Vector{1, 1}, RS_Math::deg2rad(innerDegrees), 1, 1, RS_Vector{0, 0})));
            });
            const RS_Insert* original = d.addInsert("Outer", RS_Vector{5, 5}, RS_Math::deg2rad(outerDegrees));
            const std::vector<Segment> before = linesOf(original);
            d.copy(d.live(RS2::EntityInsert), RS_Vector{3, 1});
            d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));
            const RS_Insert* pasted = onlyNewInsert(d, original);
            const std::vector<Segment> after = linesOf(pasted);
            bool ok = after.size() == before.size() && !before.empty();
            for (std::size_t i = 0; ok && i < before.size(); ++i) {
                ok = (after[i].first - (before[i].first + RS_Vector{97, 19})).squared() < 1e-12
                    && (after[i].second - (before[i].second + RS_Vector{97, 19})).squared() < 1e-12;
            }
            ++cases;
            if (!ok) {
                ++wrong;
                WARN("wrong at outer " << outerDegrees << ", inner " << innerDegrees);
            }
        }
    }
    CHECK(cases > 500);
    CHECK(wrong == 0);
}

TEST_CASE("Pasting rotated inserts with a scale and a rotation keeps them where the copy puts them", "[copy][paste][insert][2957]") {
    // a scale of 25.4 and a 37 degree rotation: four edits of the clone, about 30% of angles
    // had one refused
    int wrong = 0;
    for (int degrees = 0; degrees < 360; degrees += 3) {
        Drawing d;
        d.addLBlock("L");
        const double angle = RS_Math::deg2rad(degrees);
        const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, angle);
        const std::vector<Segment> before = linesOf(original);
        d.copy(d.live(RS2::EntityInsert), RS_Vector{5, 5});
        d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}, 25.4, RS_Math::deg2rad(37.0)));
        const RS_Insert* pasted = onlyNewInsert(d, original);
        bool ok = std::abs(std::remainder(pasted->getAngle() - angle - RS_Math::deg2rad(37.0), 2.0 * M_PI)) < 1e-9
            && std::abs(pasted->getScale().x - 25.4) < 1e-9;
        const std::vector<Segment> after = linesOf(pasted);
        ok = ok && after.size() == before.size();
        for (std::size_t i = 0; ok && i < before.size(); ++i) {
            // about the reference point, scaled, turned about the origin, then moved to the paste point
            RS_Vector start = (before[i].first - RS_Vector{5, 5}) * 25.4;
            RS_Vector end = (before[i].second - RS_Vector{5, 5}) * 25.4;
            start.rotate(RS_Vector{0, 0}, RS_Math::deg2rad(37.0));
            end.rotate(RS_Vector{0, 0}, RS_Math::deg2rad(37.0));
            ok = (after[i].first - (start + RS_Vector{100, 20})).squared() < 1e-9
                && (after[i].second - (end + RS_Vector{100, 20})).squared() < 1e-9;
        }
        if (!ok) {
            ++wrong;
            WARN("wrong at " << degrees << " degrees");
        }
    }
    CHECK(wrong == 0);
}

TEST_CASE("Pasting into a drawing in other units scales inserts at every angle", "[copy][paste][insert][units][2957]") {
    // inches into millimetres: the paste scales by 25.4 on its own, and turns nothing
    int wrong = 0;
    for (int degrees = 0; degrees < 360; degrees += 3) {
        Drawing source;
        source.m_graphic.setUnit(RS2::Inch);
        source.addLBlock("L");
        const double angle = RS_Math::deg2rad(degrees);
        const RS_Insert* original = source.addInsert("L", RS_Vector{5, 5}, angle, RS_Vector{1, 1}, 3, 2, RS_Vector{15, 8});
        const std::vector<Segment> before = linesOf(original);
        source.copy(source.live(RS2::EntityInsert), RS_Vector{5, 5});

        Drawing destination;
        destination.m_graphic.setUnit(RS2::Millimeter);
        destination.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}));
        const QList<RS_Entity*> inserts = destination.live(RS2::EntityInsert);
        REQUIRE(inserts.size() == 1);
        const auto* pasted = static_cast<const RS_Insert*>(inserts.first());
        bool ok = std::abs(std::remainder(pasted->getAngle() - angle, 2.0 * M_PI)) < 1e-9
            && near(pasted->getScale().x, 25.4) && near(pasted->getScale().y, 25.4)
            && pasted->getCols() == 3 && pasted->getRows() == 2;
        const std::vector<Segment> after = linesOf(pasted);
        ok = ok && after.size() == before.size();
        for (std::size_t i = 0; ok && i < before.size(); ++i) {
            const RS_Vector start = (before[i].first - RS_Vector{5, 5}) * 25.4 + RS_Vector{100, 20};
            const RS_Vector end = (before[i].second - RS_Vector{5, 5}) * 25.4 + RS_Vector{100, 20};
            ok = (after[i].first - start).squared() < 1e-9 && (after[i].second - end).squared() < 1e-9;
        }
        if (!ok) {
            ++wrong;
            WARN("wrong at " << degrees << " degrees");
        }
    }
    CHECK(wrong == 0);
}

TEST_CASE("A mirrored insert pasted with a scale and a rotation keeps its geometry", "[copy][paste][insert][2957]") {
    // the stored fields of a mirrored insert are re-expressed when the paste turns or scales it (a
    // mirror in x is a mirror in y turned half a way), so the geometry is what is checked
    for (const RS_Vector& scale : {RS_Vector{-1, 1}, RS_Vector{1, -2}, RS_Vector{-1.5, 0.5}}) {
        for (int degrees = 0; degrees < 360; degrees += 17) {
            Drawing d;
            d.addLBlock("L");
            const RS_Insert* original = d.addInsert("L", RS_Vector{5, 5}, RS_Math::deg2rad(degrees), scale);
            const std::vector<Segment> before = linesOf(original);
            d.copy(d.live(RS2::EntityInsert), RS_Vector{5, 5});
            d.paste(LC_CopyUtils::RS_PasteData(RS_Vector{100, 20}, 2.0, RS_Math::deg2rad(10.0)));
            const RS_Insert* pasted = onlyNewInsert(d, original);
            std::vector<Segment> expected = before;
            for (Segment& segment : expected) {
                for (RS_Vector* point : {&segment.first, &segment.second}) {
                    *point = (*point - RS_Vector{5, 5}) * 2.0;
                    point->rotate(RS_Vector{0, 0}, RS_Math::deg2rad(10.0));
                    *point += RS_Vector{100, 20};
                }
            }
            INFO("scale " << scale.x << "," << scale.y << " at " << degrees << " degrees");
            checkTranslated(expected, linesOf(pasted), RS_Vector{0, 0});
        }
    }
}

TEST_CASE("Pasting rejects spline scale refusal without affecting its sibling",
          "[copy][paste][spline][scale-refusal]") {
    struct Case { double tolerance; double factor; bool accepted; };
    const Case cases[] = {
        {std::numeric_limits<double>::max(), 2.0, false},
        {std::numeric_limits<double>::denorm_min(), .25, false},
        {.125, 2.0, true},
        {.125, 1.0, true},
    };
    for (const auto& test : cases) {
        INFO("tolerance=" << test.tolerance << ", factor=" << test.factor);
        Drawing source;
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
        data.fitTolerance = test.tolerance;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1, 0}; data.fitEndTangent = {1, 0};
        auto* spline = new RS_Spline(&source.m_graphic, data);
        auto* line = new RS_Line(&source.m_graphic, RS_Vector{1, 1}, RS_Vector{2, 1});
        source.m_graphic.addEntity(spline); source.m_graphic.addEntity(line);
        const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
        source.copy({spline, line});
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        const RS_Spline* copied = nullptr;
        for (const RS_Entity* entity : *clipboard)
            if ((copied = dynamic_cast<const RS_Spline*>(entity))) break;
        REQUIRE(copied);
        const auto copiedFingerprint = RS_Spline::geometryFingerprint(copied->getData());
        const auto copiedChildren = copied->count();
        Drawing destination;
        destination.paste(LC_CopyUtils::RS_PasteData({100, 20}, test.factor, M_PI / 2));
        const auto pastedLines = destination.live(RS2::EntityLine);
        const auto pastedSplines = destination.live(RS2::EntitySpline);
        REQUIRE(pastedLines.size() == 1);
        REQUIRE(pastedSplines.size() == (test.accepted ? 1 : 0));
        const auto* pastedLine = static_cast<const RS_Line*>(pastedLines.front());
        CHECK(near(pastedLine->getStartpoint().x, 100 - test.factor));
        CHECK(near(pastedLine->getStartpoint().y, 20 + test.factor));
        if (test.accepted) {
            const auto* result = static_cast<const RS_Spline*>(pastedSplines.front());
            REQUIRE(result->hasCurrentFitDefinition());
            CHECK(near(result->getData().controlPoints.back().x, 100));
            CHECK(near(result->getData().controlPoints.back().y, 20 + 2 * test.factor));
            // Compare with the exact norm of the represented rotation
            // coefficients, including platforms whose libm rounds them
            // differently. The predecessor must no longer enclose it.
            using Exact = boost::multiprecision::cpp_rational;
            const Exact c{std::cos(M_PI / 2)}, s{std::sin(M_PI / 2)};
            const Exact base{.125 * test.factor};
            const Exact norm2 = c*c + s*s;
            const Exact required2 = base*base*(norm2 > 1 ? norm2 : Exact{1});
            const double resultTolerance = result->getData().fitTolerance;
            const Exact bound{resultTolerance};
            const Exact predecessor{std::nextafter(resultTolerance, 0.0)};
            CHECK(bound*bound >= required2);
            CHECK(predecessor*predecessor < required2);
        }
        CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
        CHECK(spline->hasCurrentFitDefinition());
        CHECK(RS_Spline::geometryFingerprint(copied->getData()) == copiedFingerprint);
        CHECK(copied->count() == copiedChildren);
        CHECK(copied->hasCurrentFitDefinition());
        REQUIRE(destination.m_graphic.undo());
        CHECK(destination.live().empty());
        REQUIRE(destination.m_graphic.redo());
        CHECK(destination.live(RS2::EntityLine).size() == 1);
        CHECK(destination.live(RS2::EntitySpline).size() == (test.accepted ? 1 : 0));
    }
}

TEST_CASE("Pasting an owned group discards the complete clone if a spline refuses scale",
          "[copy][paste][spline][scale-refusal]") {
    for (const bool refuse : {false, true}) {
        INFO("refuse=" << refuse);
        Drawing source;
        auto* group = new RS_EntityContainer(&source.m_graphic);
        auto* nested = new RS_EntityContainer(group);
        auto* childLine = new RS_Line(nested, RS_Vector{1, 0}, RS_Vector{2, 0});
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = refuse ? std::numeric_limits<double>::max() : .125;
        auto* spline = new RS_Spline(nested, data);
        nested->addEntity(childLine); nested->addEntity(spline); group->addEntity(nested);
        group->calculateBorders();
        source.m_graphic.addEntity(group);
        auto* sibling = new RS_Line(&source.m_graphic, RS_Vector{3, 1}, RS_Vector{4, 1});
        source.m_graphic.addEntity(sibling);
        const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
        source.copy({group, sibling});
        Drawing destination;
        destination.paste(LC_CopyUtils::RS_PasteData({100, 20}, 2.0, 0.0));
        CHECK(destination.live(RS2::EntityLine).size() == 1);
        const auto groups = destination.live(RS2::EntityContainer);
        REQUIRE(groups.size() == (refuse ? 0 : 1));
        if (!refuse) {
            const auto* pastedGroup = static_cast<const RS_EntityContainer*>(groups.front());
            REQUIRE(pastedGroup->count() == 1);
            const auto* pastedNested = dynamic_cast<const RS_EntityContainer*>(pastedGroup->entityAt(0));
            REQUIRE(pastedNested); REQUIRE(pastedNested->count() == 2);
            const auto* result = dynamic_cast<const RS_Spline*>(pastedNested->entityAt(1));
            REQUIRE(result);
            CHECK(near(result->getData().controlPoints.back().x, 104));
            CHECK(near(result->getData().controlPoints.back().y, 20));
            CHECK(result->getData().fitTolerance == .25);
        }
        CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
        CHECK(near(childLine->getStartpoint().x, 1));
        CHECK(group->count() == 1); CHECK(nested->count() == 2);
    }
}

TEST_CASE("Pasting a hatch refuses the whole copy when a spline loop cannot scale",
          "[copy][paste][spline][scale-refusal][hatch]") {
    for (const bool refuse : {false, true}) {
        INFO("refuse=" << refuse);
        Drawing source;
        auto* hatch = new RS_Hatch(&source.m_graphic, RS_HatchData{true, 1.0, 0.0, "SOLID"});
        auto* loop = new RS_EntityContainer(hatch);
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {1, 0}, {2, 0}};
        data.fitTolerance = refuse ? std::numeric_limits<double>::max() : .125;
        auto* spline = new RS_Spline(loop, data);
        loop->addEntity(spline);
        loop->addEntity(new RS_Line(loop, {2, 0}, {2, 2}));
        loop->addEntity(new RS_Line(loop, {2, 2}, {0, 2}));
        loop->addEntity(new RS_Line(loop, {0, 2}, {0, 0}));
        hatch->addEntity(loop); hatch->update();
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        source.m_graphic.addEntity(hatch);
        auto* line = new RS_Line(&source.m_graphic, RS_Vector{3, 1}, RS_Vector{4, 1});
        source.m_graphic.addEntity(line);
        const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
        const auto sourceScale = hatch->getData().scale;
        source.copy({hatch, line});
        Drawing destination;
        destination.paste(LC_CopyUtils::RS_PasteData({100, 20}, 2.0, 0.0));
        const auto lines = destination.live(RS2::EntityLine);
        const auto hatches = destination.live(RS2::EntityHatch);
        REQUIRE(lines.size() == 1);
        REQUIRE(hatches.size() == (refuse ? 0 : 1));
        CHECK(near(lines.front()->getStartpoint().x, 106));
        if (!refuse) {
            const auto* result = static_cast<const RS_Hatch*>(hatches.front());
            CHECK(result->getUpdateError() == RS_Hatch::HATCH_OK);
            CHECK(result->getData().scale == 2.0);
            CHECK(near(result->getMin().x, 100)); CHECK(near(result->getMin().y, 20));
            CHECK(near(result->getMax().x, 104)); CHECK(near(result->getMax().y, 24));
        }
        CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
        CHECK(spline->hasCurrentFitDefinition());
        CHECK(hatch->getData().scale == sourceScale);
        REQUIRE(destination.m_graphic.undo());
        CHECK(destination.live().empty());
        REQUIRE(destination.m_graphic.redo());
        CHECK(destination.live(RS2::EntityHatch).size() == (refuse ? 0 : 1));
        CHECK(destination.live(RS2::EntityLine).size() == 1);
    }
}

TEST_CASE("Copy and paste refuse borrowed hatch subtrees before cloning",
          "[copy][paste][spline][scale-refusal][hatch][borrowed]") {
    struct BorrowedHatch {
        RS_Hatch* hatch;
        RS_EntityContainer* loop;
        RS_Spline* spline;
        bool hatchBorrowed;
        std::vector<std::unique_ptr<RS_Entity>> borrowedChildren;

        BorrowedHatch(RS_Graphic& graphic, const bool borrowHatch)
            : hatch(new RS_Hatch(&graphic, RS_HatchData{true, 1.0, 0.0, "SOLID"})),
              loop(new RS_EntityContainer(hatch)), spline(nullptr), hatchBorrowed(borrowHatch) {
            RS_SplineData data{1, false};
            data.controlPoints = {{0, 0}, {2, 0}};
            data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
            data.fitPoints = {{0, 0}, {1, 0}, {2, 0}}; data.fitTolerance = .125;
            spline = new RS_Spline(loop, data);
            auto* a = new RS_Line(loop, {2, 0}, {2, 2});
            auto* b = new RS_Line(loop, {2, 2}, {0, 2});
            auto* c = new RS_Line(loop, {0, 2}, {0, 0});
            loop->addEntity(spline); loop->addEntity(a); loop->addEntity(b); loop->addEntity(c);
            hatch->addEntity(loop); hatch->update();
            graphic.addEntity(hatch);
            if (hatchBorrowed) {
                hatch->setOwner(false);
            } else {
                loop->setOwner(false);
                borrowedChildren.emplace_back(spline);
                borrowedChildren.emplace_back(a); borrowedChildren.emplace_back(b); borrowedChildren.emplace_back(c);
            }
        }
        ~BorrowedHatch() {
            // Detach borrowed storage before its separate owner releases it.
            if (hatchBorrowed) { hatch->clear(); delete loop; }
            else loop->clear();
        }
    };

    for (const bool borrowHatch : {false, true}) {
        INFO("borrowHatch=" << borrowHatch);
        Drawing source;
        BorrowedHatch borrowed{source.m_graphic, borrowHatch};
        auto* line = new RS_Line(&source.m_graphic, RS_Vector{3, 1}, RS_Vector{4, 1});
        source.m_graphic.addEntity(line);
        REQUIRE(borrowed.hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        const auto fingerprint = RS_Spline::geometryFingerprint(borrowed.spline->getData());
        const auto low = borrowed.hatch->getMin(), high = borrowed.hatch->getMax();
        source.m_graphic.select(QList<RS_Entity*>{borrowed.hatch, line}, true);
        QList<RS_Entity*> selection{borrowed.hatch, line};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        source.m_graphic.select(selection, false);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == line);
        CHECK(RS_Spline::geometryFingerprint(borrowed.spline->getData()) == fingerprint);
        CHECK(borrowed.hatch->getMin().distanceTo(low) == 0.0);
        CHECK(borrowed.hatch->getMax().distanceTo(high) == 0.0);
        CHECK(borrowed.hatch->entityAt(0) == borrowed.loop);
        CHECK(borrowed.loop->entityAt(0) == borrowed.spline);

        // Install a borrowed subtree directly into the clipboard to exercise
        // paste independently of the copy guard above.
        auto* clipboard = RS_Clipboard::instance(); clipboard->clear();
        auto* graphic = clipboard->getGraphic(); REQUIRE(graphic);
        {
            BorrowedHatch clipboardHatch{*graphic, borrowHatch};
            auto* clipboardLine = new RS_Line(graphic, RS_Vector{3, 1}, RS_Vector{4, 1});
            graphic->addEntity(clipboardLine);
            const auto before = RS_Spline::geometryFingerprint(clipboardHatch.spline->getData());
            const auto clipboardLow = clipboardHatch.hatch->getMin();
            const auto clipboardHigh = clipboardHatch.hatch->getMax();
            Drawing destination;
            destination.paste(LC_CopyUtils::RS_PasteData({100, 20}, 2.0, 0.0));
            CHECK(destination.live(RS2::EntityHatch).empty());
            REQUIRE(destination.live(RS2::EntityLine).size() == 1);
            CHECK(near(destination.live(RS2::EntityLine).front()->getStartpoint().x, 106));
            CHECK(RS_Spline::geometryFingerprint(clipboardHatch.spline->getData()) == before);
            CHECK(clipboardHatch.hatch->getMin().distanceTo(clipboardLow) == 0.0);
            CHECK(clipboardHatch.hatch->getMax().distanceTo(clipboardHigh) == 0.0);
            CHECK(clipboardHatch.hatch->entityAt(0) == clipboardHatch.loop);
            CHECK(clipboardHatch.loop->entityAt(0) == clipboardHatch.spline);
        }
        clipboard->clear();
    }
}

TEST_CASE("Hatch clone guard permits non-hatch borrowed and shared children",
          "[copy][paste][spline][scale-refusal][hatch][borrowed]") {
    RS_Line borrowed(nullptr, RS_Vector{1, 2}, RS_Vector{3, 4});
    RS_EntityContainer first(nullptr, false), second(nullptr, false);
    RS_EntityContainer group(nullptr, false);
    first.addEntity(&borrowed);
    second.addEntity(&borrowed);
    group.addEntity(&first);
    group.addEntity(&second);
    CHECK(LC_OffsetCurveTransform::canCloneOwnedHatches(group));
    CHECK(group.count() == 2);
    CHECK(first.entityAt(0) == &borrowed);
    CHECK(second.entityAt(0) == &borrowed);
    group.clear();
}

TEST_CASE("Copy and paste refuse an owned hatch through a borrowed ancestor",
          "[copy][paste][spline][scale-refusal][hatch][borrowed]") {
    struct Fixture {
        RS_EntityContainer* group;
        std::unique_ptr<RS_Hatch> hatch;
        RS_EntityContainer* loop;
        RS_Line* edge;
        explicit Fixture(RS_Graphic& graphic)
            : group(new RS_EntityContainer(&graphic, false)),
              hatch(std::make_unique<RS_Hatch>(group, RS_HatchData{true, 1.0, 0.0, "SOLID"})),
              loop(new RS_EntityContainer(hatch.get())),
              edge(new RS_Line(loop, RS_Vector{0, 0}, RS_Vector{2, 0})) {
            loop->addEntity(edge);
            loop->addEntity(new RS_Line(loop, {2, 0}, {2, 2}));
            loop->addEntity(new RS_Line(loop, {2, 2}, {0, 2}));
            loop->addEntity(new RS_Line(loop, {0, 2}, {0, 0}));
            hatch->addEntity(loop); hatch->update();
            group->addEntity(hatch.get()); group->calculateBorders();
            graphic.addEntity(group);
        }
        ~Fixture() { group->clear(); }
    };
    Drawing source;
    Fixture borrowed{source.m_graphic};
    REQUIRE(borrowed.hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const auto start = borrowed.edge->getStartpoint(), end = borrowed.edge->getEndpoint();
    const auto low = borrowed.hatch->getMin(), high = borrowed.hatch->getMax();
    auto* sibling = new RS_Line(&source.m_graphic, RS_Vector{3, 1}, RS_Vector{4, 1});
    source.m_graphic.addEntity(sibling);
    CHECK_FALSE(LC_OffsetCurveTransform::canCloneOwnedHatches(*borrowed.group));
    QList<RS_Entity*> selection{borrowed.group, sibling};
    source.m_graphic.select(selection, true);
    const auto copied = LC_CopyUtils::copy({10, 10}, selection, &source.m_graphic);
    source.m_graphic.select(selection, false);
    REQUIRE(copied.size() == 1); CHECK(copied.front() == sibling);
    CHECK(borrowed.group->entityAt(0) == borrowed.hatch.get());
    CHECK(borrowed.hatch->entityAt(0) == borrowed.loop); CHECK(borrowed.loop->entityAt(0) == borrowed.edge);
    CHECK(borrowed.edge->getStartpoint().distanceTo(start) == 0.0);
    CHECK(borrowed.edge->getEndpoint().distanceTo(end) == 0.0);
    CHECK(borrowed.hatch->getMin().distanceTo(low) == 0.0);
    CHECK(borrowed.hatch->getMax().distanceTo(high) == 0.0);

    auto* clipboard = RS_Clipboard::instance(); clipboard->clear();
    auto* graphic = clipboard->getGraphic(); REQUIRE(graphic);
    {
        Fixture held{*graphic};
        auto* line = new RS_Line(graphic, RS_Vector{3, 1}, RS_Vector{4, 1}); graphic->addEntity(line);
        const auto heldStart = held.edge->getStartpoint(), heldEnd = held.edge->getEndpoint();
        const auto heldLow = held.hatch->getMin(), heldHigh = held.hatch->getMax();
        Drawing destination;
        // A zero factor is a legacy container no-op; without pre-clone
        // rejection the subsequent rotation and move would edit the source.
        destination.paste(LC_CopyUtils::RS_PasteData({100, 20}, 0.0, M_PI / 2));
        CHECK(destination.live(RS2::EntityContainer).empty());
        REQUIRE(destination.live(RS2::EntityLine).size() == 1);
        CHECK(held.group->entityAt(0) == held.hatch.get());
        CHECK(held.hatch->entityAt(0) == held.loop); CHECK(held.loop->entityAt(0) == held.edge);
        CHECK(held.edge->getStartpoint().distanceTo(heldStart) == 0.0);
        CHECK(held.edge->getEndpoint().distanceTo(heldEnd) == 0.0);
        CHECK(held.hatch->getMin().distanceTo(heldLow) == 0.0);
        CHECK(held.hatch->getMax().distanceTo(heldHigh) == 0.0);
    }
    clipboard->clear();
}

TEST_CASE("An entirely refused paste leaves destination tables and inserts unchanged",
          "[copy][paste][spline][scale-refusal][atomic]") {
    class CountingInsert final : public RS_Insert {
    public:
        CountingInsert(RS_EntityContainer* parent, const RS_InsertData& data) : RS_Insert(parent, data) {}
        void update() override { ++updates; RS_Insert::update(); }
        int updates = 0;
    };
    for (const bool addAcceptedSibling : {false, true}) {
        INFO("accepted sibling=" << addAcceptedSibling);
        Drawing source;
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = std::numeric_limits<double>::max();
        auto* spline = new RS_Spline(&source.m_graphic, data);
        source.m_graphic.addEntity(spline);
        QList<RS_Entity*> selected{spline};
        if (addAcceptedSibling) {
            auto* sibling = new RS_Line(&source.m_graphic, RS_Vector{1, 1}, RS_Vector{2, 1});
            source.m_graphic.addEntity(sibling); selected.append(sibling);
        }
        const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
        source.copy(selected);
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        const QString customName = QStringLiteral("PASTE_REFUSAL_CUSTOM_TYPE");
        auto* custom = new LC_LineType(customName); custom->pattern = {1.0, -0.5};
        REQUIRE(clipboard->addLineType(custom));
        Drawing destination; destination.addLBlock("L");
        auto* insert = new CountingInsert(&destination.m_graphic,
            RS_InsertData("L", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        destination.m_graphic.addEntity(insert); insert->update();
        REQUIRE(insert->count() > 0);
        RS_Entity* first = insert->entityAt(0);
        const auto beforeCount = destination.m_graphic.countLineTypes();
        REQUIRE_FALSE(destination.m_graphic.findLineType(customName));
        destination.m_graphic.setModified(false);
        insert->updates = 0;
        LC_DocumentModificationBatch batch;
        LC_CopyUtils::paste(LC_CopyUtils::RS_PasteData({100, 20}, 2.0, 0.0), &destination.m_graphic, batch);
        CHECK(batch.entitiesToAdd.size() == (addAcceptedSibling ? 1 : 0));
        CHECK(batch.entitiesToDelete.empty());
        CHECK((destination.m_graphic.findLineType(customName) != nullptr) == addAcceptedSibling);
        CHECK(destination.m_graphic.countLineTypes() == beforeCount + (addAcceptedSibling ? 1 : 0));
        CHECK(insert->updates == (addAcceptedSibling ? 1 : 0));
        if (!addAcceptedSibling) {
            CHECK_FALSE(destination.m_graphic.isModified());
            CHECK(insert->entityAt(0) == first);
        }
        CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
        CHECK(spline->hasCurrentFitDefinition());
        qDeleteAll(batch.entitiesToAdd);
    }
}

TEST_CASE("INSERT copy refresh is staged without changing the source",
          "[copy][paste][insert][staging][staged-refresh]") {
    for (const bool disabled : {false, true}) {
        INFO("disabled=" << disabled);
        Drawing source;
        auto* block = source.addBlock("Refresh", [](RS_Block& value) {
            value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
        });
        auto* insert = source.addInsert("Refresh", {5, 4}, 0);
        REQUIRE(insert->count() == 1);
        auto* oldChild = insert->entityAt(0);
        const auto low = insert->getMin(), high = insert->getMax();
        block->addEntity(new RS_Line(block, {0, 1}, {2, 1}));
        if (disabled) insert->setUpdateEnabled(false);
        source.m_graphic.select(QList<RS_Entity*>{insert}, true);
        QList<RS_Entity*> selection{insert};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == insert);
        CHECK(insert->count() == 1); CHECK(insert->entityAt(0) == oldChild);
        CHECK(insert->getMin() == low); CHECK(insert->getMax() == high);
        CHECK(insert->getFlag(RS2::FlagSelected));
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        REQUIRE(clipboard->count() == 1);
        const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0)); REQUIRE(result);
        CHECK(result->count() == (disabled ? 1 : 2));
        CHECK(clipboard->getMin() == result->getMin());
        CHECK(clipboard->getMax() == result->getMax());
    }
}

TEST_CASE("INSERT copy rejects an unsafe block without changing cached source",
          "[copy][paste][insert][staging][staged-refresh]") {
    for (const bool borrowedHatch : {false, true}) {
        INFO("borrowed hatch=" << borrowedHatch);
        Drawing source;
        auto* block = source.addBlock("Unsafe", [](RS_Block& value) {
            value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
        });
        auto* insert = source.addInsert("Unsafe", {5, 4}, 0, {2, 2});
        REQUIRE(insert->count() == 1);
        auto* child = insert->entityAt(0);
        const auto low = insert->getMin(), high = insert->getMax();
        RS_Hatch* hatch = nullptr;
        std::unique_ptr<RS_EntityContainer> borrowedLoop;
        if (borrowedHatch) {
            hatch = new RS_Hatch(block, RS_HatchData{true, 1, 0, "SOLID"});
            hatch->setOwner(false);
            borrowedLoop = std::make_unique<RS_EntityContainer>(hatch);
            borrowedLoop->addEntity(new RS_Line(borrowedLoop.get(), {0, 0}, {1, 0}));
            hatch->addEntity(borrowedLoop.get());
            block->addEntity(hatch);
        } else {
            RS_SplineData data{1, false};
            data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
            data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
            data.fitTolerance = std::numeric_limits<double>::max();
            block->addEntity(new RS_Spline(block, data));
        }
        auto* sibling = new RS_Line(&source.m_graphic, {9, 1}, {10, 1});
        source.m_graphic.addEntity(sibling);
        source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
        QList<RS_Entity*> selection{insert, sibling};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1); CHECK(copied.front() == sibling);
        CHECK(insert->count() == 1); CHECK(insert->entityAt(0) == child);
        CHECK(insert->getMin() == low); CHECK(insert->getMax() == high);
        CHECK(insert->getFlag(RS2::FlagSelected)); CHECK_FALSE(insert->isDeleted());
        auto* clipboard = RS_Clipboard::instance()->getGraphic(); REQUIRE(clipboard);
        CHECK(clipboard->findBlock("Unsafe") == nullptr);
        REQUIRE(clipboard->count() == 1); CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
        if (hatch) { CHECK(hatch->entityAt(0) == borrowedLoop.get()); hatch->clear(); }
    }
}

TEST_CASE("INSERT copy handles repeated nested block references and deferred expansion",
          "[copy][insert][staging]") {
    Drawing source;
    source.addBlock("Leaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    source.addBlock("Parent", [](RS_Block& block) {
        for (int i = 0; i < 2; ++i) {
            auto* nested = new RS_Insert(&block, RS_InsertData("Leaf", {double(i), 0}, {1, 1}, 0, 1, 1, {0, 0}));
            block.addEntity(nested);
        }
    });
    auto* insert = new RS_Insert(&source.m_graphic,
        RS_InsertData("Parent", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, nullptr, RS2::NoUpdate));
    source.m_graphic.addEntity(insert);
    REQUIRE(insert->count() == 0);
    source.m_graphic.select(QList<RS_Entity*>{insert}, true);
    QList<RS_Entity*> selection{insert};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(insert->count() == 0);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 1);
    const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
    REQUIRE(result);
    CHECK(result->count() == 2);
    CHECK(clipboard->findBlock("Parent") != nullptr);
    CHECK(clipboard->findBlock("Leaf") != nullptr);
}

TEST_CASE("INSERT copy rejects a borrowed deleted nested hatch without affecting siblings",
          "[copy][insert][staging]") {
    Drawing source;
    auto* block = source.addBlock("Parent", [](RS_Block& value) {
        value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
    });
    auto* insert = source.addInsert("Parent", {0, 0}, 0);
    auto* original = insert->entityAt(0);
    auto* group = new RS_EntityContainer(block);
    auto* hatch = new RS_Hatch(group, RS_HatchData{true, 1, 0, "SOLID"});
    hatch->setOwner(false);
    auto loop = std::make_unique<RS_EntityContainer>(hatch);
    loop->addEntity(new RS_Line(loop.get(), {0, 0}, {1, 0}));
    hatch->addEntity(loop.get());
    hatch->setFlag(RS2::FlagDeleted);
    group->addEntity(hatch);
    block->addEntity(group);
    auto* sibling = new RS_Line(&source.m_graphic, {5, 0}, {6, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
    QList<RS_Entity*> selection{insert, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(insert->entityAt(0) == original);
    CHECK(hatch->entityAt(0) == loop.get());
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("Parent") == nullptr);
    hatch->clear();
}

TEST_CASE("INSERT copy preflights a colliding spline before importing its layer",
          "[copy][insert][staging]") {
    Drawing firstSource;
    firstSource.addBlock("Collision", [](RS_Block& block) {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = std::numeric_limits<double>::max();
        block.addEntity(new RS_Spline(&block, data));
    });
    auto* accepted = firstSource.addInsert("Collision", {0, 0}, 0);
    Drawing secondSource;
    secondSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    auto* refused = secondSource.addInsert("Collision", {4, 0}, 0, {2, 2});
    auto* oldChild = refused->entityAt(0);
    auto* uniqueLayer = new RS_Layer("OnlySecond");
    secondSource.m_graphic.addLayer(uniqueLayer);
    refused->setLayer(uniqueLayer);
    auto* later = new RS_Line(&secondSource.m_graphic, {9, 0}, {10, 0});
    later->setLayer(uniqueLayer);
    secondSource.m_graphic.addEntity(later);
    firstSource.m_graphic.select(QList<RS_Entity*>{accepted}, true);
    secondSource.m_graphic.select(QList<RS_Entity*>{refused, later}, true);
    QList<RS_Entity*> refusedSelection{accepted, refused};
    const auto firstCopy = LC_CopyUtils::copy({0, 0}, refusedSelection, &firstSource.m_graphic);
    REQUIRE(firstCopy.size() == 1);
    CHECK(firstCopy.front() == accepted);
    auto* firstClipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(firstClipboard);
    CHECK(firstClipboard->count() == 1);
    CHECK(firstClipboard->findLayer("OnlySecond") == nullptr);

    QList<RS_Entity*> selection{accepted, refused, later};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &firstSource.m_graphic);
    REQUIRE(copied.size() == 2);
    CHECK(copied.contains(accepted));
    CHECK_FALSE(copied.contains(refused));
    CHECK(copied.contains(later));
    CHECK(refused->entityAt(0) == oldChild);
    CHECK_FALSE(refused->isDeleted());
    CHECK_FALSE(later->isDeleted());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 2);
    CHECK(clipboard->findBlock("Collision") != nullptr);
    // The independent accepted sibling imports its own layer afterward.
    CHECK(clipboard->findLayer("OnlySecond") != nullptr);
    const auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
    REQUIRE(result);
    CHECK(result->count() == 1);
    CHECK(result->entityAt(0)->rtti() == RS2::EntitySpline);
}

TEST_CASE("INSERT copy rejects a borrowed non-hatch block container",
          "[copy][insert][staging]") {
    Drawing source;
    auto* block = source.addBlock("Borrowed", [](RS_Block& value) {
        value.addEntity(new RS_Line(&value, {0, 0}, {2, 0}));
    });
    auto* insert = source.addInsert("Borrowed", {0, 0}, 0);
    auto* original = insert->entityAt(0);
    auto* group = new RS_EntityContainer(block);
    group->setOwner(false);
    auto borrowedLine = std::make_unique<RS_Line>(group, RS_Vector{0, 1}, RS_Vector{1, 1});
    group->addEntity(borrowedLine.get());
    block->addEntity(group);
    auto* sibling = new RS_Line(&source.m_graphic, {5, 0}, {6, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{insert, sibling}, true);
    QList<RS_Entity*> selection{insert, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(insert->entityAt(0) == original);
    CHECK(group->entityAt(0) == borrowedLine.get());
    CHECK(RS_Clipboard::instance()->getGraphic()->findBlock("Borrowed") == nullptr);
    group->clear();
}

TEST_CASE("INSERT copy uses the first clipboard definition for a name collision",
          "[copy][insert][staging]") {
    Drawing firstSource;
    firstSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    auto* first = firstSource.addInsert("Collision", {0, 0}, 0);
    Drawing secondSource;
    secondSource.addBlock("Collision", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {5, 0}));
    });
    auto* second = secondSource.addInsert("Collision", {10, 0}, 0);
    firstSource.m_graphic.select(QList<RS_Entity*>{first}, true);
    secondSource.m_graphic.select(QList<RS_Entity*>{second}, true);
    QList<RS_Entity*> selection{first, second};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &firstSource.m_graphic);
    REQUIRE(copied.size() == 2);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 2);
    auto* result = dynamic_cast<const RS_Insert*>(clipboard->entityAt(1));
    REQUIRE(result);
    const auto segments = linesOf(result);
    REQUIRE(segments.size() == 1);
    CHECK(near(segments.front().first.x, 10));
    CHECK(near(segments.front().second.x, 12));
}

TEST_CASE("INSERT copy accepts a wide shallow block graph",
          "[copy][insert][staging]") {
    Drawing source;
    constexpr int width = 257;
    for (int i = 0; i < width; ++i) {
        source.addBlock(QString("Leaf%1").arg(i), [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
    }
    source.addBlock("Wide", [](RS_Block& block) {
        for (int i = 0; i < width; ++i) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData(QString("Leaf%1").arg(i), {0, 0}, {1, 1}, 0, 1, 1, {0, 0})));
        }
    });
    auto* insert = new RS_Insert(&source.m_graphic,
        RS_InsertData("Wide", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}, nullptr, RS2::NoUpdate));
    source.m_graphic.addEntity(insert);
    insert->setUpdateEnabled(false);
    source.m_graphic.select(QList<RS_Entity*>{insert}, true);
    QList<RS_Entity*> selection{insert};
    CHECK(LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic).size() == 1);
    CHECK(RS_Clipboard::instance()->getGraphic()->countBlocks() == width + 1);
    CHECK(insert->count() == 0);
}

TEST_CASE("INSERT copy preflight permits later valid definitions and siblings",
          "[copy][insert][staging]") {
    Drawing first;
    first.addBlock("Shared", [](RS_Block& block) {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}}; data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1}; data.fitPoints = {{0, 0}, {2, 0}};
        data.fitTolerance = std::numeric_limits<double>::max();
        block.addEntity(new RS_Spline(&block, data));
    });
    auto* accepted = first.addInsert("Shared", {0, 0}, 0);
    Drawing second;
    second.addBlock("Shared", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
    });
    second.addBlock("Rejected", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("Shared", {0, 0}, {1, 1}, 0, 1, 1, {0, 0})));
    });
    auto* refused = second.addInsert("Rejected", {0, 0}, 0, {2, 2});
    Drawing third;
    third.addBlock("Rejected", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {9, 0}));
    });
    auto* later = third.addInsert("Rejected", {0, 0}, 0);
    auto* independent = new RS_Line(&third.m_graphic, {10, 0}, {11, 0});
    third.m_graphic.addEntity(independent);
    first.m_graphic.select(QList<RS_Entity*>{accepted}, true);
    second.m_graphic.select(QList<RS_Entity*>{refused}, true);
    third.m_graphic.select(QList<RS_Entity*>{later, independent}, true);
    QList<RS_Entity*> refusedSelection{accepted, refused};
    const auto firstCopy = LC_CopyUtils::copy({0, 0}, refusedSelection, &first.m_graphic);
    REQUIRE(firstCopy.size() == 1);
    CHECK(firstCopy.front() == accepted);
    auto* firstClipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(firstClipboard);
    CHECK(firstClipboard->count() == 1);
    CHECK(firstClipboard->findBlock("Rejected") == nullptr);

    QList<RS_Entity*> selection{accepted, refused, later, independent};
    const auto copied = LC_CopyUtils::copy({0, 0}, selection, &first.m_graphic);
    REQUIRE(copied.size() == 3);
    CHECK(copied.contains(accepted)); CHECK_FALSE(copied.contains(refused));
    CHECK(copied.contains(later)); CHECK(copied.contains(independent));
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard->count() == 3);
    auto* copiedBlock = clipboard->findBlock("Rejected");
    REQUIRE(copiedBlock);
    REQUIRE(copiedBlock->count() == 1);
    const auto* copiedLine = dynamic_cast<const RS_Line*>(copiedBlock->entityAt(0));
    REQUIRE(copiedLine);
    CHECK(copiedLine->getEndpoint() == RS_Vector(9, 0));
    CHECK_FALSE(refused->isDeleted());
    CHECK_FALSE(later->isDeleted());
    CHECK_FALSE(independent->isDeleted());
}

TEST_CASE("INSERT copy transfers definitions nested inside owned blocks",
          "[copy][insert][staging][nested-owned-block]") {
    std::vector<Segment> expected;
    {
        Drawing source;
        source.addBlock("GroupLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 1}));
        });
        source.addBlock("GroupParent", [](RS_Block& block) {
            auto* group = new RS_Block(&block, RS_BlockData("EmbeddedBlock", {0, 0}, false));
            auto* nested = new RS_Insert(group,
                RS_InsertData("GroupLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            group->addEntity(nested);
            block.addEntity(group);
        });
        auto* insert = source.addInsert("GroupParent", {7, 9}, 0);
        expected = linesOf(insert);
        REQUIRE(expected.size() == 1);
        source.m_graphic.select(QList<RS_Entity*>{insert}, true);
        QList<RS_Entity*> selection{insert};
        const auto copied = LC_CopyUtils::copy({0, 0}, selection, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        REQUIRE(clipboard->findBlock("GroupLeaf") != nullptr);
        REQUIRE(clipboard->count() == 1);
        checkTranslated(expected, linesOf(clipboard->entityAt(0)), {0, 0});
    }
    // The clipboard and destination definitions must outlive the source drawing.
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    clipboard->updateInserts();
    REQUIRE(clipboard->count() == 1);
    checkTranslated(expected, linesOf(clipboard->entityAt(0)), {0, 0});
    Drawing destination;
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    checkTranslated(expected, linesOf(pasted.front()), {0, 0});
}

TEST_CASE("Copying INSERTs with explicit block sources preserves pen inheritance",
          "[copy][insert][block-source][pen-inheritance]") {
    for (const RS_Pen sourcePen : {
            RS_Pen(RS2::FlagByLayer, RS2::WidthByLayer, RS2::LineByLayer),
            RS_Pen(RS2::FlagByBlock, RS2::WidthByBlock, RS2::LineByBlock)}) {
        RS_Pen expected;
        {
            Drawing library;
            auto* block = library.addBlock("PenSource", [](RS_Block& value) {
                auto* line = new RS_Line(&value, {0, 0}, {2, 0});
                line->setPen(RS_Pen(RS2::FlagByBlock, RS2::WidthByBlock, RS2::LineByBlock));
                value.addEntity(line);
            });
            REQUIRE(block);
            Drawing source;
            auto* insert = new RS_Insert(&source.m_graphic,
                RS_InsertData("PenSource", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}, library.m_graphic.getBlockList()));
            insert->setPen(sourcePen);
            source.m_graphic.addEntity(insert);
            insert->update();
            REQUIRE(insert->count() == 1);
            expected = insert->entityAt(0)->getPen(false);
            source.copy({insert});
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            REQUIRE(clipboard);
            REQUIRE(clipboard->count() == 1);
            const auto* copied = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copied);
            REQUIRE(copied->count() == 1);
            const auto actual = copied->entityAt(0)->getPen(false);
            CHECK(actual.getColor().getFlags() == expected.getColor().getFlags());
            CHECK(actual.getWidth() == expected.getWidth());
            CHECK(actual.getLineType() == expected.getLineType());
        }
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copied = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copied);
        REQUIRE(copied->tryRefresh());
        REQUIRE(copied->count() == 1);
        const auto actual = copied->entityAt(0)->getPen(false);
        CHECK(actual.getColor().getFlags() == expected.getColor().getFlags());
        CHECK(actual.getWidth() == expected.getWidth());
        CHECK(actual.getLineType() == expected.getLineType());
        Drawing destination;
        destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE(pasted.size() == 1);
        const auto* pastedInsert = static_cast<const RS_Insert*>(pasted.front());
        REQUIRE(pastedInsert->count() == 1);
        const auto pastedPen = pastedInsert->entityAt(0)->getPen(false);
        CHECK(pastedPen.getColor().getFlags() == expected.getColor().getFlags());
        CHECK(pastedPen.getWidth() == expected.getWidth());
        CHECK(pastedPen.getLineType() == expected.getLineType());
    }
}

TEST_CASE("Paste preflights dependencies before publishing destination blocks",
          "[copy][paste][insert][staging][second-paste]") {
    Drawing source;
    source.addBlock("PasteLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {2, 1}));
    });
    source.addBlock("PasteParent", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("PasteLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0})));
    });
    auto* sourceInsert = source.addInsert("PasteParent", {7, 9}, 0);
    const auto expected = linesOf(sourceInsert);
    REQUIRE(expected.size() == 1);
    source.copy({sourceInsert});
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    REQUIRE(clipboard);
    auto* leaf = clipboard->findBlock("PasteLeaf");
    REQUIRE(leaf);
    clipboard->removeBlock(leaf);
    REQUIRE(clipboard->findBlock("PasteLeaf") == nullptr);

    Drawing destination;
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    CHECK(destination.m_graphic.findBlock("PasteParent") == nullptr);
    CHECK(destination.m_graphic.findBlock("PasteLeaf") == nullptr);

    auto* restored = new RS_Block(clipboard, RS_BlockData("PasteLeaf", {0, 0}, false));
    restored->addEntity(new RS_Line(restored, {0, 0}, {2, 1}));
    clipboard->addBlock(restored);
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.findBlock("PasteLeaf") != nullptr);
    checkTranslated(expected, linesOf(pasted.front()), {0, 0});
}

TEST_CASE("Disabled INSERT cache survives clipboard closure and transformed paste",
          "[copy][paste][insert][disabled-cache][staging]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("CachedPasteLayer");
        source.m_graphic.addLayer(layer);
        auto* dash = new LC_LineType("CachedPasteDash");
        dash->pattern = {2.5, -1.0};
        REQUIRE(source.m_graphic.addLineType(dash));
        RS_Line* definitionLine = nullptr;
        source.addBlock("CachedPaste", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {4, 0});
            line->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("CachedPasteDash");
            line->setPen(pen);
            block.addEntity(line);
            definitionLine = line;
        });
        auto* insert = source.addInsert("CachedPaste", {2, 0}, 0);
        REQUIRE(insert->count() == 1);
        insert->setUpdateEnabled(false);
        definitionLine->setPen(RS_Pen{}); // Name now exists only in the stale cache.
        source.copy({insert}, {1, 0});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* insert = static_cast<RS_Insert*>(pasted.front());
    REQUIRE_FALSE(insert->isUpdateEnabled());
    REQUIRE(insert->count() == 1);
    auto* line = dynamic_cast<RS_Line*>(insert->entityAt(0));
    REQUIRE(line);
    REQUIRE(destination.m_graphic.findLayer("CachedPasteLayer") != nullptr);
    CHECK(line->getLayer(false) == destination.m_graphic.findLayer("CachedPasteLayer"));
    RS_Clipboard::instance()->clear();
    CHECK(line->getLayer(false) == destination.m_graphic.findLayer("CachedPasteLayer"));
    REQUIRE(destination.m_graphic.findLineType("CachedPasteDash") != nullptr);
    CHECK(destination.m_graphic.findLineType("CachedPasteDash")->pattern == std::vector<double>{2.5, -1.0});
    CHECK(line->getPen(false).getLineTypeName() == "CachedPasteDash");
    CHECK(line->isVisible());
    CHECK(near(line->getStartpoint().x, 10.0));
    CHECK(near(line->getStartpoint().y, 22.0));
    CHECK(near(line->getEndpoint().x, 10.0));
    CHECK(near(line->getEndpoint().y, 30.0));
}

TEST_CASE("Disabled INSERT transforms supported cached primitives in an owned group",
          "[copy][paste][insert][disabled-cache][staging][primitive-matrix]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("PrimitiveCache", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* insert = source.addInsert("PrimitiveCache", {0, 0}, 0);
        insert->setUpdateEnabled(false);
        insert->clear();
        auto* group = new RS_EntityContainer(insert);
        group->addEntity(new RS_Point(group, RS_Vector{1, 2}));
        group->addEntity(new RS_Circle(group, RS_CircleData({3, 1}, 2.0)));
        group->addEntity(new RS_Arc(group, RS_ArcData({2, 3}, 2.0, 0.0, M_PI / 2.0, false)));
        group->addEntity(new RS_Ellipse(group, RS_EllipseData{{4, 2}, {2, 0}, 0.5, 0.0, 0.0, false}));
        group->calculateBorders();
        insert->addEntity(group);
        auto* oldPoint = group->entityAt(0);
        source.copy({insert}, {1, 0});
        REQUIRE(insert->count() == 1);
        CHECK(insert->entityAt(0) == group);
        CHECK(group->entityAt(0) == oldPoint);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard->count() == 1);
        const auto* copied = dynamic_cast<const RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copied);
        REQUIRE(copied->count() == 1);
        const auto* copiedGroup = dynamic_cast<const RS_EntityContainer*>(copied->entityAt(0));
        REQUIRE(copiedGroup);
        REQUIRE(copiedGroup->count() == 4);
        const auto* copiedPoint = dynamic_cast<const RS_Point*>(copiedGroup->entityAt(0));
        REQUIRE(copiedPoint);
        CHECK(near(copiedPoint->getCenter().x, 0.0));
        CHECK(near(copiedPoint->getCenter().y, 2.0));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* insert = static_cast<RS_Insert*>(pasted.front());
    REQUIRE_FALSE(insert->isUpdateEnabled());
    REQUIRE(insert->count() == 1);
    auto* group = dynamic_cast<RS_EntityContainer*>(insert->entityAt(0));
    REQUIRE(group);
    REQUIRE(group->count() == 4);
    const auto* point = dynamic_cast<const RS_Point*>(group->entityAt(0));
    const auto* circle = dynamic_cast<const RS_Circle*>(group->entityAt(1));
    const auto* arc = dynamic_cast<const RS_Arc*>(group->entityAt(2));
    const auto* ellipse = dynamic_cast<const RS_Ellipse*>(group->entityAt(3));
    REQUIRE(point); REQUIRE(circle); REQUIRE(arc); REQUIRE(ellipse);
    RS_Clipboard::instance()->clear();
    CHECK(near(point->getCenter().x, 6.0));
    CHECK(near(point->getCenter().y, 20.0));
    CHECK(near(circle->getCenter().x, 8.0));
    CHECK(near(circle->getCenter().y, 24.0));
    CHECK(near(circle->getRadius(), 4.0));
    CHECK(near(arc->getCenter().x, 4.0));
    CHECK(near(arc->getCenter().y, 22.0));
    CHECK(near(arc->getRadius(), 4.0));
    CHECK(near(arc->getStartpoint().x, 4.0));
    CHECK(near(arc->getStartpoint().y, 26.0));
    CHECK(near(arc->getEndpoint().x, 0.0));
    CHECK(near(arc->getEndpoint().y, 22.0));
    CHECK(near(ellipse->getCenter().x, 6.0));
    CHECK(near(ellipse->getCenter().y, 26.0));
    CHECK(near(ellipse->getMajorP().x, 0.0));
    CHECK(near(ellipse->getMajorP().y, 4.0));
    CHECK(near(ellipse->getRatio(), 0.5));
}

TEST_CASE("Disabled INSERT copy and paste preserves nested stale caches",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    Drawing destination;
    for (const bool nestedEnabled : {false, true}) {
        INFO("nestedEnabled=" << nestedEnabled);
        {
            Drawing source;
            auto* leaf = source.addBlock("NestedCacheLeaf", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
            });
            source.addBlock("NestedCacheRoot", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
            });
            auto* root = source.addInsert("NestedCacheRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            auto* group = new RS_EntityContainer(root);
            auto* nested = new RS_Insert(group,
                RS_InsertData("NestedCacheLeaf", {3, 4}, {1, 1}, 0, 2, 1, {5, 0}));
            REQUIRE(nested->count() == 2);
            nested->setUpdateEnabled(nestedEnabled);
            if (nestedEnabled) {
                nested->rotate({0, 0}, std::numeric_limits<double>::infinity());
                REQUIRE_FALSE(nested->lastSourceEditSucceeded());
            }
            group->addEntity(nested);
            root->addEntity(group);
            auto* originalChild = nested->entityAt(0);
            leaf->addEntity(new RS_Line(leaf, {0, 1}, {2, 1}));
            source.m_graphic.select(QList<RS_Entity*>{root}, true);
            QList<RS_Entity*> selected{root};
            REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
            CHECK(root->entityAt(0) == group);
            CHECK(nested->entityAt(0) == originalChild);
            CHECK(nested->isUpdateEnabled() == nestedEnabled);
            if (nestedEnabled) CHECK_FALSE(nested->lastSourceEditSucceeded());
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            REQUIRE(clipboard->findBlock("NestedCacheLeaf"));
            auto* copied = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copied);
            auto* copiedGroup = dynamic_cast<RS_EntityContainer*>(copied->entityAt(0));
            REQUIRE(copiedGroup);
            auto* copiedNested = dynamic_cast<RS_Insert*>(copiedGroup->entityAt(0));
            REQUIRE(copiedNested);
            CHECK(copiedNested->isUpdateEnabled() == nestedEnabled);
            const auto copiedLines = linesOf(copiedNested);
            REQUIRE(copiedLines.size() == 2);
            CHECK(near(copiedLines.front().first.x, 2));
        }
        destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE_FALSE(pasted.empty());
        auto* root = dynamic_cast<RS_Insert*>(pasted.back());
        REQUIRE(root);
        auto* group = dynamic_cast<RS_EntityContainer*>(root->entityAt(0));
        REQUIRE(group);
        auto* nested = dynamic_cast<RS_Insert*>(group->entityAt(0));
        REQUIRE(nested);
        CHECK(nested->isUpdateEnabled() == nestedEnabled);
        RS_Clipboard::instance()->clear();
        const auto lines = linesOf(nested);
        REQUIRE(lines.size() == 2);
        CHECK(near(lines.front().first.x, 2));
        CHECK(near(lines.front().first.y, 24));
        CHECK(near(lines.front().second.x, 2));
        CHECK(near(lines.front().second.y, 28));
        CHECK(near(lines.back().first.x, 2));
        CHECK(near(lines.back().first.y, 34));
        CHECK(near(lines.back().second.x, 2));
        CHECK(near(lines.back().second.y, 38));
        REQUIRE(destination.m_graphic.undo());
        CHECK(root->isDeleted());
        REQUIRE(destination.m_graphic.redo());
        CHECK_FALSE(root->isDeleted());
        CHECK(linesOf(nested).size() == 2);
    }
}

TEST_CASE("Nested disabled cache retains external layers and cached-only line types",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    Drawing destination;
    {
        Drawing library;
        auto* layer = new RS_Layer("NestedCachedLayer");
        library.m_graphic.addLayer(layer);
        auto* pattern = new LC_LineType("NestedCachedDash");
        pattern->pattern = {3.0, -1.0};
        REQUIRE(library.m_graphic.addLineType(pattern));
        library.addBlock("ExternalCacheLeaf", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {2, 0});
            line->setLayer(layer);
            block.addEntity(line);
        });
        Drawing source;
        source.addBlock("ExternalCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("ExternalCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* nested = new RS_Insert(root,
            RS_InsertData("ExternalCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0},
                          library.m_graphic.getBlockList()));
        nested->setUpdateEnabled(false);
        REQUIRE(nested->count() == 1);
        nested->entityAt(0)->setLayer(layer); // retained layer belongs to the external graphic
        RS_Pen cachedPen;
        cachedPen.setLineTypeName("NestedCachedDash");
        nested->entityAt(0)->setPen(cachedPen);
        root->addEntity(nested);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedRoot = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
        REQUIRE(copiedRoot);
        auto* copiedNested = dynamic_cast<RS_Insert*>(copiedRoot->entityAt(0));
        REQUIRE(copiedNested);
        CHECK(copiedNested->getData().blockSource == clipboard->getBlockList());
        REQUIRE(copiedNested->count() == 1);
        CHECK(copiedNested->entityAt(0)->getLayer(false) == clipboard->findLayer("NestedCachedLayer"));
        const auto* copiedPattern = clipboard->findLineType("NestedCachedDash");
        REQUIRE(copiedPattern);
        CHECK(copiedPattern->pattern == pattern->pattern);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1.0, 0.0));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* root = dynamic_cast<RS_Insert*>(pasted.front());
    REQUIRE(root);
    auto* nested = dynamic_cast<RS_Insert*>(root->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK(nested->getData().blockSource == destination.m_graphic.getBlockList());
    REQUIRE(nested->count() == 1);
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("NestedCachedLayer"));
    const auto* pattern = destination.m_graphic.findLineType("NestedCachedDash");
    REQUIRE(pattern);
    CHECK(pattern->pattern == (std::vector<double>{3.0, -1.0}));
}

TEST_CASE("Nested cached INSERT refusal preserves source and copies independent siblings",
          "[copy][paste][insert][staging][nested-disabled-support]") {
    for (const bool missingBlock : {true, false}) {
        INFO("missingBlock=" << missingBlock);
        Drawing source;
        auto* leaf = source.addBlock("RefusalCacheLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
        });
        source.addBlock("RefusalCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("RefusalCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        std::unique_ptr<RS_Line> borrowed;
        RS_Entity* child = nullptr;
        if (missingBlock) {
            auto* nested = new RS_Insert(root,
                RS_InsertData("RefusalCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            REQUIRE(nested->count() == 1);
            root->addEntity(nested);
            child = nested;
            source.m_graphic.removeBlock(leaf);
        } else {
            borrowed = std::make_unique<RS_Line>(nullptr, RS_Vector{3, 4}, RS_Vector{5, 4});
            auto* group = new RS_EntityContainer(root, false);
            group->addEntity(borrowed.get());
            root->addEntity(group);
            child = group;
        }
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        const auto low = root->getMin();
        const auto high = root->getMax();
        source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
        QList<RS_Entity*> selected{root, sibling};
        const auto copied = LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(root->entityAt(0) == child);
        CHECK(root->getMin() == low);
        CHECK(root->getMax() == high);
        CHECK(root->isSelected());
        CHECK_FALSE(root->isDeleted());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        CHECK(clipboard->findBlock("RefusalCacheRoot") == nullptr);
        REQUIRE(clipboard->count() == 1);
        CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
    }
}

TEST_CASE("Definition-owned disabled INSERT retains cache after copy and paste",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing library;
        auto* layer = new RS_Layer("DefinitionCacheLayer");
        library.m_graphic.addLayer(layer);
        auto* pattern = new LC_LineType("DefinitionCacheDash");
        pattern->pattern = {3.0, -1.0};
        REQUIRE(library.m_graphic.addLineType(pattern));
        library.addBlock("DefinitionCacheLeaf", [&](RS_Block& block) {
            auto* line = new RS_Line(&block, {0, 0}, {2, 0});
            line->setLayer(layer);
            block.addEntity(line);
        });
        Drawing source;
        auto* outer = source.addBlock("DefinitionCacheOuter", [&](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("DefinitionCacheLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0},
                              library.m_graphic.getBlockList()));
            REQUIRE(nested->count() == 1);
            nested->setLayer(layer);
            nested->setUpdateEnabled(false);
            nested->clear();
            auto* cached = new RS_Line(nested, {7, 8}, {9, 8});
            cached->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("DefinitionCacheDash");
            cached->setPen(pen);
            nested->addEntity(cached);
            block.addEntity(nested);
        });
        auto* original = dynamic_cast<RS_Insert*>(outer->entityAt(0));
        REQUIRE(original);
        auto* originalChild = original->entityAt(0);
        auto* selected = source.addInsert("DefinitionCacheOuter", {5, 6}, 0);
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({1, 2}, entities, &source.m_graphic).size() == 1);
        CHECK(original->entityAt(0) == originalChild);
        CHECK_FALSE(original->isUpdateEnabled());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("DefinitionCacheOuter");
        REQUIRE(copiedBlock);
        auto* copied = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copied);
        CHECK_FALSE(copied->isUpdateEnabled());
        CHECK(copied->getData().blockSource == clipboard->getBlockList());
        CHECK(copied->getLayer(false) == clipboard->findLayer("DefinitionCacheLayer"));
        REQUIRE(copied->count() == 1);
        CHECK(copied->entityAt(0)->getLayer(false) == clipboard->findLayer("DefinitionCacheLayer"));
        REQUIRE(clipboard->findLineType("DefinitionCacheDash"));
        CHECK(clipboard->findLineType("DefinitionCacheDash")->pattern == pattern->pattern);
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(near(lines[0].first.x, 7));
        CHECK(near(lines[0].first.y, 8));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    auto* block = destination.m_graphic.findBlock("DefinitionCacheOuter");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    CHECK(nested->getData().blockSource == destination.m_graphic.getBlockList());
    CHECK(nested->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
    REQUIRE(nested->count() == 1);
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
    REQUIRE(destination.m_graphic.findLineType("DefinitionCacheDash"));
    CHECK(destination.m_graphic.findLineType("DefinitionCacheDash")->pattern == (std::vector<double>{3.0, -1.0}));
    const auto lines = linesOf(nested);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 7));
    CHECK(near(lines[0].first.y, 8));
    CHECK(near(lines[0].second.x, 9));
    CHECK(near(lines[0].second.y, 8));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
    CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionCacheLayer"));
}

TEST_CASE("Cached-only block dependency transfers its definition's disabled cache",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("CachedDependencyLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        source.addBlock("CachedDependencyBlock", [&](RS_Block& block) {
            auto* child = new RS_Insert(&block,
                RS_InsertData("CachedDependencyLeaf", {2, 0}, {1, 1}, 0, 1, 1, {0, 0}));
            child->setUpdateEnabled(false);
            child->clear();
            child->addEntity(new RS_Line(child, {17, 18}, {19, 18}));
            block.addEntity(child);
        });
        source.addBlock("CachedDependencyRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("CachedDependencyRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* cached = new RS_Insert(root,
            RS_InsertData("CachedDependencyBlock", {1, 2}, {1, 1}, 0, 1, 1, {0, 0}));
        cached->setUpdateEnabled(false);
        root->addEntity(cached);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("CachedDependencyBlock");
        REQUIRE(copiedBlock);
        auto* copied = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copied);
        CHECK_FALSE(copied->isUpdateEnabled());
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(near(lines[0].first.x, 17));
        CHECK(near(lines[0].first.y, 18));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 0}, 1, 0));
    auto* block = destination.m_graphic.findBlock("CachedDependencyBlock");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    const auto lines = linesOf(nested);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 17));
    CHECK(near(lines[0].first.y, 18));
}

TEST_CASE("Unsupported definition cache refuses before publishing tables",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    Drawing source;
    source.addBlock("UnsupportedDefinitionLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
    });
    auto* outer = source.addBlock("UnsupportedDefinitionOuter", [&](RS_Block& block) {
        auto* child = new RS_Insert(&block,
            RS_InsertData("UnsupportedDefinitionLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        child->setUpdateEnabled(false);
        child->clear();
        RS_SplineData data;
        child->addEntity(new RS_Spline(child, data));
        block.addEntity(child);
    });
    auto* child = dynamic_cast<RS_Insert*>(outer->entityAt(0));
    REQUIRE(child);
    auto* cached = child->entityAt(0);
    auto* root = source.addInsert("UnsupportedDefinitionOuter", {0, 0}, 0);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(child->entityAt(0) == cached);
    CHECK_FALSE(child->isUpdateEnabled());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("UnsupportedDefinitionOuter") == nullptr);
    CHECK(clipboard->findBlock("UnsupportedDefinitionLeaf") == nullptr);
    REQUIRE(clipboard->count() == 1);
    CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
}

TEST_CASE("Specialized definition INSERT cache is refused before publication",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    struct SpecializedInsert final : RS_Insert {
        using RS_Insert::RS_Insert;
        SpecializedInsert(const SpecializedInsert& other) : RS_Insert(other, true) {}
        RS_Entity* clone() const override { return new SpecializedInsert(*this); }
    };
    Drawing source;
    source.addBlock("SpecializedDefinitionLeaf", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
    });
    auto* outer = source.addBlock("SpecializedDefinitionOuter", [&](RS_Block& block) {
        auto* nested = new SpecializedInsert(&block,
            RS_InsertData("SpecializedDefinitionLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        nested->setUpdateEnabled(false);
        block.addEntity(nested);
    });
    auto* nested = dynamic_cast<SpecializedInsert*>(outer->entityAt(0));
    REQUIRE(nested);
    REQUIRE(nested->count() == 1);
    auto* original = nested->entityAt(0);
    auto* root = source.addInsert("SpecializedDefinitionOuter", {0, 0}, 0);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(nested->entityAt(0) == original);
    CHECK_FALSE(nested->isUpdateEnabled());
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("SpecializedDefinitionOuter") == nullptr);
    CHECK(clipboard->findBlock("SpecializedDefinitionLeaf") == nullptr);
}

TEST_CASE("Finite cached self-reference survives copy paste and source closure",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("FiniteCacheLayer");
        source.m_graphic.addLayer(layer);
        auto* self = source.addBlock("FiniteCacheSelf", [](RS_Block&) {});
        auto* definition = new RS_Insert(self,
            RS_InsertData("FiniteCacheSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        definition->setUpdateEnabled(false);
        auto* definitionLine = new RS_Line(definition, {1, 0}, {2, 0});
        definitionLine->setLayer(layer);
        definition->addEntity(definitionLine);
        self->addEntity(definition);
        source.addBlock("FiniteCacheRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("FiniteCacheRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        auto* cache = new RS_Insert(root,
            RS_InsertData("FiniteCacheSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        cache->setUpdateEnabled(false);
        auto* cachedLine = new RS_Line(cache, {3, 0}, {4, 0});
        cachedLine->setLayer(layer);
        cache->addEntity(cachedLine);
        root->addEntity(cache);
        source.m_graphic.select(QList<RS_Entity*>{root}, true);
        QList<RS_Entity*> selected{root};
        REQUIRE(LC_CopyUtils::copy({1, 0}, selected, &source.m_graphic).size() == 1);
        CHECK(root->entityAt(0) == cache);
        CHECK(definition->entityAt(0) == definitionLine);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedSelf = clipboard->findBlock("FiniteCacheSelf");
        REQUIRE(copiedSelf);
        auto* copiedDefinition = dynamic_cast<RS_Insert*>(copiedSelf->entityAt(0));
        REQUIRE(copiedDefinition);
        CHECK_FALSE(copiedDefinition->isUpdateEnabled());
        CHECK(copiedDefinition->getData().blockSource == clipboard->getBlockList());
        REQUIRE(copiedDefinition->count() == 1);
        CHECK(copiedDefinition->entityAt(0)->getLayer(false) == clipboard->findLayer("FiniteCacheLayer"));
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2, M_PI / 2.0));
    auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    auto* root = dynamic_cast<RS_Insert*>(pasted.front());
    REQUIRE(root);
    REQUIRE(root->count() == 1);
    auto* cache = dynamic_cast<RS_Insert*>(root->entityAt(0));
    REQUIRE(cache);
    auto* copiedSelf = destination.m_graphic.findBlock("FiniteCacheSelf");
    REQUIRE(copiedSelf);
    auto* definition = dynamic_cast<RS_Insert*>(copiedSelf->entityAt(0));
    REQUIRE(definition);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(root->isUpdateEnabled());
    CHECK_FALSE(cache->isUpdateEnabled());
    CHECK_FALSE(definition->isUpdateEnabled());
    CHECK(cache->getData().blockSource == destination.m_graphic.getBlockList());
    CHECK(definition->getData().blockSource == destination.m_graphic.getBlockList());
    REQUIRE(definition->count() == 1);
    CHECK(definition->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
    REQUIRE(cache->count() == 1);
    CHECK(cache->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
    const auto segments = linesOf(cache);
    REQUIRE(segments.size() == 1);
    CHECK(near(segments[0].first.x, 10));
    CHECK(near(segments[0].first.y, 24));
    CHECK(near(segments[0].second.x, 10));
    CHECK(near(segments[0].second.y, 26));
    REQUIRE(destination.m_graphic.undo());
    CHECK(root->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(root->isDeleted());
    REQUIRE(cache->count() == 1);
    CHECK(cache->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("FiniteCacheLayer"));
}

TEST_CASE("Enabled cyclic INSERT expansion refuses before publishing definitions",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    for (const bool enabledDefinition : {false, true}) {
        INFO("enabledDefinition=" << enabledDefinition);
        Drawing source;
        auto* self = source.addBlock("UnsafeCycleSelf", [](RS_Block&) {});
        auto* definition = new RS_Insert(self,
            RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        definition->setUpdateEnabled(enabledDefinition);
        definition->addEntity(new RS_Line(definition, {1, 0}, {2, 0}));
        self->addEntity(definition);
        source.addBlock("UnsafeCycleRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        RS_Insert* root = nullptr;
        if (enabledDefinition) {
            root = source.addInsert("UnsafeCycleRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            auto* cache = new RS_Insert(root,
                RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            cache->setUpdateEnabled(false);
            cache->addEntity(new RS_Line(cache, {3, 0}, {4, 0}));
            root->addEntity(cache);
        } else {
            root = new RS_Insert(&source.m_graphic,
                RS_InsertData("UnsafeCycleSelf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            root->setUpdateEnabled(true);
            source.m_graphic.addEntity(root);
        }
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
        QList<RS_Entity*> selected{root, sibling};
        const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(definition->count() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        CHECK(clipboard->findBlock("UnsafeCycleRoot") == nullptr);
        CHECK(clipboard->findBlock("UnsafeCycleSelf") == nullptr);
    }
}

TEST_CASE("Enabled shared-suffix expansion beyond depth budget refuses before publication",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle][dag-depth]") {
    Drawing source;
    constexpr int count = static_cast<int>(RS_InsertExpansionBudget::DefaultMaxNestingDepth) + 1;
    std::vector<RS_Block*> blocks;
    blocks.reserve(count);
    for (int i = 0; i < count; ++i)
        blocks.push_back(source.addBlock(QStringLiteral("CycleDepth%1").arg(i), [](RS_Block&) {}));
    for (int i = 0; i + 1 < count; ++i) {
        auto* child = new RS_Insert(blocks[i],
            RS_InsertData(blocks[i + 1]->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                          source.m_graphic.getBlockList(), RS2::NoUpdate));
        child->setUpdateEnabled(true);
        blocks[i]->addEntity(child);
    }
    auto* outer = source.addBlock("CycleDepthOuter", [&](RS_Block& block) {
        // The reverse-order traversal observes the shared shorter suffix first.
        for (const int index : {0, 1}) {
            auto* child = new RS_Insert(&block,
                RS_InsertData(blocks[index]->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            child->setUpdateEnabled(true);
            block.addEntity(child);
        }
    });
    auto* root = new RS_Insert(&source.m_graphic,
        RS_InsertData(outer->getName(), {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                      source.m_graphic.getBlockList(), RS2::NoUpdate));
    root->setUpdateEnabled(false);
    source.m_graphic.addEntity(root);
    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
    source.m_graphic.addEntity(sibling);
    source.m_graphic.select(QList<RS_Entity*>{root, sibling}, true);
    QList<RS_Entity*> selected{root, sibling};
    const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
    REQUIRE(copied.size() == 1);
    CHECK(copied.front() == sibling);
    CHECK(outer->count() == 2);
    auto* clipboard = RS_Clipboard::instance()->getGraphic();
    CHECK(clipboard->findBlock("CycleDepthOuter") == nullptr);
    CHECK(clipboard->findBlock(blocks.front()->getName()) == nullptr);
}

TEST_CASE("Many definition caches retain distinct owned layers",
          "[copy][paste][insert][staging][definition-disabled-cache]") {
    constexpr int count = 96;
    Drawing destination;
    {
        Drawing source;
        std::vector<RS_Layer*> layers;
        for (int i = 0; i < count; ++i) {
            auto* layer = new RS_Layer(QString("CacheLayer%1").arg(i));
            source.m_graphic.addLayer(layer);
            layers.push_back(layer);
        }
        source.addBlock("ManyDefinitionCacheLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        source.addBlock("ManyDefinitionCacheRoot", [&](RS_Block& block) {
            for (int i = 0; i < count; ++i) {
                auto* nested = new RS_Insert(&block,
                    RS_InsertData("ManyDefinitionCacheLeaf", {double(i), 0}, {1, 1}, 0, 1, 1, {0, 0}));
                nested->setUpdateEnabled(false);
                nested->clear();
                auto* line = new RS_Line(nested, {double(i), 1}, {double(i + 1), 1});
                line->setLayer(layers[static_cast<std::size_t>(i)]);
                nested->addEntity(line);
                block.addEntity(nested);
            }
        });
        auto* selected = source.addInsert("ManyDefinitionCacheRoot", {0, 0}, 0);
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({0, 0}, entities, &source.m_graphic).size() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
    RS_Clipboard::instance()->clear();
    auto* root = destination.m_graphic.findBlock("ManyDefinitionCacheRoot");
    REQUIRE(root);
    REQUIRE(root->count() == count);
    for (int i = 0; i < count; ++i) {
        auto* nested = dynamic_cast<RS_Insert*>(root->entityAt(i));
        REQUIRE(nested);
        CHECK_FALSE(nested->isUpdateEnabled());
        REQUIRE(nested->count() == 1);
        CHECK(nested->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer(QString("CacheLayer%1").arg(i)));
    }
}

TEST_CASE("Disabled INSERT preserves ordinary spline net and stale displayed lines",
          "[copy][paste][insert][staging][cached-spline]") {
    for (const bool staleFit : {false, true}) {
        INFO("stale fit binding=" << staleFit);
        Drawing destination;
        {
            Drawing source;
            auto* layer = new RS_Layer("CachedSplineLayer");
            source.m_graphic.addLayer(layer);
            auto* dash = new LC_LineType("CachedSplineDash");
            dash->pattern = {3.0, -1.0};
            REQUIRE(source.m_graphic.addLineType(dash));
            source.addBlock("CachedSplineRoot", [](RS_Block& block) {
                block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
            });
            auto* root = source.addInsert("CachedSplineRoot", {0, 0}, 0);
            root->setUpdateEnabled(false);
            root->clear();
            RS_SplineData data{2, false};
            data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            data.fitPoints = {{1, 2}, {4, 2}};
            auto* spline = new RS_Spline(root, data);
            REQUIRE(spline->validate());
            REQUIRE(spline->hasCurrentFitDefinition());
            if (staleFit) spline->getData().fitPoints[1].y += 0.25;
            CHECK(spline->hasCurrentFitDefinition() == !staleFit);
            spline->setLayer(layer);
            spline->clear();
            auto* first = new RS_Line(spline, {40, 50}, {42, 51});
            first->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("CachedSplineDash");
            first->setPen(pen);
            spline->addEntity(first);
            auto* second = new RS_Line(spline, {42, 51}, {44, 53});
            second->setLayer(layer);
            spline->addEntity(second);
            root->addEntity(spline);
            const auto originalControl = spline->getData().controlPoints;
            const auto originalDisplay = linesOf(spline);
            QList<RS_Entity*> selected{root};
            source.m_graphic.select(selected, true);
            REQUIRE(LC_CopyUtils::copy({1, 2}, selected, &source.m_graphic).size() == 1);
            CHECK(spline->getData().controlPoints == originalControl);
            CHECK(linesOf(spline) == originalDisplay);
            CHECK(spline->hasCurrentFitDefinition() == !staleFit);
            auto* clipboard = RS_Clipboard::instance()->getGraphic();
            auto* copiedRoot = dynamic_cast<RS_Insert*>(clipboard->entityAt(0));
            REQUIRE(copiedRoot);
            auto* copiedSpline = dynamic_cast<RS_Spline*>(copiedRoot->entityAt(0));
            REQUIRE(copiedSpline);
            CHECK(copiedSpline->hasCurrentFitDefinition() == !staleFit);
            REQUIRE(copiedSpline->count() == 2);
            CHECK(copiedSpline->getLayer(false) == clipboard->findLayer("CachedSplineLayer"));
            CHECK(copiedSpline->entityAt(0)->getLayer(false) == clipboard->findLayer("CachedSplineLayer"));
            CHECK(copiedSpline->entityAt(0)->getPen(false).getLineTypeName() == "CachedSplineDash");
            REQUIRE(clipboard->findLineType("CachedSplineDash"));
            CHECK(copiedSpline->getData().controlPoints.front().distanceTo({0, 0}) < 1e-9);
            const auto lines = linesOf(copiedSpline);
            REQUIRE(lines.size() == 2);
            CHECK(lines.front().first.distanceTo({39, 48}) < 1e-9);
        }
        destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
        const auto pasted = destination.live(RS2::EntityInsert);
        REQUIRE(pasted.size() == 1);
        auto* root = dynamic_cast<RS_Insert*>(pasted.front());
        REQUIRE(root);
        auto* spline = dynamic_cast<RS_Spline*>(root->entityAt(0));
        REQUIRE(spline);
        RS_Clipboard::instance()->clear();
        CHECK(spline->hasCurrentFitDefinition() == !staleFit);
        CHECK(spline->getLayer(false) == destination.m_graphic.findLayer("CachedSplineLayer"));
        REQUIRE(spline->count() == 2);
        CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("CachedSplineLayer"));
        CHECK(spline->entityAt(0)->getPen(false).getLineTypeName() == "CachedSplineDash");
        REQUIRE(destination.m_graphic.findLineType("CachedSplineDash"));
        CHECK(spline->getData().controlPoints.front().distanceTo({10, 20}) < 1e-9);
        const auto lines = linesOf(spline);
        REQUIRE(lines.size() == 2);
        CHECK(lines.front().first.distanceTo({-86, 98}) < 1e-9);
        CHECK(lines.front().second.distanceTo({-88, 102}) < 1e-9);
        CHECK(lines.back().second.distanceTo({-92, 106}) < 1e-9);
        CHECK(spline->getMin().distanceTo({-92, 20}) < 1e-9);
        CHECK(spline->getMax().distanceTo({10, 106}) < 1e-9);
        CHECK(root->getMin().x <= -92 + 1e-9);
        CHECK(root->getMin().y <= 20 + 1e-9);
        CHECK(root->getMax().x >= 10 - 1e-9);
        CHECK(root->getMax().y >= 106 - 1e-9);
        REQUIRE(destination.m_graphic.undo());
        CHECK(root->isDeleted());
        REQUIRE(destination.m_graphic.redo());
        CHECK_FALSE(root->isDeleted());
        CHECK(linesOf(spline).size() == 2);
    }
}

TEST_CASE("Disabled cached splines refuse unsupported children and subclasses before copying",
          "[copy][paste][insert][staging][cached-spline]") {
    struct SpecializedSpline final : RS_Spline {
        using RS_Spline::RS_Spline;
        SpecializedSpline(const SpecializedSpline& other) : RS_Spline(other) {}
        RS_Entity* clone() const override { return new SpecializedSpline(*this); }
    };
    for (const bool specialized : {false, true}) {
        INFO("specialized spline=" << specialized);
        Drawing source;
        source.addBlock("RefusedCachedSplineRoot", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* root = source.addInsert("RefusedCachedSplineRoot", {0, 0}, 0);
        root->setUpdateEnabled(false);
        root->clear();
        RS_SplineData data{2, false};
        data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.weights = {1, 1, 1};
        RS_Spline* spline = specialized ? static_cast<RS_Spline*>(new SpecializedSpline(root, data))
                                        : new RS_Spline(root, data);
        if (!specialized) {
            spline->clear();
            spline->addEntity(new RS_Point(spline, {10, 20}));
        }
        root->addEntity(spline);
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        QList<RS_Entity*> selected{root, sibling};
        source.m_graphic.select(selected, true);
        const auto copied = LC_CopyUtils::copy({0, 0}, selected, &source.m_graphic);
        REQUIRE(copied.size() == 1);
        CHECK(copied.front() == sibling);
        CHECK(root->entityAt(0) == spline);
        CHECK_FALSE(root->isUpdateEnabled());
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        REQUIRE(clipboard);
        CHECK(clipboard->findBlock("RefusedCachedSplineRoot") == nullptr);
        REQUIRE(clipboard->count() == 1);
        CHECK(clipboard->entityAt(0)->rtti() == RS2::EntityLine);
    }
}

TEST_CASE("Definition-owned disabled INSERT preserves cached spline after paste",
          "[copy][paste][insert][staging][cached-spline][definition-disabled-cache]") {
    Drawing destination;
    {
        Drawing source;
        auto* layer = new RS_Layer("DefinitionSplineLayer");
        source.m_graphic.addLayer(layer);
        auto* dash = new LC_LineType("DefinitionSplineDash");
        dash->pattern = {3.0, -1.0};
        REQUIRE(source.m_graphic.addLineType(dash));
        source.addBlock("DefinitionSplineLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {1, 0}));
        });
        auto* outer = source.addBlock("DefinitionSplineOuter", [&](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("DefinitionSplineLeaf", {3, 4}, {1, 1}, 0, 1, 1, {0, 0}));
            nested->setUpdateEnabled(false);
            nested->clear();
            RS_SplineData data{2, false};
            data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            data.fitPoints = {{1, 2}, {4, 2}};
            auto* spline = new RS_Spline(nested, data);
            spline->setLayer(layer);
            spline->clear();
            auto* line = new RS_Line(spline, {40, 50}, {42, 51});
            line->setLayer(layer);
            RS_Pen pen;
            pen.setLineTypeName("DefinitionSplineDash");
            line->setPen(pen);
            spline->addEntity(line);
            nested->addEntity(spline);
            block.addEntity(nested);
        });
        auto* nested = dynamic_cast<RS_Insert*>(outer->entityAt(0));
        REQUIRE(nested);
        auto* original = dynamic_cast<RS_Spline*>(nested->entityAt(0));
        REQUIRE(original);
        REQUIRE(original->hasCurrentFitDefinition());
        auto* selected = source.addInsert("DefinitionSplineOuter", {5, 6}, 0);
        QList<RS_Entity*> entities{selected};
        source.m_graphic.select(entities, true);
        REQUIRE(LC_CopyUtils::copy({1, 2}, entities, &source.m_graphic).size() == 1);
        CHECK(nested->entityAt(0) == original);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedBlock = clipboard->findBlock("DefinitionSplineOuter");
        REQUIRE(copiedBlock);
        auto* copiedInsert = dynamic_cast<RS_Insert*>(copiedBlock->entityAt(0));
        REQUIRE(copiedInsert);
        auto* copied = dynamic_cast<RS_Spline*>(copiedInsert->entityAt(0));
        REQUIRE(copied);
        CHECK(copied->hasCurrentFitDefinition());
        CHECK(copied->getLayer(false) == clipboard->findLayer("DefinitionSplineLayer"));
        REQUIRE(copied->count() == 1);
        CHECK(copied->entityAt(0)->getPen(false).getLineTypeName() == "DefinitionSplineDash");
        REQUIRE(clipboard->findLineType("DefinitionSplineDash"));
        const auto lines = linesOf(copied);
        REQUIRE(lines.size() == 1);
        CHECK(lines.front().first.distanceTo({40, 50}) < 1e-9);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 2.0, M_PI / 2.0));
    auto* block = destination.m_graphic.findBlock("DefinitionSplineOuter");
    REQUIRE(block);
    auto* nested = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(nested);
    auto* spline = dynamic_cast<RS_Spline*>(nested->entityAt(0));
    REQUIRE(spline);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(nested->isUpdateEnabled());
    CHECK(spline->hasCurrentFitDefinition());
    CHECK(spline->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
    REQUIRE(spline->count() == 1);
    CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
    CHECK(spline->entityAt(0)->getPen(false).getLineTypeName() == "DefinitionSplineDash");
    REQUIRE(destination.m_graphic.findLineType("DefinitionSplineDash"));
    CHECK(spline->getData().controlPoints.front().distanceTo({1, 2}) < 1e-9);
    const auto lines = linesOf(spline);
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().first.distanceTo({40, 50}) < 1e-9);
    CHECK(lines.front().second.distanceTo({42, 51}) < 1e-9);
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
    CHECK(spline->entityAt(0)->getLayer(false) == destination.m_graphic.findLayer("DefinitionSplineLayer"));
}
TEST_CASE("Cache-only back reference does not make a definition expansion cyclic",
          "[copy][paste][insert][staging][definition-disabled-cache][finite-cycle]") {
    Drawing destination;
    {
        Drawing source;
        source.addBlock("CacheBackLeaf", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0, 0}, {2, 0}));
        });
        auto* outer = source.addBlock("CacheBackOuter", [&](RS_Block& block) {
            auto* definition = new RS_Insert(&block,
                RS_InsertData("CacheBackLeaf", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
            definition->setUpdateEnabled(false);
            definition->clear();
            auto* cachedBackReference = new RS_Insert(definition,
                RS_InsertData("CacheBackOuter", {0, 0}, {1, 1}, 0, 1, 1, {0, 0},
                              source.m_graphic.getBlockList(), RS2::NoUpdate));
            cachedBackReference->setUpdateEnabled(false);
            auto* line = new RS_Line(cachedBackReference, {7, 8}, {9, 8});
            cachedBackReference->addEntity(line);
            definition->addEntity(cachedBackReference);
            block.addEntity(definition);
        });
        auto* selected = source.addInsert("CacheBackOuter", {4, 0}, 0);
        REQUIRE(selected->count() == 1); // expansion follows only outer -> leaf
        source.m_graphic.select(QList<RS_Entity*>{selected}, true);
        QList<RS_Entity*> entities{selected};
        REQUIRE(LC_CopyUtils::copy({0, 0}, entities, &source.m_graphic).size() == 1);
        auto* clipboard = RS_Clipboard::instance()->getGraphic();
        auto* copiedOuter = clipboard->findBlock("CacheBackOuter");
        REQUIRE(copiedOuter);
        auto* copiedDef = dynamic_cast<RS_Insert*>(copiedOuter->entityAt(0));
        REQUIRE(copiedDef);
        REQUIRE(copiedDef->count() == 1);
        auto* copiedBack = dynamic_cast<RS_Insert*>(copiedDef->entityAt(0));
        REQUIRE(copiedBack);
        CHECK(copiedBack->getData().blockSource == clipboard->getBlockList());
        CHECK(outer->entityAt(0) != nullptr);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({10, 20}, 1.0, 0.0));
    auto* block = destination.m_graphic.findBlock("CacheBackOuter");
    REQUIRE(block);
    auto* definition = dynamic_cast<RS_Insert*>(block->entityAt(0));
    REQUIRE(definition);
    REQUIRE(definition->count() == 1);
    auto* back = dynamic_cast<RS_Insert*>(definition->entityAt(0));
    REQUIRE(back);
    RS_Clipboard::instance()->clear();
    CHECK_FALSE(back->isUpdateEnabled());
    CHECK(back->getData().blockSource == destination.m_graphic.getBlockList());
    const auto lines = linesOf(back);
    REQUIRE(lines.size() == 1);
    CHECK(near(lines[0].first.x, 7));
    CHECK(near(lines[0].first.y, 8));
    const auto pasted = destination.live(RS2::EntityInsert);
    REQUIRE(pasted.size() == 1);
    REQUIRE(destination.m_graphic.undo());
    CHECK(pasted.front()->isDeleted());
    REQUIRE(destination.m_graphic.redo());
    CHECK_FALSE(pasted.front()->isDeleted());
}

TEST_CASE("Paste preflights cycles created by destination block-name winners",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("CollisionB", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("CollisionA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    REQUIRE(destination.m_graphic.findBlock("CollisionA") == nullptr);
    {
        Drawing source;
        source.addBlock("CollisionB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("CollisionA", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("CollisionB", {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("CollisionA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        auto* sibling = new RS_Line(&source.m_graphic, {10,0}, {11,0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("CollisionA") == nullptr);
    CHECK(destination.m_graphic.findBlock("CollisionB") == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
}

TEST_CASE("Paste retains a valid destination block-name winner",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("WinnerB", [](RS_Block& block) {
        block.addEntity(new RS_Line(&block, {0,0}, {7,0}));
    });
    {
        Drawing source;
        source.addBlock("WinnerB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("WinnerA", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("WinnerB", {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("WinnerA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        source.copy({selected});
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    REQUIRE(destination.live(RS2::EntityInsert).size() == 1);
    CHECK(destination.m_graphic.findBlock("WinnerB") == existing);
    const auto lines = linesOf(destination.live(RS2::EntityInsert).front());
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().second.distanceTo({7,0}) < 1e-9);
}

TEST_CASE("Paste protects an existing INSERT from a newly resolved cycle",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* existing = destination.addBlock("ExistingB", [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("NewA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    auto* instance = destination.addInsert("ExistingB", {0,0}, 0);
    REQUIRE(instance->count() == 0);
    {
        Drawing source;
        source.addBlock("ExistingB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("NewA", [](RS_Block& block) {
            auto* nested = new RS_Insert(&block,
                RS_InsertData("ExistingB", {0,0}, {1,1}, 0, 1, 1, {0,0}));
            nested->setUpdateEnabled(false);
            block.addEntity(nested);
        });
        auto* selected = source.addInsert("NewA", {0,0}, 0);
        selected->setUpdateEnabled(false);
        selected->clear();
        selected->addEntity(new RS_Line(selected, {4,0}, {5,0}));
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).size() == 1);
    CHECK(destination.live(RS2::EntityInsert).front() == instance);
    CHECK(instance->count() == 0);
    CHECK(destination.m_graphic.findBlock("NewA") == nullptr);
    CHECK(destination.m_graphic.findBlock("ExistingB") == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
}

TEST_CASE("Paste checks canonically equivalent destination block names",
          "[copy][paste][insert][staging][destination-graph]") {
    const QString composed = QString::fromUtf8("Caf\xC3\xA9");
    const QString decomposed = QString::fromUtf8("Cafe\xCC\x81");
    REQUIRE(composed != decomposed);
    Drawing destination;
    auto* existing = destination.addBlock(decomposed, [](RS_Block& block) {
        block.addEntity(new RS_Insert(&block,
            RS_InsertData("UnicodeA", {0,0}, {1,1}, 0, 1, 1, {0,0})));
    });
    {
        Drawing source;
        source.addBlock(composed, [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        source.addBlock("UnicodeA", [&](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData(composed, {0,0}, {1,1}, 0, 1, 1, {0,0})));
        });
        auto* selected = source.addInsert("UnicodeA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == 1);
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    CHECK(destination.m_graphic.findBlock("UnicodeA") == nullptr);
    CHECK(destination.m_graphic.findBlock(composed) == existing);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
}

TEST_CASE("Unrelated unresolved destination INSERT does not block paste",
          "[copy][paste][insert][staging][destination-graph]") {
    Drawing destination;
    auto* unrelated = destination.addInsert("UnrelatedMissing", {0,0}, 0);
    REQUIRE(unrelated->count() == 0);
    {
        Drawing source;
        source.addBlock("Independent", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {3,0}));
        });
        auto* selected = source.addInsert("Independent", {0,0}, 0);
        source.copy({selected});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 1);
    }
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, 1, 0));
    const auto inserts = destination.live(RS2::EntityInsert);
    REQUIRE(inserts.size() == 2);
    CHECK(inserts.front() == unrelated);
    const auto lines = linesOf(inserts.back());
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().second.distanceTo({3,0}) < 1e-9);
}

TEST_CASE("Paste rejects an overflowing destination block winner before publication",
          "[copy][paste][insert][staging][destination-graph]") {
    double nestedScale = 2.0, pasteScale = 1.0;
    double winnerBase = 1e308, arraySpacing = 0.0;
    int columns = 1;
    SECTION("winner base point overflows the nested transform") {}
    SECTION("paste scale overflows composed destination transforms") {
        nestedScale = 1.0;
        pasteScale = 2.0;
    }
    SECTION("a later array cell overflows only with the destination winner") {
        nestedScale = 1.0;
        winnerBase = -1e308;
        columns = 2;
        arraySpacing = 1e308;
    }
    Drawing destination;
    auto* winner = new RS_Block(&destination.m_graphic,
        RS_BlockData("OverflowB", {winnerBase, 0}, false));
    destination.m_graphic.addBlock(winner);
    winner->addEntity(new RS_Line(winner, {0,0}, {1,0}));
    {
        Drawing source;
        source.addBlock("OverflowB", [](RS_Block& block) {
            block.addEntity(new RS_Line(&block, {0,0}, {1,0}));
        });
        source.addBlock("OverflowA", [nestedScale, columns, arraySpacing](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("OverflowB", {0,0}, {nestedScale,nestedScale}, 0, columns, 1, {arraySpacing,0})));
        });
        auto* selected = source.addInsert("OverflowA", {0,0}, 0);
        REQUIRE(linesOf(selected).size() == static_cast<std::size_t>(columns));
        auto* sibling = new RS_Line(&source.m_graphic, {10,0}, {11,0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0,0}, pasteScale, 0));
    CHECK(destination.live(RS2::EntityInsert).isEmpty());
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("OverflowA") == nullptr);
    CHECK(destination.m_graphic.findBlock("OverflowB") == winner);
    CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
}

TEST_CASE("Paste validates destination-winning primitive coordinates before publication",
          "[copy][paste][insert][staging][destination-graph][leaf-coordinates]") {
    bool point = false, overflow = true;
    SECTION("line overflow") {}
    SECTION("point overflow") { point = true; }
    SECTION("finite line control") { overflow = false; }
    SECTION("finite point control") { point = true; overflow = false; }
    const double magnitude = std::numeric_limits<double>::max() * (overflow ? 0.6 : 0.4);
    Drawing destination;
    auto* winner = new RS_Block(&destination.m_graphic,
        RS_BlockData("LeafWinner", {0, 0}, false));
    destination.m_graphic.addBlock(winner);
    if (point) winner->addEntity(new RS_Point(winner, {magnitude, 0}));
    else winner->addEntity(new RS_Line(winner, {magnitude, 0}, {magnitude, 1}));
    {
        Drawing source;
        source.addBlock("LeafWinner", [point](RS_Block& block) {
            if (point) block.addEntity(new RS_Point(&block, {1, 0}));
            else block.addEntity(new RS_Line(&block, {1, 0}, {2, 0}));
        });
        source.addBlock("LeafContainer", [](RS_Block& block) {
            block.addEntity(new RS_Insert(&block,
                RS_InsertData("LeafWinner", {0, 0}, {2, 2}, 0, 1, 1, {0, 0})));
        });
        auto* selected = source.addInsert("LeafContainer", {0, 0}, 0);
        REQUIRE(selected->count() == 1);
        auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
        source.m_graphic.addEntity(sibling);
        source.copy({selected, sibling});
        REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
    }
    const auto beforeBlocks = destination.m_graphic.countBlocks();
    const auto beforeLayers = destination.m_graphic.countLayers();
    destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
    REQUIRE(destination.live(RS2::EntityLine).size() == 1);
    CHECK(destination.m_graphic.findBlock("LeafWinner") == winner);
    CHECK(destination.m_graphic.countLayers() == beforeLayers);
    if (overflow) {
        CHECK(destination.live(RS2::EntityInsert).isEmpty());
        CHECK(destination.m_graphic.findBlock("LeafContainer") == nullptr);
        CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
    } else {
        const auto inserted = destination.live(RS2::EntityInsert);
        REQUIRE(inserted.size() == 1);
        const auto* copiedInsert = dynamic_cast<const RS_Insert*>(inserted.front());
        REQUIRE(copiedInsert);
        REQUIRE(copiedInsert->count() == 1);
        const auto* child = copiedInsert->entityAt(0);
        REQUIRE(child);
        CHECK(child->rtti() == (point ? RS2::EntityPoint : RS2::EntityLine));
        CHECK(std::isfinite(child->getStartpoint().x));
        CHECK(child->getStartpoint().x == magnitude * 2.0);
        REQUIRE(destination.m_graphic.findBlock("LeafContainer"));
        CHECK(destination.m_graphic.countBlocks() == beforeBlocks + 1);
    }
}

TEST_CASE("INSERT refresh retains its old expansion when primitive coordinates overflow",
          "[copy][insert][staging][leaf-coordinates]") {
    bool point = false;
    SECTION("line") {}
    SECTION("point") { point = true; }
    Drawing drawing;
    RS_Line* line = nullptr;
    RS_Point* dot = nullptr;
    drawing.addBlock("RefreshLeaf", [&](RS_Block& block) {
        if (point) {
            dot = new RS_Point(&block, {1, 0});
            block.addEntity(dot);
        } else {
            line = new RS_Line(&block, {1, 0}, {2, 0});
            block.addEntity(line);
        }
    });
    auto* insert = drawing.addInsert("RefreshLeaf", {0, 0}, 0, {2, 2});
    REQUIRE(insert->count() == 1);
    auto* oldChild = insert->entityAt(0);
    const auto start = oldChild->getStartpoint();
    const double large = std::numeric_limits<double>::max() * 0.6;
    if (point) dot->setPos({large, 0});
    else line->moveStartpoint({large, 0});
    CHECK_FALSE(insert->tryRefresh());
    REQUIRE(insert->count() == 1);
    CHECK(insert->entityAt(0) == oldChild);
    CHECK(insert->entityAt(0)->getStartpoint() == start);
}

TEST_CASE("Paste validates destination-winning conic geometry before publication",
          "[copy][paste][insert][staging][destination-graph][leaf-conics]") {
    const auto addConic = [](RS_Block& block, int kind, double x) {
        if (kind == 0) block.addEntity(new RS_Circle(&block, RS_CircleData{{x, 0}, 2}));
        else if (kind == 1) block.addEntity(new RS_Arc(&block, RS_ArcData{{x, 0}, 2, 0, 1.5, false}));
        else block.addEntity(new RS_Ellipse(&block, RS_EllipseData{{x, 0}, {2, 0}, .5, 0, 0, false}));
    };
    for (int kind = 0; kind != 3; ++kind) {
        for (int mode = 0; mode != 3; ++mode) {
            for (int scenario = 0; scenario != 4; ++scenario) {
                if (scenario == 2 && mode != 2) continue;
                if (scenario == 3 && (kind != 2 || mode != 2)) continue;
                CAPTURE(kind, mode, scenario);
                const RS_Vector scale = mode == 0 ? RS_Vector{2, 2} :
                                        mode == 1 ? RS_Vector{2, 1} : RS_Vector{-2, 2};
                const double x = scenario == 0 && kind == 2 && mode == 2 ? 4.0 :
                    std::numeric_limits<double>::max() * (scenario == 3 ? .2 :
                        scenario == 2 ? .4 : scenario == 1 ? .6 : mode == 2 ? .2 : .4);
                bool expectRefusal = scenario != 0;
                if (scenario == 2 && kind != 2) {
                    // A fused mirror can avoid overflow when doubling the projection.
                    // Ellipses still lose their major axis at this scale.
                    RS_Vector center{2 * x, 0};
                    center.mirror({0, 0}, {1, 0});
                    expectRefusal = !std::isfinite(center.x);
                }
                Drawing destination;
                auto* winner = new RS_Block(&destination.m_graphic,
                    RS_BlockData("ConicWinner", {0, 0}, false));
                destination.m_graphic.addBlock(winner);
                addConic(*winner, kind, x);
                {
                    Drawing source;
                    source.addBlock("ConicWinner", [&](RS_Block& block) { addConic(block, kind, 1); });
                    source.addBlock("ConicContainer", [&](RS_Block& block) {
                        block.addEntity(new RS_Insert(&block,
                            RS_InsertData("ConicWinner", {0, 0}, scale, 0, 1, 1, {0, 0})));
                    });
                    auto* selected = source.addInsert("ConicContainer", {0, 0}, 0);
                    REQUIRE(selected->count() == 1);
                    auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
                    source.m_graphic.addEntity(sibling);
                    source.copy({selected, sibling});
                    REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
                }
                const auto blocks = destination.m_graphic.countBlocks();
                const auto layers = destination.m_graphic.countLayers();
                destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
                REQUIRE(destination.live(RS2::EntityLine).size() == 1);
                CHECK(destination.m_graphic.findBlock("ConicWinner") == winner);
                CHECK(destination.m_graphic.countLayers() == layers);
                if (expectRefusal) {
                    CHECK(destination.live(RS2::EntityInsert).isEmpty());
                    CHECK(destination.m_graphic.findBlock("ConicContainer") == nullptr);
                    CHECK(destination.m_graphic.countBlocks() == blocks);
                } else {
                    const auto inserts = destination.live(RS2::EntityInsert);
                    REQUIRE(inserts.size() == 1);
                    const auto* result = dynamic_cast<const RS_Insert*>(inserts.front());
                    REQUIRE(result);
                    REQUIRE(result->count() == 1);
                    const auto* conic = result->entityAt(0);
                    REQUIRE(conic);
                    CHECK(std::isfinite(conic->getMin().x));
                    CHECK(std::isfinite(conic->getMax().x));
                    RS_Vector center;
                    if (const auto* circle = dynamic_cast<const RS_Circle*>(conic)) {
                        center = circle->getCenter();
                        CHECK(std::abs(circle->getRadius() - 4.0) < 1e-12);
                    } else if (const auto* arc = dynamic_cast<const RS_Arc*>(conic)) {
                        center = arc->getCenter();
                        CHECK(std::abs(arc->getRadius() - 4.0) < 1e-12);
                    } else {
                        const auto* ellipse = dynamic_cast<const RS_Ellipse*>(conic);
                        REQUIRE(ellipse);
                        center = ellipse->getCenter();
                        CHECK(std::abs(ellipse->getMajorP().magnitude() - 4.0) < 1e-12);
                        const double expectedRatio = mode == 1 ? (kind == 2 ? .25 : .5) : .5;
                        CHECK(std::abs(ellipse->getRatio() - expectedRatio) < 1e-12);
                    }
                    const double expectedX = (mode == 2 ? -2.0 : 2.0) * x;
                    CHECK(std::abs((center.x - expectedX) / expectedX) < 1e-12);
                    CHECK(std::abs(center.y / expectedX) < 1e-12);
                    CHECK(destination.m_graphic.countBlocks() == blocks + 1);
                }
            }
        }
    }
}

TEST_CASE("INSERT refresh retains cached conics when transformed radii overflow",
          "[copy][insert][staging][leaf-conics]") {
    for (int kind = 0; kind != 3; ++kind) {
        CAPTURE(kind);
        Drawing drawing;
        RS_Circle* circle = nullptr;
        RS_Arc* arc = nullptr;
        RS_Ellipse* ellipse = nullptr;
        drawing.addBlock("RefreshConic", [&](RS_Block& block) {
            if (kind == 0) {
                circle = new RS_Circle(&block, RS_CircleData{{0, 0}, 2});
                block.addEntity(circle);
            } else if (kind == 1) {
                arc = new RS_Arc(&block, RS_ArcData{{0, 0}, 2, 0, 1.5, false});
                block.addEntity(arc);
            } else {
                ellipse = new RS_Ellipse(&block, RS_EllipseData{{0, 0}, {2, 0}, .5, 0, 0, false});
                block.addEntity(ellipse);
            }
        });
        auto* insert = drawing.addInsert("RefreshConic", {0, 0}, 0, {2, 2});
        REQUIRE(insert->count() == 1);
        auto* oldChild = insert->entityAt(0);
        const auto beforeMin = oldChild->getMin(), beforeMax = oldChild->getMax();
        const double large = std::numeric_limits<double>::max() * .6;
        if (circle) circle->setRadius(large);
        if (arc) arc->setRadius(large);
        if (ellipse) ellipse->setMajorP({large, 0});
        CHECK_FALSE(insert->tryRefresh());
        REQUIRE(insert->count() == 1);
        CHECK(insert->entityAt(0) == oldChild);
        CHECK(insert->entityAt(0)->getMin() == beforeMin);
        CHECK(insert->entityAt(0)->getMax() == beforeMax);
    }
}

TEST_CASE("Paste rejects nondegenerate conic radii lost to scale underflow",
          "[copy][paste][insert][staging][destination-graph][leaf-conics][underflow]") {
    const double tiny = std::numeric_limits<double>::denorm_min();
    REQUIRE(tiny > 0.0);
    for (const bool arc : {false, true}) {
        for (const bool underflows : {false, true}) {
            CAPTURE(arc, underflows);
            const double radius = underflows ? tiny : 2.0 * tiny;
            Drawing destination;
            auto* winner = new RS_Block(&destination.m_graphic,
                RS_BlockData("TinyConicWinner", {0, 0}, false));
            destination.m_graphic.addBlock(winner);
            if (arc) winner->addEntity(new RS_Arc(winner, RS_ArcData{{0, 0}, radius, 0, 1.5, false}));
            else winner->addEntity(new RS_Circle(winner, RS_CircleData{{0, 0}, radius}));
            {
                Drawing source;
                source.addBlock("TinyConicWinner", [&](RS_Block& block) {
                    if (arc) block.addEntity(new RS_Arc(&block, RS_ArcData{{0, 0}, 2, 0, 1.5, false}));
                    else block.addEntity(new RS_Circle(&block, RS_CircleData{{0, 0}, 2}));
                });
                source.addBlock("TinyConicContainer", [](RS_Block& block) {
                    block.addEntity(new RS_Insert(&block, RS_InsertData(
                        "TinyConicWinner", {0, 0}, {.5, .5}, 0, 1, 1, {0, 0})));
                });
                auto* selected = source.addInsert("TinyConicContainer", {0, 0}, 0);
                REQUIRE(selected->count() == 1);
                auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
                source.m_graphic.addEntity(sibling);
                source.copy({selected, sibling});
                REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
            }
            const auto beforeBlocks = destination.m_graphic.countBlocks();
            const auto beforeLayers = destination.m_graphic.countLayers();
            destination.paste(LC_CopyUtils::RS_PasteData({0, 0}, 1, 0));
            REQUIRE(destination.live(RS2::EntityLine).size() == 1);
            CHECK(destination.m_graphic.findBlock("TinyConicWinner") == winner);
            CHECK(destination.m_graphic.countLayers() == beforeLayers);
            if (underflows) {
                CHECK(destination.live(RS2::EntityInsert).isEmpty());
                CHECK(destination.m_graphic.findBlock("TinyConicContainer") == nullptr);
                CHECK(destination.m_graphic.countBlocks() == beforeBlocks);
            } else {
                const auto inserts = destination.live(RS2::EntityInsert);
                REQUIRE(inserts.size() == 1);
                const auto* result = dynamic_cast<const RS_Insert*>(inserts.front());
                REQUIRE(result);
                REQUIRE(result->count() == 1);
                if (arc) {
                    const auto* child = dynamic_cast<const RS_Arc*>(result->entityAt(0));
                    REQUIRE(child);
                    CHECK(child->getRadius() == tiny);
                } else {
                    const auto* child = dynamic_cast<const RS_Circle*>(result->entityAt(0));
                    REQUIRE(child);
                    CHECK(child->getRadius() == tiny);
                }
                CHECK(destination.m_graphic.countBlocks() == beforeBlocks + 1);
            }
        }
    }
}

TEST_CASE("Paste preflights destination-winning ordinary spline leaf transforms",
          "[copy][paste][insert][staging][destination-graph][leaf-spline]") {
    for (int scenario = 0; scenario != 6; ++scenario) {
        CAPTURE(scenario);
        const bool accepted = scenario == 2;
        RS_SplineData winnerData{1, false};
        const double x = scenario == 1 || scenario == 4 ? std::numeric_limits<double>::max() * 0.6 :
                         scenario == 3 ? std::numeric_limits<double>::max() * 0.4 : 1.0;
        winnerData.controlPoints = scenario == 5
            ? std::vector<RS_Vector>{{1e16, 0}, {1e16 + 2, 0}}
            : std::vector<RS_Vector>{{x, 0}, {x, 2}};
        winnerData.knotslist = {0, 0, 1, 1};
        winnerData.weights = {1, 1};
        winnerData.fitPoints = winnerData.controlPoints;
        winnerData.fitTolerance = scenario == 0 ? std::numeric_limits<double>::max() : 0.125;
        Drawing destination;
        auto* winner = new RS_Block(&destination.m_graphic,
            RS_BlockData("SplineLeafWinner", {0, 0}, false));
        destination.m_graphic.addBlock(winner);
        auto* winningSpline = new RS_Spline(winner, winnerData);
        winner->addEntity(winningSpline);
        REQUIRE(winningSpline->validate());
        const auto beforeFingerprint = RS_Spline::geometryFingerprint(winningSpline->getData());
        const auto beforeChildren = winningSpline->count();
        {
            Drawing source;
            source.addBlock("SplineLeafWinner", [](RS_Block& block) {
                RS_SplineData d{1, false};
                d.controlPoints = {{1, 0}, {1, 2}};
                d.knotslist = {0, 0, 1, 1}; d.weights = {1, 1};
                d.fitPoints = d.controlPoints; d.fitTolerance = 0.125;
                block.addEntity(new RS_Spline(&block, d));
            });
            source.addBlock("SplineLeafContainer", [scenario](RS_Block& block) {
                block.addEntity(new RS_Insert(&block,
                    RS_InsertData("SplineLeafWinner", {0, 0},
                        scenario == 3 ? RS_Vector{-2, 2} : scenario >= 4 ? RS_Vector{1, 1} : RS_Vector{2, 2},
                        0, 1, 1, {0, 0})));
            });
            auto* selected = source.addInsert("SplineLeafContainer", {0, 0}, 0);
            REQUIRE(selected->count() == 1);
            auto* sibling = new RS_Line(&source.m_graphic, {10, 0}, {11, 0});
            source.m_graphic.addEntity(sibling);
            source.copy({selected, sibling});
            REQUIRE(RS_Clipboard::instance()->getGraphic()->count() == 2);
        }
        const auto blocks = destination.m_graphic.countBlocks();
        const auto layers = destination.m_graphic.countLayers();
        destination.paste(LC_CopyUtils::RS_PasteData(
            scenario == 4 ? RS_Vector{std::numeric_limits<double>::max() * 0.6, 0} :
            scenario == 5 ? RS_Vector{1e17, 0} : RS_Vector{0, 0}, 1, 0));
        REQUIRE(destination.live(RS2::EntityLine).size() == 1);
        CHECK(destination.m_graphic.findBlock("SplineLeafWinner") == winner);
        CHECK(destination.m_graphic.countLayers() == layers);
        CHECK(RS_Spline::geometryFingerprint(winningSpline->getData()) == beforeFingerprint);
        CHECK(winningSpline->count() == beforeChildren);
        if (!accepted) {
            CHECK(destination.live(RS2::EntityInsert).isEmpty());
            CHECK(destination.m_graphic.findBlock("SplineLeafContainer") == nullptr);
            CHECK(destination.m_graphic.countBlocks() == blocks);
        } else {
            const auto inserts = destination.live(RS2::EntityInsert);
            REQUIRE(inserts.size() == 1);
            auto* inserted = dynamic_cast<RS_Insert*>(inserts.front()); REQUIRE(inserted);
            REQUIRE(inserted->count() == 1);
            auto* leaf = dynamic_cast<RS_Spline*>(inserted->entityAt(0)); REQUIRE(leaf);
            REQUIRE(leaf->getData().controlPoints.size() == 2);
            CHECK(leaf->getData().controlPoints.front().x == 2.0);
            CHECK(leaf->getData().controlPoints.back().y == 4.0);
            CHECK(leaf->getData().fitTolerance == 0.25);
            CHECK(destination.m_graphic.countBlocks() == blocks + 1);
        }
        REQUIRE(destination.m_graphic.undo());
        CHECK(destination.live(RS2::EntityLine).isEmpty());
        CHECK(destination.live(RS2::EntityInsert).isEmpty());
        REQUIRE(destination.m_graphic.redo());
        CHECK(destination.live(RS2::EntityLine).size() == 1);
        CHECK(destination.live(RS2::EntityInsert).size() == (accepted ? 1 : 0));
        CHECK(RS_Spline::geometryFingerprint(winningSpline->getData()) == beforeFingerprint);
    }
}

TEST_CASE("INSERT refresh preserves its spline cache when leaf tolerance transport refuses",
          "[copy][insert][staging][leaf-spline]") {
    Drawing drawing;
    RS_Spline* original = nullptr;
    drawing.addBlock("RefreshSplineLeaf", [&](RS_Block& block) {
        RS_SplineData d{1, false};
        d.controlPoints = {{1, 0}, {1, 2}};
        d.knotslist = {0, 0, 1, 1}; d.weights = {1, 1};
        d.fitPoints = d.controlPoints; d.fitTolerance = 0.125;
        original = new RS_Spline(&block, d);
        block.addEntity(original);
    });
    auto* insert = drawing.addInsert("RefreshSplineLeaf", {0, 0}, 0, {2, 2});
    REQUIRE(insert->count() == 1);
    auto* oldChild = insert->entityAt(0);
    const auto oldMin = insert->getMin(), oldMax = insert->getMax();
    const auto oldFingerprint = RS_Spline::geometryFingerprint(static_cast<RS_Spline*>(oldChild)->getData());
    original->getData().fitTolerance = std::numeric_limits<double>::max();
    CHECK_FALSE(insert->tryRefresh());
    REQUIRE(insert->count() == 1);
    CHECK(insert->entityAt(0) == oldChild);
    CHECK(RS_Spline::geometryFingerprint(static_cast<RS_Spline*>(oldChild)->getData()) == oldFingerprint);
    CHECK(insert->getMin() == oldMin); CHECK(insert->getMax() == oldMax);
}
