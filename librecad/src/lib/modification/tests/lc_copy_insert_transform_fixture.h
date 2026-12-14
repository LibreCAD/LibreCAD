/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_COPY_INSERT_TRANSFORM_FIXTURE_H
#define LC_COPY_INSERT_TRANSFORM_FIXTURE_H

// Shared by lc_copy_insert_transform_tests.cpp, lc_copy_insert_staging_tests.cpp
// and lc_copy_insert_preflight_tests.cpp.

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

#endif
