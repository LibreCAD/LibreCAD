/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <vector>

#include <QByteArray>
#include <QCryptographicHash>

#include "drw_entities.h"
#include "lc_filtertestsupport.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_pen.h"
#include "rs_spline.h"

namespace {
struct RawSpline {
    int degree = 0;
    std::vector<RS_Vector> controls;
    std::vector<RS_Vector> fitPoints;
    std::vector<double> knots;
    std::vector<double> weights;
    double fitTolerance = 0.0;
};

class CaptureFilter final : public RS_FilterDXFRW {
public:
    std::vector<RawSpline> splines;

    void addSpline(const DRW_Spline* input) override {
        REQUIRE(input);
        RawSpline captured;
        captured.degree = input->degree;
        captured.knots = input->knotslist;
        captured.weights = input->weightlist;
        captured.fitTolerance = input->tolfit;
        for (const auto& point : input->controllist)
            captured.controls.emplace_back(point->x, point->y, point->z);
        for (const auto& point : input->fitlist)
            captured.fitPoints.emplace_back(point->x, point->y, point->z);
        splines.push_back(std::move(captured));
        RS_FilterDXFRW::addSpline(input);
    }
};

/** Independent homogeneous de Boor evaluation; it does not call RS_Spline. */
RS_Vector evaluateDeBoor(const RawSpline& spline, const double parameter) {
    struct HomogeneousPoint {
        double x;
        double y;
        double weight;
    };
    const int degree = spline.degree;
    const int lastControl = static_cast<int>(spline.controls.size()) - 1;
    const double end = spline.knots[static_cast<std::size_t>(lastControl + 1)];
    int span = lastControl;
    if (parameter < end) {
        const auto first = spline.knots.begin() + degree;
        const auto last = spline.knots.begin() + lastControl + 2;
        span = static_cast<int>(std::distance(spline.knots.begin(),
            std::upper_bound(first, last, parameter))) - 1;
    }

    std::vector<HomogeneousPoint> work(static_cast<std::size_t>(degree + 1));
    for (int local = 0; local <= degree; ++local) {
        const auto index = static_cast<std::size_t>(span - degree + local);
        const double weight = spline.weights.empty() ? 1.0 : spline.weights[index];
        const RS_Vector& point = spline.controls[index];
        work[static_cast<std::size_t>(local)] = {
            point.x * weight, point.y * weight, weight};
    }

    for (int order = 1; order <= degree; ++order) {
        for (int local = degree; local >= order; --local) {
            const int knotIndex = span - degree + local;
            const double left = spline.knots[static_cast<std::size_t>(knotIndex)];
            const double right = spline.knots[static_cast<std::size_t>(
                knotIndex + degree - order + 1)];
            const double alpha = (parameter - left) / (right - left);
            const auto current = static_cast<std::size_t>(local);
            const auto previous = static_cast<std::size_t>(local - 1);
            const auto mix = [alpha](const double a, const double b) {
                return a + alpha * (b - a);
            };
            work[current] = {
                mix(work[previous].x, work[current].x),
                mix(work[previous].y, work[current].y),
                mix(work[previous].weight, work[current].weight)};
        }
    }
    const auto& result = work[static_cast<std::size_t>(degree)];
    return {result.x / result.weight, result.y / result.weight};
}

} // namespace

