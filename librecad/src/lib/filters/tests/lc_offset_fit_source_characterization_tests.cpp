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
#include "lc_selectedset.h"
#include "lc_selectedsetlistener.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_line.h"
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

TEST_CASE("Mixed fit source is not rebound after a selection callback mutates it",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][callback]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";

    struct Observer final : LC_SelectedSetListener {
        RS_Spline* spline = nullptr;
        bool mutate = false;
        int calls = 0;
        void selectionChanged() override {
            ++calls;
            if (mutate) spline->getData().fitPoints[1].x += 7.0;
        }
    };

    for (const bool mutate : {false, true}) {
        INFO("mutating callback=" << mutate);
        RS_Graphic graphic;
        graphic.initForNewDocument();
        CaptureFilter filter;
        REQUIRE(filter.fileImport(graphic, QString::fromStdString(inputPath.string()),
                                  RS2::FormatDXFRW));
        REQUIRE(filter.splines.size() == 1);
        const RawSpline source = filter.splines.front();
        RS_Spline* spline = nullptr;
        for (RS_Entity* entity : graphic)
            if (auto* candidate = dynamic_cast<RS_Spline*>(entity)) spline = candidate;
        REQUIRE(spline);
        REQUIRE(spline->hasCurrentFitDefinition());
        REQUIRE(spline->count() > 0);
        const RS_SplineData before = spline->getData();
        REQUIRE(before.fitPoints.size() > 1);
        graphic.select(QList<RS_Entity*>{spline->first()});
        REQUIRE_FALSE(graphic.getSelection()->isEmpty());
        Observer observer;
        observer.spline = spline;
        observer.mutate = mutate;
        graphic.getSelection()->addListener(&observer);

        const RS_Vector delta{0.1, 0.2};
        spline->move(delta);
        graphic.getSelection()->removeListener(&observer);
        CHECK(observer.calls == 1);
        CHECK(graphic.getSelection()->isEmpty());
        REQUIRE(spline->validate());
        CHECK(spline->hasCurrentFitDefinition() == !mutate);
        const auto& after = spline->getData();
        CHECK(after.degree == before.degree);
        CHECK(after.knotslist == before.knotslist);
        CHECK(after.weights == before.weights);
        CHECK(after.fitTolerance == before.fitTolerance);
        REQUIRE(after.controlPoints.size() == before.controlPoints.size());
        REQUIRE(after.fitPoints.size() == before.fitPoints.size());
        for (std::size_t i = 0; i < before.controlPoints.size(); ++i)
            CHECK(after.controlPoints[i].distanceTo(before.controlPoints[i] + delta) < 1e-12);
        for (std::size_t i = 0; i < before.fitPoints.size(); ++i) {
            RS_Vector expected = before.fitPoints[i] + delta;
            if (mutate && i == 1) expected.x += 7.0;
            CHECK(after.fitPoints[i].distanceTo(expected) < 1e-12);
        }
        REQUIRE(spline->count() > 0);
        REQUIRE(spline->getMin().valid);
        REQUIRE(spline->getMax().valid);
        const auto* firstLine = dynamic_cast<const RS_Line*>(spline->first());
        const auto* lastLine = dynamic_cast<const RS_Line*>(spline->entityAt(spline->count() - 1));
        REQUIRE(firstLine);
        REQUIRE(lastLine);
        CHECK(firstLine->getParent() == spline);
        CHECK(lastLine->getParent() == spline);
        CHECK(firstLine->getStartpoint().distanceTo(evaluateDeBoor(source, 0.0) + delta) < 1e-10);
        CHECK(lastLine->getEndpoint().distanceTo(evaluateDeBoor(source, 1.0) + delta) < 1e-10);
        double start = 0.0, end = 0.0;
        REQUIRE(spline->getParameterDomain(start, end));
        for (int i = 0; i <= 100; ++i) {
            const double fraction = static_cast<double>(i) / 100.0;
            LC_CurveJet jet;
            const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            REQUIRE(spline->tryEvaluateJet(start + (end - start) * fraction, side, jet));
            const RS_Vector expected = evaluateDeBoor(source, fraction) + delta;
            CHECK(jet.point.distanceTo(expected) < 1e-10);
            // The bounds are derived from the displayed approximation.
            CHECK(expected.x >= spline->getMin().x - 0.02);
            CHECK(expected.x <= spline->getMax().x + 0.02);
            CHECK(expected.y >= spline->getMin().y - 0.02);
            CHECK(expected.y <= spline->getMax().y + 0.02);
        }
    }
}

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

