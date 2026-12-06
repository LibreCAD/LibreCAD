/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** Copyright (C) 2026 LibreCAD.org
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/

// Regression coverage for exact rational hatch-spline serialization.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "drw_entities.h"
#include "lc_filtertestsupport.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_spline.h"
#ifdef DWGSUPPORT
#include "lc_drwnullinterface.h"
#include "libdwgr.h"
#endif

namespace {
struct SplineCase { int degree; std::vector<double> weights; };
std::unique_ptr<RS_Graphic> drawingWithClosedSplineHatch(const SplineCase& source) {
    auto graphic = std::make_unique<RS_Graphic>();
    graphic->initForNewDocument();
    auto* hatch = new RS_Hatch(graphic.get(), RS_HatchData(true, 1.0, 0.0, QStringLiteral("SOLID")));
    auto* loop = new RS_EntityContainer(hatch);
    auto* spline = new RS_Spline(loop, RS_SplineData(source.degree, false));
    const std::vector<RS_Vector> corners{{0, 0}, {60, 0}, {60, 40}, {0, 40}};
    for (std::size_t i = 0; i < corners.size(); ++i) spline->addControlPoint(corners[i], source.weights[i]);
    spline->setClosed(true);
    spline->update();
    loop->addEntity(spline);
    hatch->addEntity(loop);
    graphic->addEntity(hatch);
    hatch->update();
    return graphic;
}
std::vector<RS_Hatch*> hatchesOf(RS_Graphic& graphic) {
    std::vector<RS_Hatch*> hatches;
    for (auto* entity : graphic) if (auto* hatch = dynamic_cast<RS_Hatch*>(entity)) hatches.push_back(hatch);
    return hatches;
}
std::vector<double> numbers(const std::vector<std::string>& input) {
    std::vector<double> result;
    for (const auto& value : input) result.push_back(std::stod(value));
    return result;
}
#ifdef DWGSUPPORT
class HatchCapture : public lc::test::NullDrwInterface {
public:
    void addHatch(const DRW_Hatch* hatch) override { if (hatch) hatches.push_back(*hatch); }
    std::vector<DRW_Hatch> hatches;
};
#endif
}

TEST_CASE("Hatch spline export preserves near-unit rational weights",
          "[hatch][spline][near-unit][dxf]") {
    lc::test::QuietLog quiet;
    REQUIRE(lc::test::ensureSettings());
    const int degree = GENERATE(2, 3);
    const RS2::FormatType format = GENERATE(RS2::FormatDXFRW2000, RS2::FormatDXFRW2018);
    const std::vector<double> weights{1.0, std::nextafter(1.0, 2.0),
                                      1.0 + 0x1p-40, std::nextafter(1.0, 0.0)};
    auto drawing = drawingWithClosedSplineHatch({degree, weights});
    const auto hatch = hatchesOf(*drawing);
    REQUIRE(hatch.size() == 1);
    REQUIRE(hatch.front()->getUpdateError() == RS_Hatch::HATCH_OK);
    const lc::test::OutputDirectory out("hatch_near_unit_weights");
    const auto file = out.file("near_unit.dxf");
    REQUIRE(lc::test::exportDrawing(*drawing, file, format));
    const auto records = lc::test::dxfRecords(file, "HATCH");
    REQUIRE(records.size() == 1);
    const auto written = numbers(records.front().own(42));
    REQUIRE(written.size() == weights.size() + static_cast<std::size_t>(degree));
    for (std::size_t i = 0; i < written.size(); ++i) {
        INFO("weight " << i);
        CHECK(written[i] == weights[i % weights.size()]);
    }
}


#ifdef DWGSUPPORT
TEST_CASE("DWG hatch spline export preserves near-unit rational weights",
          "[hatch][spline][near-unit][dwg]") {
    lc::test::QuietLog quiet;
    REQUIRE(lc::test::ensureSettings());
    const int degree = GENERATE(2, 3);
    const RS2::FormatType format = GENERATE(RS2::FormatDWG, RS2::FormatDWG2018);
    const std::vector<double> weights{1.0, std::nextafter(1.0, 2.0),
                                      1.0 + 0x1p-40, std::nextafter(1.0, 0.0)};
    auto drawing = drawingWithClosedSplineHatch({degree, weights});
    const auto hatch = hatchesOf(*drawing);
    REQUIRE(hatch.size() == 1);
    REQUIRE(hatch.front()->getUpdateError() == RS_Hatch::HATCH_OK);
    const lc::test::OutputDirectory out("hatch_near_unit_weights_dwg");
    const auto file = out.file("near_unit.dwg");
    REQUIRE(lc::test::exportDrawing(*drawing, file, format));
    HatchCapture capture;
    dwgR reader(file.string().c_str());
    REQUIRE(reader.read(&capture, true));
    REQUIRE(capture.hatches.size() == 1);
    REQUIRE(capture.hatches.front().looplist.size() == 1);
    const auto& edges = capture.hatches.front().looplist.front()->objlist;
    REQUIRE(edges.size() == 1);
    const auto* spline = dynamic_cast<const DRW_Spline*>(edges.front().get());
    REQUIRE(spline);
    CHECK((spline->flags & 0x4) != 0);
    REQUIRE(spline->controllist.size() == weights.size() + static_cast<std::size_t>(degree));
    for (std::size_t i = 0; i < spline->controllist.size(); ++i) {
        INFO("weight " << i);
        REQUIRE(spline->controllist[i]);
        CHECK(spline->controllist[i]->z == weights[i % weights.size()]);
    }
}


#endif
