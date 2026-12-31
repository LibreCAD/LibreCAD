/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD.org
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

// The CAM/plain SVG export writes a block either in place or as a <use> of a
// shared definition. Both have to put it where the drawing shows it: these
// tests read the SVG back and compare its lines with the expanded inserts.

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QLineF>
#include <QTransform>
#include <QXmlStreamReader>

#include "lc_actiontestsupport.h"
#include "lc_makercamsvg.h"
#include "lc_xmlwriterqxmlstreamwriter.h"
#include "rs_block.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_line.h"

namespace {

// A frame, and a block with an L of two lines and a base point beside it.
struct Drawing {
    const bool m_qtReady{lc::test::application() != nullptr};
    RS_Graphic m_graphic;

    Drawing() {
        m_graphic.initForNewDocument();
        m_graphic.setUnit(RS2::Millimeter);
        addLine(m_graphic, {-100., -50.}, {300., 200.});
        RS_Block* bracket = addBlock("BRACKET", {2., 1.});
        addLine(*bracket, {0., 0.}, {20., 0.});
        addLine(*bracket, {20., 0.}, {20., 7.});
    }

    RS_Block* addBlock(const QString& name, const RS_Vector& basePoint) {
        auto* block = new RS_Block(&m_graphic, RS_BlockData(name, basePoint, false));
        m_graphic.addBlock(block);
        return block;
    }

    void addLine(RS_EntityContainer& container, const RS_Vector& start, const RS_Vector& end) {
        auto* line = new RS_Line(&container, start, end);
        line->setLayer(m_graphic.findLayer("0"));
        container.addEntity(line);
    }

    void addInsert(RS_EntityContainer& container, const RS_InsertData& data) {
        auto* insert = new RS_Insert(&container, data);
        insert->setLayer(m_graphic.findLayer("0"));
        container.addEntity(insert);
        insert->update();
    }

    QString svg(const bool inlineBlocks) {
        LC_MakerCamSVG writer{std::make_unique<LC_XMLWriterQXmlStreamWriter>(), true, true, inlineBlocks};
        REQUIRE(writer.generate(&m_graphic));
        return QString::fromStdString(writer.resultAsString());
    }

    std::vector<QLineF> shownLines() const {
        std::vector<QLineF> lines;
        const auto add = [&lines](const RS_Entity* line) {
            const RS_Vector start = line->getStartpoint(), end = line->getEndpoint();
            lines.emplace_back(start.x, start.y, end.x, end.y);
        };
        for (const RS_Entity* entity : m_graphic) {
            if (entity->rtti() == RS2::EntityInsert) {
                for (const RS_Entity* child : *static_cast<const RS_Insert*>(entity)) {
                    add(child);
                }
            }
            else {
                add(entity);
            }
        }
        return lines;
    }
};

// The content of one block definition, or of the drawing itself (id "").
struct Group {
    std::vector<QLineF> m_lines;
    std::vector<std::pair<QString, QTransform>> m_uses;
};

QTransform transformOf(const QXmlStreamAttributes& attributes) {
    const QString text = attributes.value("transform").toString();
    if (text.isEmpty()) {
        return {};
    }
    REQUIRE(text.startsWith("matrix("));
    const QStringList numbers = text.mid(7).chopped(1).split(' ');
    REQUIRE(numbers.size() == 6);
    return {numbers[0].toDouble(), numbers[1].toDouble(), numbers[2].toDouble(),
            numbers[3].toDouble(), numbers[4].toDouble(), numbers[5].toDouble()};
}

void expand(const std::map<QString, Group>& groups, const QString& id, const QTransform& transform, std::vector<QLineF>& lines) {
    const Group& group = groups.at(id);
    for (const QLineF& line : group.m_lines) {
        lines.push_back(transform.map(line));
    }
    for (const auto& [block, placement] : group.m_uses) {
        expand(groups, block, placement * transform, lines);
    }
}

// The lines as an SVG reader places them, in drawing coordinates.
std::vector<QLineF> readLines(const QString& svg, const RS_Graphic& graphic) {
    std::map<QString, Group> groups;
    std::vector<std::pair<QString, QTransform>> open{{QString{}, QTransform{}}};
    QXmlStreamReader reader{svg};
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isEndElement()) {
            open.pop_back();
        }
        if (!reader.isStartElement()) {
            continue;
        }
        const QXmlStreamAttributes attributes = reader.attributes();
        const auto number = [&attributes](const char* name) { return attributes.value(name).toDouble(); };
        auto [id, transform] = open.back();
        if (attributes.hasAttribute("id")) {
            id = attributes.value("id").toString();
            transform = {};
        }
        transform = transformOf(attributes) * transform;
        if (reader.name() == QStringLiteral("line")) {
            groups[id].m_lines.push_back(transform.map(QLineF(number("x1"), number("y1"), number("x2"), number("y2"))));
        }
        else if (reader.name() == QStringLiteral("use")) {
            groups[id].m_uses.emplace_back(attributes.value("http://www.w3.org/1999/xlink", "href").mid(1).toString(),
                                           QTransform::fromTranslate(number("x"), number("y")) * transform);
        }
        open.emplace_back(id, transform);
    }
    REQUIRE_FALSE(reader.hasError());

    std::vector<QLineF> lines;
    expand(groups, {}, QTransform(1., 0., 0., -1., graphic.getMin().x, graphic.getMax().y), lines);
    return lines;
}