TEST_CASE("Mixed quadratic control-fit SPLINE preserves its control net and fit data",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][roundtrip]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";
    const std::string bytes = lc::test::fileBytes(inputPath);
    REQUIRE(bytes.size() == 386);
    CHECK(QCryptographicHash::hash(QByteArray::fromStdString(bytes),
        QCryptographicHash::Sha256).toHex().toStdString() ==
        "5d4a6ded4e2fb478f107f1fd3883b0c299159d075637a1ceb0fbcab3447ab869");

    RS_Graphic graphic;
    graphic.initForNewDocument();
    CaptureFilter filter;
    REQUIRE(filter.fileImport(graphic, QString::fromStdString(inputPath.string()),
                              RS2::FormatDXFRW));
    REQUIRE(filter.splines.size() == 1);
    const RawSpline& source = filter.splines.front();
    CHECK(source.degree == 2);
    REQUIRE(source.controls.size() == 4);
    const std::vector<RS_Vector> expectedControls{
        {0.0, 0.0}, {2.0, 8.0}, {8.0, -1.0}, {10.0, 0.0}};
    REQUIRE(source.controls.size() == expectedControls.size());
    for (std::size_t i = 0; i < expectedControls.size(); ++i)
        CHECK(source.controls[i].distanceTo(expectedControls[i]) < 1e-12);
    const std::vector<double> expectedKnots{0.0, 0.0, 0.0, 0.5, 1.0, 1.0, 1.0};
    CHECK(source.knots == expectedKnots);
    CHECK(source.weights.empty());
    REQUIRE(source.fitPoints.size() == 5);
    CHECK(std::abs(source.fitTolerance - 1e-10) < 1e-20);

    const std::vector<double> fitParameters{0.0, 0.2, 0.4, 0.8, 1.0};
    for (std::size_t i = 0; i < fitParameters.size(); ++i)
        CHECK(source.fitPoints[i].distanceTo(
            evaluateDeBoor(source, fitParameters[i])) < 1e-12);

    RS_Spline* imported = nullptr;
    for (RS_Entity* entity : graphic)
        if (auto* spline = dynamic_cast<RS_Spline*>(entity)) imported = spline;
    REQUIRE(imported);
    REQUIRE(graphic.count() == 1);
    REQUIRE(imported->getLayer() != nullptr);
    CHECK(imported->getLayer()->getName() == "0");
    const RS_Pen importedPen = imported->getPen(false);
    const RS_SplineData& importedData = imported->getData();
    CHECK(importedData.degree == source.degree);
    CHECK(importedData.controlPoints.size() == source.controls.size());
    for (std::size_t i = 0; i < source.controls.size(); ++i)
        CHECK(importedData.controlPoints[i].distanceTo(source.controls[i]) < 1e-12);
    CHECK(importedData.knotslist == source.knots);
    if (source.weights.empty()) {
        CHECK(std::all_of(importedData.weights.begin(), importedData.weights.end(),
                          [](double weight) { return weight == 1.0; }));
    } else {
        CHECK(importedData.weights == source.weights);
    }
    CHECK(importedData.fitPoints.size() == source.fitPoints.size());
    for (std::size_t i = 0; i < source.fitPoints.size(); ++i)
        CHECK(importedData.fitPoints[i].distanceTo(source.fitPoints[i]) < 1e-12);
    CHECK(std::abs(importedData.fitTolerance - source.fitTolerance) < 1e-20);
    REQUIRE(imported->validate());

    double start = 0.0;
    double end = 0.0;
    REQUIRE(imported->getParameterDomain(start, end));
    for (int i = 0; i <= 1000; ++i) {
        const double fraction = static_cast<double>(i) / 1000.0;
        const double parameter = start + (end - start) * fraction;
        LC_CurveJet jet;
        const auto side = i == 1000 ? LC_CurveEvaluationSide::Left
                                    : LC_CurveEvaluationSide::Right;
        REQUIRE(imported->tryEvaluateJet(parameter, side, jet));
        CHECK(jet.point.distanceTo(evaluateDeBoor(source, fraction)) < 1e-10);
    }

    lc::test::OutputDirectory output("mixed-control-fit-dxf-roundtrip");
    const auto outputPath = output.file("unchanged-mixed-quadratic.dxf");
    REQUIRE(lc::test::exportDrawing(graphic, outputPath, RS2::FormatDXFRW));

    RS_Graphic reopened;
    reopened.initForNewDocument();
    CaptureFilter reopenedFilter;
    REQUIRE(reopenedFilter.fileImport(reopened, lc::test::toQString(outputPath),
                                      RS2::FormatDXFRW));
    REQUIRE(reopenedFilter.splines.size() == 1);
    REQUIRE(reopened.count() == 1);
    RS_Spline* reopenedSpline = nullptr;
    for (RS_Entity* entity : reopened)
        if (auto* spline = dynamic_cast<RS_Spline*>(entity))
            reopenedSpline = spline;
    REQUIRE(reopenedSpline);
    REQUIRE(reopenedSpline->getLayer() != nullptr);
    CHECK(reopenedSpline->getLayer()->getName() == imported->getLayer()->getName());
    const RS_Pen reopenedPen = reopenedSpline->getPen(false);
    CHECK(reopenedPen.getColor().toQColor() == importedPen.getColor().toQColor());
    CHECK(reopenedPen.getColor().getFlags() == importedPen.getColor().getFlags());
    CHECK(reopenedPen.getWidth() == importedPen.getWidth());
    CHECK(reopenedPen.getLineType() == importedPen.getLineType());
    const RawSpline& written = reopenedFilter.splines.front();
    CHECK(written.degree == source.degree);
    CHECK(written.controls.size() == source.controls.size());
    for (std::size_t i = 0; i < source.controls.size(); ++i)
        CHECK(written.controls[i].distanceTo(source.controls[i]) < 1e-12);
    CHECK(written.knots == source.knots);
    CHECK((written.weights.empty() ||
           std::all_of(written.weights.begin(), written.weights.end(),
                       [](double weight) { return weight == 1.0; })));
    REQUIRE(written.fitPoints.size() == source.fitPoints.size());
    for (std::size_t i = 0; i < source.fitPoints.size(); ++i)
        CHECK(written.fitPoints[i].distanceTo(source.fitPoints[i]) < 1e-12);
    CHECK(std::abs(written.fitTolerance - source.fitTolerance) < 1e-20);
}
