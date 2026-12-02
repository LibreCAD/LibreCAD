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
#include "lc_splinepoints.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"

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

std::vector<RS_Vector> deBoorSamples(const RawSpline& spline, const int intervals) {
    const double start = spline.knots[static_cast<std::size_t>(spline.degree)];
    const double end = spline.knots[spline.controls.size()];
    std::vector<RS_Vector> samples;
    samples.reserve(static_cast<std::size_t>(intervals + 1));
    for (int i = 0; i <= intervals; ++i) {
        const double fraction = static_cast<double>(i) / intervals;
        samples.push_back(evaluateDeBoor(spline, start + (end - start) * fraction));
    }
    return samples;
}

double distanceToPolyline(const RS_Vector& point,
                          const std::vector<RS_Vector>& polyline) {
    double best = RS_MAXDOUBLE;
    for (std::size_t i = 0; i + 1 < polyline.size(); ++i) {
        const RS_Vector start = polyline[i];
        const RS_Vector delta = polyline[i + 1] - start;
        const double denominator = std::max(delta.squared(), RS_TOLERANCE2);
        const double fraction = std::clamp(
            RS_Vector::dotP(point - start, delta) / denominator, 0.0, 1.0);
        best = std::min(best, (start + delta * fraction).distanceTo(point));
    }
    return best;
}
} // namespace

TEST_CASE("Mixed quadratic control-fit SPLINE import exposes the refit baseline",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization]") {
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

    LC_SplinePoints* imported = nullptr;
    for (RS_Entity* entity : graphic)
        if (auto* points = dynamic_cast<LC_SplinePoints*>(entity)) imported = points;
    REQUIRE(imported);
    REQUIRE(graphic.count() == 1);
    const auto& importedData = imported->getData();
    CHECK_FALSE(importedData.useControlPoints);
    CHECK(importedData.splinePoints.size() == 5);
    CHECK(importedData.controlPoints.size() == 5);

    const auto fileCurve = deBoorSamples(source, 2500);
    const double importedEnd = static_cast<double>(imported->getSegmentCount());
    REQUIRE(importedEnd > 0.0);
    std::vector<RS_Vector> importedCurve;
    importedCurve.reserve(1001);
    for (int i = 0; i <= 1000; ++i) {
        const double parameter = importedEnd * static_cast<double>(i) / 1000.0;
        const auto side = i == 1000 ? LC_CurveEvaluationSide::Left
                                    : LC_CurveEvaluationSide::Right;
        LC_CurveJet jet;
        REQUIRE(imported->tryEvaluateJet(parameter, side, jet));
        importedCurve.push_back(jet.point);
    }

    double importedToFile = 0.0;
    for (const RS_Vector& point : importedCurve)
        importedToFile = std::max(importedToFile,
                                  distanceToPolyline(point, fileCurve));
    double fileToImported = 0.0;
    for (const RS_Vector& point : fileCurve)
        fileToImported = std::max(fileToImported,
                                  distanceToPolyline(point, importedCurve));
    INFO("sampled directed nearest-polyline distances: imported-to-file "
         << importedToFile << ", file-to-imported " << fileToImported
         << " (not a continuous Hausdorff bound)");
    CHECK(importedToFile > 0.60);
    CHECK(importedToFile < 0.63);
    CHECK(fileToImported > 0.60);
    CHECK(fileToImported < 0.63);
}