void checkExport(Drawing& drawing) {
    const auto same = [](const QLineF& a, const QLineF& b) {
        return std::hypot(a.x1() - b.x1(), a.y1() - b.y1()) < 1e-6 && std::hypot(a.x2() - b.x2(), a.y2() - b.y2()) < 1e-6;
    };
    const std::vector<QLineF> shown = drawing.shownLines();
    for (const bool inlineBlocks : {true, false}) {
        CAPTURE(inlineBlocks);
        const std::vector<QLineF> exported = readLines(drawing.svg(inlineBlocks), drawing.m_graphic);
        CHECK(exported.size() == shown.size());
        for (const QLineF& line : shown) {
            CAPTURE(line.x1(), line.y1(), line.x2(), line.y2());
            CHECK(std::any_of(exported.begin(), exported.end(), [&](const QLineF& other) { return same(line, other); }));
        }
    }
}

} // namespace

TEST_CASE("CAM/plain SVG export places a block as the drawing shows it", "[makercamsvg][insert]") {
    const RS_InsertData data = GENERATE(
        RS_InsertData("BRACKET", {30., 40.}, {1., 1.}, 0., 1, 1, {0., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {1., 1.}, M_PI / 2., 1, 1, {0., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {.5, .5}, 0., 1, 1, {0., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {-1., 1.}, 0., 1, 1, {0., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {3., -.7}, .4, 1, 1, {0., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {1., 1.}, 0., 3, 1, {50., 0.}),
        RS_InsertData("BRACKET", {30., 40.}, {1., 1.}, .4, 3, 2, {50., 25.}));
    CAPTURE(data.scaleFactor.x, data.scaleFactor.y, data.angle, data.cols, data.rows);
    Drawing drawing;
    drawing.addInsert(drawing.m_graphic, data);
    checkExport(drawing);
}

TEST_CASE("CAM/plain SVG export places a block inside a block as the drawing shows it", "[makercamsvg][insert]") {
    Drawing drawing;
    RS_Block* outer = drawing.addBlock("OUTER", {5., -3.});
    drawing.addInsert(*outer, {"BRACKET", {10., 10.}, {1., 1.}, 0., 1, 1, {0., 0.}});
    drawing.addInsert(*outer, {"BRACKET", {40., 10.}, {-2., 1.}, .7, 1, 1, {0., 0.}});
    drawing.addLine(*outer, {0., 0.}, {40., 0.}); // after the inserts, which must not move it

    drawing.addInsert(drawing.m_graphic, {"OUTER", {20., 80.}, {1., 1.}, 0., 1, 1, {0., 0.}});
    drawing.addInsert(drawing.m_graphic, {"OUTER", {150., 80.}, {1.5, .8}, -.3, 1, 1, {0., 0.}});
    checkExport(drawing);
}

TEST_CASE("CAM/plain SVG export needs no matrix for a moved block and keeps the line width of a scaled one",
          "[makercamsvg][insert]") {
    Drawing moved;
    moved.addInsert(moved.m_graphic, {"BRACKET", {30., 40.}, {1., 1.}, 0., 2, 1, {50., 0.}});
    CHECK_FALSE(moved.svg(true).contains("transform"));
    CHECK_FALSE(moved.svg(false).contains("transform"));

    Drawing scaled;
    scaled.addInsert(scaled.m_graphic, {"BRACKET", {30., 40.}, {.5, .5}, 0., 1, 1, {0., 0.}});
    CHECK(scaled.svg(true).contains("stroke-width=\"2\""));
}