TEST_CASE("Mixed quadratic SPLINE does not export stale fit source after direct mutation",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][stale-source]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";

    RS_Graphic graphic;
    graphic.initForNewDocument();
    CaptureFilter inputFilter;
    REQUIRE(inputFilter.fileImport(graphic, QString::fromStdString(inputPath.string()),
                                   RS2::FormatDXFRW));
    REQUIRE(inputFilter.splines.size() == 1);
    RS_Spline* spline = nullptr;
    for (RS_Entity* entity : graphic)
        if (auto* candidate = dynamic_cast<RS_Spline*>(entity)) spline = candidate;
    REQUIRE(spline);
    REQUIRE(spline->hasCurrentFitDefinition());
    REQUIRE(spline->validate());
    REQUIRE(spline->getLayer() != nullptr);

    const RS_Pen sourcePen = spline->getPen(false);
    const auto sourceLayer = spline->getLayer()->getName();
    const RS_SplineData originalData = spline->getData();
    RS_Spline transformed(nullptr, originalData);
    REQUIRE(transformed.hasCurrentFitDefinition());
    transformed.move({3.0, -4.0});
    CHECK(transformed.hasCurrentFitDefinition());
    const auto checkTransformRetainsFitBinding = [&](const auto& transform) {
        RS_Spline candidate(nullptr, originalData);
        REQUIRE(candidate.hasCurrentFitDefinition());
        transform(candidate);
        CHECK(candidate.hasCurrentFitDefinition());
    };
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.rotate({0.0, 0.0}, 0.25);
    });
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.rotate({0.0, 0.0}, {0.0, 0.0, 0.25});
    });
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.scale({0.0, 0.0}, {2.0, 0.5});
    });
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.shear(0.25);
    });
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.mirror({0.0, 0.0}, {1.0, 0.0});
    });
    checkTransformRetainsFitBinding([](RS_Spline& candidate) {
        candidate.revertDirection();
    });

    const auto checkDirectMutationMakesFitSourceStale =
        [&](const auto& mutate) {
            RS_Spline mutated(nullptr, originalData);
            REQUIRE(mutated.hasCurrentFitDefinition());
            mutate(mutated.getData());
            CHECK_FALSE(mutated.hasCurrentFitDefinition());
        };
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.controlPoints[1].y += 0.125;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.knotslist[1] += 0.001;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.weights[0] += 0.001;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.fitPoints.front().y += 0.125;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.fitTolerance *= 2.0;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.fitTangentsConstrained = true;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.fitStartTangent.x += 0.125;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.fitEndTangent.y += 0.125;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.degree = 3;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.type = RS_SplineData::SplineType::Standard;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.savedOpenType = RS_SplineData::SplineType::Standard;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.savedOpenKnots.push_back(0.25);
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.m_closedFlag = true;
    });
    checkDirectMutationMakesFitSourceStale([](RS_SplineData& data) {
        data.m_periodicFlag = true;
    });
    RS_Spline staleCloneSource(nullptr, originalData);
    staleCloneSource.getData().controlPoints[1].y += 0.125;
    std::unique_ptr<RS_Entity> staleClone(staleCloneSource.clone());
    auto* staleCloneSpline = dynamic_cast<RS_Spline*>(staleClone.get());
    REQUIRE(staleCloneSpline);
    CHECK_FALSE(staleCloneSpline->hasCurrentFitDefinition());
    staleCloneSpline->move({3.0, -4.0});
    CHECK_FALSE(staleCloneSpline->hasCurrentFitDefinition());

    const auto checkEditDropsFitDefinition = [&](const auto& edit) {
        RS_Spline edited(nullptr, originalData);
        REQUIRE(edited.hasCurrentFitDefinition());
        edit(edited);
        CHECK(edited.getData().fitPoints.empty());
        CHECK_FALSE(edited.hasCurrentFitDefinition());
    };
    checkEditDropsFitDefinition([](RS_Spline& edited) {
        edited.addControlPoint({12.0, 2.0});
    });
    checkEditDropsFitDefinition([](RS_Spline& edited) {
        edited.removeLastControlPoint();
    });
    checkEditDropsFitDefinition([](RS_Spline& edited) {
        edited.insertControlPoint(1, {1.0, 1.0});
    });
    checkEditDropsFitDefinition([](RS_Spline& edited) {
        edited.removeControlPoint(1);
    });
    checkEditDropsFitDefinition([](RS_Spline& edited) {
        edited.setDegree(3);
    });

    spline->getData().controlPoints[1].y += 0.125;
    spline->update();
    CHECK_FALSE(spline->hasCurrentFitDefinition());
    REQUIRE(spline->validate());

    const RS_SplineData editedData = spline->getData();

    lc::test::OutputDirectory output("mixed-control-fit-stale-source");
    const auto outputPath = output.file("edited-control-net.dxf");
    REQUIRE(lc::test::exportDrawing(graphic, outputPath, RS2::FormatDXFRW));

    RS_Graphic reopened;
    reopened.initForNewDocument();
    CaptureFilter outputFilter;
    REQUIRE(outputFilter.fileImport(reopened, lc::test::toQString(outputPath),
                                    RS2::FormatDXFRW));
    REQUIRE(outputFilter.splines.size() == 1);
    REQUIRE(reopened.count() == 1);
    RS_Spline* reopenedSpline = nullptr;
    for (RS_Entity* entity : reopened)
        if (auto* candidate = dynamic_cast<RS_Spline*>(entity)) reopenedSpline = candidate;
    REQUIRE(reopenedSpline);
    REQUIRE(reopenedSpline->getLayer() != nullptr);
    CHECK(reopenedSpline->getLayer()->getName() == sourceLayer);
    const RS_Pen reopenedPen = reopenedSpline->getPen(false);
    CHECK(reopenedPen.getColor().toQColor() == sourcePen.getColor().toQColor());
    CHECK(reopenedPen.getColor().getFlags() == sourcePen.getColor().getFlags());
    CHECK(reopenedPen.getWidth() == sourcePen.getWidth());
    CHECK(reopenedPen.getLineType() == sourcePen.getLineType());

    const RawSpline& written = outputFilter.splines.front();
    CHECK(written.controls.size() == editedData.controlPoints.size());
    CHECK(written.knots == editedData.knotslist);
    CHECK(written.fitPoints.empty());
    CHECK(reopenedSpline->getData().fitPoints.empty());
    REQUIRE(written.controls.size() == editedData.controlPoints.size());
    for (std::size_t i = 0; i < editedData.controlPoints.size(); ++i)
        CHECK(written.controls[i].distanceTo(editedData.controlPoints[i]) < 1e-12);

    double start = 0.0;
    double end = 0.0;
    REQUIRE(reopenedSpline->getParameterDomain(start, end));
    for (int i = 0; i <= 100; ++i) {
        const double fraction = static_cast<double>(i) / 100.0;
        LC_CurveJet jet;
        const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                   : LC_CurveEvaluationSide::Right;
        REQUIRE(reopenedSpline->tryEvaluateJet(start + (end - start) * fraction,
                                                side, jet));
        CHECK(jet.point.distanceTo(evaluateDeBoor(written, fraction)) < 1e-10);
    }
}

TEST_CASE("Mixed quadratic transforms preserve fit source and independently evaluated locus",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][transform]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";
    RS_Graphic graphic;
    graphic.initForNewDocument();
    CaptureFilter filter;
    REQUIRE(filter.fileImport(graphic, QString::fromStdString(inputPath.string()),
                              RS2::FormatDXFRW));
    REQUIRE(filter.splines.size() == 1);
    const RawSpline& source = filter.splines.front();
    RS_Spline* imported = nullptr;
    for (RS_Entity* entity : graphic)
        if (auto* spline = dynamic_cast<RS_Spline*>(entity)) imported = spline;
    REQUIRE(imported);
    const RS_SplineData original = imported->getData();

    const auto check = [&](const auto& transform, const auto& expected,
                           const bool reversed = false, const double toleranceFactor = 1.0,
                           const bool allowOneToleranceUlp = false) {
        RS_Spline candidate(nullptr, original);
        REQUIRE(candidate.hasCurrentFitDefinition());
        transform(candidate);
        REQUIRE(candidate.hasCurrentFitDefinition());
        REQUIRE(candidate.validate());
        const auto& result = candidate.getData();
        CHECK(result.degree == original.degree);
        CHECK(result.knotslist == original.knotslist);
        CHECK(result.weights == original.weights);
        const double expectedTolerance = original.fitTolerance * toleranceFactor;
        if (allowOneToleranceUlp) {
            CHECK(result.fitTolerance >= std::nextafter(expectedTolerance,
                                                        -std::numeric_limits<double>::infinity()));
            CHECK(result.fitTolerance <= std::nextafter(expectedTolerance,
                                                        std::numeric_limits<double>::infinity()));
        }
        else {
            CHECK(result.fitTolerance == expectedTolerance);
        }
        REQUIRE(result.fitPoints.size() == source.fitPoints.size());
        for (std::size_t i = 0; i < source.fitPoints.size(); ++i) {
            const auto sourceIndex = reversed ? source.fitPoints.size() - 1 - i : i;
            CHECK(result.fitPoints[i].distanceTo(expected(source.fitPoints[sourceIndex])) < 1e-10);
        }
        double start = 0.0, end = 0.0;
        REQUIRE(candidate.getParameterDomain(start, end));
        for (int i = 0; i <= 100; ++i) {
            const double fraction = static_cast<double>(i) / 100.0;
            LC_CurveJet jet;
            const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            REQUIRE(candidate.tryEvaluateJet(start + (end - start) * fraction, side, jet));
            const double sourceParameter = reversed ? 1.0 - fraction : fraction;
            CHECK(jet.point.distanceTo(expected(evaluateDeBoor(source, sourceParameter))) < 1e-9);
        }
    };

    check([](RS_Spline& s) { s.move({3.0, -4.0}); },
          [](const RS_Vector& p) { return RS_Vector{p.x + 3.0, p.y - 4.0}; });
    const double angle = 0.25;
    const double c = std::cos(angle), sn = std::sin(angle);
    const auto rotated = [=](const RS_Vector& p) {
        return RS_Vector{c * p.x - sn * p.y, sn * p.x + c * p.y};
    };
    check([=](RS_Spline& s) { s.rotate({0.0, 0.0}, angle); }, rotated);
    check([=](RS_Spline& s) { s.rotate({0.0, 0.0}, RS_Vector{c, sn}); }, rotated);
    check([](RS_Spline& s) { s.scale({0.0, 0.0}, {2.0, 0.5}); },
          [](const RS_Vector& p) { return RS_Vector{2.0 * p.x, 0.5 * p.y}; }, false, 2.0);
    check([](RS_Spline& s) { s.shear(0.25); },
          [](const RS_Vector& p) { return RS_Vector{p.x + 0.25 * p.y, p.y}; },
          false, std::sqrt(1.0 + 0.25 * 0.25 / 4.0) + 0.25 / 2.0, true);
    check([](RS_Spline& s) { s.mirror({0.0, 0.0}, {1.0, 0.0}); },
          [](const RS_Vector& p) { return RS_Vector{p.x, -p.y}; });
    check([](RS_Spline& s) { s.revertDirection(); },
          [](const RS_Vector& p) { return p; }, true);
}

TEST_CASE("Mixed quadratic fit binding survives high-origin localization without rebinding stale data",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][transform][high-origin]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";
    RS_Graphic graphic;
    graphic.initForNewDocument();
    CaptureFilter filter;
    REQUIRE(filter.fileImport(graphic, QString::fromStdString(inputPath.string()),
                              RS2::FormatDXFRW));
    REQUIRE(filter.splines.size() == 1);
    RS_Spline* imported = nullptr;
    for (RS_Entity* entity : graphic)
        if (auto* spline = dynamic_cast<RS_Spline*>(entity)) imported = spline;
    REQUIRE(imported);

    // The fit samples are fractional. Capture their rounded world coordinates
    // before subtracting the origin so the oracle does not assume the addition
    // preserved every low bit at this scale.
    constexpr double originX = 1099511627776.0;  // 2^40
    constexpr double originY = -1099511627776.0;
    RS_SplineData world = imported->getData();
    for (auto& point : world.controlPoints) {
        point.x += originX;
        point.y += originY;
    }
    for (auto& point : world.fitPoints) {
        point.x += originX;
        point.y += originY;
    }

    for (const bool stale : {false, true}) {
        INFO("stale=" << stale);
        RS_Spline candidate(nullptr, world);
        REQUIRE(candidate.hasCurrentFitDefinition());
        if (stale) {
            candidate.getData().controlPoints[1].y += 0.25;
            candidate.update();
            REQUIRE_FALSE(candidate.hasCurrentFitDefinition());
        }
        const RS_SplineData before = candidate.getData();
        RawSpline localOracle;
        localOracle.degree = static_cast<int>(before.degree);
        localOracle.knots = before.knotslist;
        localOracle.weights = before.weights;
        for (const auto& point : before.controlPoints)
            localOracle.controls.emplace_back(point.x - originX, point.y - originY, point.z);

        candidate.move({-originX, -originY});
        REQUIRE(candidate.validate());
        CHECK(candidate.hasCurrentFitDefinition() == !stale);
        const auto& actual = candidate.getData();
        CHECK(actual.degree == before.degree);
        CHECK(actual.type == before.type);
        CHECK(actual.savedOpenType == before.savedOpenType);
        CHECK(actual.savedOpenKnots == before.savedOpenKnots);
        CHECK(actual.m_closedFlag == before.m_closedFlag);
        CHECK(actual.m_periodicFlag == before.m_periodicFlag);
        CHECK(actual.knotslist == before.knotslist);
        CHECK(actual.weights == before.weights);
        CHECK(actual.fitTolerance == before.fitTolerance);
        CHECK(actual.fitTangentsConstrained == before.fitTangentsConstrained);
        CHECK(actual.fitStartTangent.x == before.fitStartTangent.x);
        CHECK(actual.fitStartTangent.y == before.fitStartTangent.y);
        CHECK(actual.fitStartTangent.z == before.fitStartTangent.z);
        CHECK(actual.fitEndTangent.x == before.fitEndTangent.x);
        CHECK(actual.fitEndTangent.y == before.fitEndTangent.y);
        CHECK(actual.fitEndTangent.z == before.fitEndTangent.z);
        REQUIRE(actual.controlPoints.size() == before.controlPoints.size());
        REQUIRE(actual.fitPoints.size() == before.fitPoints.size());
        for (std::size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(actual.controlPoints[i].x == before.controlPoints[i].x - originX);
            CHECK(actual.controlPoints[i].y == before.controlPoints[i].y - originY);
            CHECK(actual.controlPoints[i].z == before.controlPoints[i].z);
        }
        for (std::size_t i = 0; i < before.fitPoints.size(); ++i) {
            CHECK(actual.fitPoints[i].x == before.fitPoints[i].x - originX);
            CHECK(actual.fitPoints[i].y == before.fitPoints[i].y - originY);
            CHECK(actual.fitPoints[i].z == before.fitPoints[i].z);
        }

        double start = 0.0, end = 0.0;
        REQUIRE(candidate.getParameterDomain(start, end));
        REQUIRE(candidate.count() > 0);
        REQUIRE(candidate.getMin().valid);
        REQUIRE(candidate.getMax().valid);
        for (int i = 0; i <= 100; ++i) {
            const double fraction = static_cast<double>(i) / 100.0;
            LC_CurveJet jet;
            const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            REQUIRE(candidate.tryEvaluateJet(start + (end - start) * fraction, side, jet));
            const RS_Vector expected = evaluateDeBoor(localOracle, fraction);
            CHECK(jet.point.distanceTo(expected) < 1e-10);
            // Display bounds are based on a polyline approximation, so allow
            // its documented relative tessellation error around sampled points.
            CHECK(expected.x >= candidate.getMin().x - 0.02);
            CHECK(expected.x <= candidate.getMax().x + 0.02);
            CHECK(expected.y >= candidate.getMin().y - 0.02);
            CHECK(expected.y <= candidate.getMax().y + 0.02);
        }
        const auto* firstLine = dynamic_cast<const RS_Line*>(candidate.entityAt(0));
        const auto* lastLine = dynamic_cast<const RS_Line*>(candidate.entityAt(candidate.count() - 1));
        REQUIRE(firstLine);
        REQUIRE(lastLine);
        CHECK(firstLine->getStartpoint().distanceTo(evaluateDeBoor(localOracle, 0.0)) < 1e-10);
        CHECK(lastLine->getEndpoint().distanceTo(evaluateDeBoor(localOracle, 1.0)) < 1e-10);
    }
}

TEST_CASE("Mixed quadratic high-origin DXF retains the control locus and current fit intent",
          "[dxf][filter][spline][fit-points][mixed-control-fit][characterization][high-origin][roundtrip]") {
    lc::test::ensureSettings();
    lc::test::QuietLog quiet;
    const auto inputPath = std::filesystem::path(LIBRECAD_TEST_DIR) /
        "offsetcurve_fit_repro" / "mixed-quadratic-control-fit.dxf";
    constexpr double originX = 1099511627776.0;  // 2^40
    constexpr double originY = -1099511627776.0;
    const RS_Vector offset{originX, originY};
    lc::test::OutputDirectory output("mixed-control-fit-high-origin-roundtrip");

    for (const bool stale : {false, true}) {
        INFO("stale=" << stale);
        RS_Graphic graphic;
        graphic.initForNewDocument();
        CaptureFilter input;
        REQUIRE(input.fileImport(graphic, QString::fromStdString(inputPath.string()),
                                 RS2::FormatDXFRW));
        RS_Spline* spline = nullptr;
        for (RS_Entity* entity : graphic)
            if (auto* candidate = dynamic_cast<RS_Spline*>(entity)) spline = candidate;
        REQUIRE(spline);
        REQUIRE(spline->hasCurrentFitDefinition());
        spline->move(offset);
        REQUIRE(spline->hasCurrentFitDefinition());
        if (stale) {
            spline->getData().controlPoints[1].y += 0.25;
            spline->update();
            REQUIRE_FALSE(spline->hasCurrentFitDefinition());
        }
        const RS_SplineData before = spline->getData();
        RawSpline oracle;
        oracle.degree = static_cast<int>(before.degree);
        oracle.knots = before.knotslist;
        oracle.weights = before.weights;
        for (const auto& point : before.controlPoints)
            oracle.controls.emplace_back(point.x - originX, point.y - originY, point.z);
        const auto path = output.file(stale ? "stale.dxf" : "current.dxf");
        REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW));

        RS_Graphic reopened;
        reopened.initForNewDocument();
        CaptureFilter read;
        REQUIRE(read.fileImport(reopened, lc::test::toQString(path), RS2::FormatDXFRW));
        REQUIRE(read.splines.size() == 1);
        REQUIRE(reopened.count() == 1);
        RS_Spline* result = nullptr;
        for (RS_Entity* entity : reopened)
            if (auto* candidate = dynamic_cast<RS_Spline*>(entity)) result = candidate;
        REQUIRE(result);
        REQUIRE(result->validate());
        REQUIRE(result->getLayer());
        REQUIRE(spline->getLayer());
        CHECK(result->getLayer()->getName() == spline->getLayer()->getName());
        CHECK(result->getPen(false).getLineType() == spline->getPen(false).getLineType());
        const auto& written = read.splines.front();
        CHECK(written.degree == oracle.degree);
        CHECK(written.knots == oracle.knots);
        REQUIRE(written.controls.size() == before.controlPoints.size());
        for (std::size_t i = 0; i < written.controls.size(); ++i)
            CHECK(written.controls[i].distanceTo(before.controlPoints[i]) < 0.001);
        if (stale) {
            CHECK(written.fitPoints.empty());
        } else {
            REQUIRE(written.fitPoints.size() == before.fitPoints.size());
            for (std::size_t i = 0; i < written.fitPoints.size(); ++i)
                CHECK(written.fitPoints[i].distanceTo(before.fitPoints[i]) < 0.001);
            CHECK(written.fitTolerance == before.fitTolerance);
        }
        double start = 0.0, end = 0.0;
        REQUIRE(result->getParameterDomain(start, end));
        for (int i = 0; i <= 100; ++i) {
            const double fraction = static_cast<double>(i) / 100.0;
            const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right;
            LC_CurveJet jet;
            REQUIRE(result->tryEvaluateJet(start + (end - start) * fraction, side, jet));
            const RS_Vector local{jet.point.x - originX, jet.point.y - originY};
            CHECK(local.distanceTo(evaluateDeBoor(oracle, fraction)) < 0.002);
        }
    }
}
