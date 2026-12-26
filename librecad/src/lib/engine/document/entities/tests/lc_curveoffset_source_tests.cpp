/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Offset source capture: snapshots, eligibility, provenance and polyline topology.

#include "lc_curveoffset_fixture.h"
#include "lc_curveoffsetadapters.h"
#include <catch2/generators/catch_generators.hpp>

TEST_CASE("Polyline lookup preserves one-sided jets at joins and the seam", "[curve-offset][polyline]") {
    RS_Polyline path;
    path.addVertex({0, 0});
    path.addVertex({3, 0});
    path.addVertex({3, 4});
    path.setClosed(true);
    path.endPolyline();
    const auto source = LC_CurveOffsetInternal::makeSource(path);
    REQUIRE(source);
    REQUIRE(source->breaks() == std::vector<double>{0, 3, 7, 12});
    using Side = LC_CurveEvaluationSide;
    LC_CurveJet jet;
    REQUIRE(source->jet(3, Side::Left, jet));
    CHECK(jet.first == RS_Vector{1, 0});
    for (auto side : {Side::Right, Side::Interior}) {
        REQUIRE(source->jet(3, side, jet));
        CHECK(jet.first == RS_Vector{0, 1});
        REQUIRE(source->jet(12, side, jet));
        CHECK(jet.first == RS_Vector{1, 0});
    }
    REQUIRE(source->jet(12, Side::Left, jet));
    CHECK(jet.first.distanceTo({-.6, -.8}) < 1e-14);
}

TEST_CASE("Polyline parameters cannot lose a child or an interior arc break", "[curve-offset][polyline]") {
    RS_Polyline path;
    path.addVertex({-0x1p54, 0});
    SECTION("unit line") {
        path.addVertex({0, 0});
        path.addVertex({0, 1});
    }
    SECTION("endpoints one representable step apart") {
        path.addVertex({0, 0});
        path.addVertex({0, 4});
    }
    SECTION("major arc whose end advances but first subdivision rounds away") {
        path.addVertex({0, 0}, std::tan(3 * M_PI / 8));
        path.addVertex({-1, 1});
    }
    REQUIRE(path.count() == 2);
    REQUIRE(LC_CurveOffsetInternal::makeSource(*path.lastEntity()));
    CHECK_FALSE(LC_CurveOffsetInternal::makeSource(path));
}

TEST_CASE("A convex inset collapses consistently across drawing frames and subdivisions",
          "[curve-offset][trim][polyline][exact]") {
    const auto origin = GENERATE(RS_Vector{0, 0}, RS_Vector{1e9, 1e9});
    const double angle = GENERATE(0.0, .37, 1.1066);
    CAPTURE(origin, angle);
    RS_Polyline ring;
    const auto add = [&](RS_Vector p, double bulge = 0) { ring.addVertex(origin + p.rotated(angle), bulge); };
    SECTION("rectangle with a collinear subdivision") {
        add({0, 0});
        add({5, 0});
        add({10, 0});
        add({10, 4});
        add({0, 4});
    }
    SECTION("two semicircles") {
        add({0, 0}, 1);
        add({4, 0}, 1);
    }
    ring.setClosed(true);
    ring.endPolyline();
    for (double d : {1.99, 2.0, 2.01}) {
        CAPTURE(d);
        const auto geometry = LC_CurveOffset::buildDirectBranches(
            ring, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, d),
            LC_CurveOffset::makeOffsetOptions(ring, d), LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
        CHECK(geometry.branches.size() == (d < 2 ? 1u : 0u));
    }
}

TEST_CASE("A tiny edge or a loose fit must not erase a long inset", "[curve-offset][trim][polyline][exact]") {
    RS_Polyline ring;
    const double d = GENERATE(1.0, 1.9999999);
    ring.addVertex({0, 0});
    if (d == 1.0) ring.addVertex({5e-11, 0});
    ring.addVertex({10, 0});
    ring.addVertex({10, 4});
    ring.addVertex({0, 4});
    ring.setClosed(true);
    ring.endPolyline();
    REQUIRE(ring.count() == (d == 1.0 ? 5 : 4));
    if (d > 1.0 && GENERATE(false, true)) ring.move({1e9, 1e9});
    const auto source = LC_CurveOffsetInternal::makeSource(ring);
    REQUIRE(source);
    LC_CurveJet jet;
    REQUIRE(source->jet(0, LC_CurveEvaluationSide::Right, jet));
    CHECK(jet.first.x == Approx(1.0));
    CHECK_FALSE(source->shrinksAway(d, 1e-13));
    const auto geometry = LC_CurveOffset::buildDirectBranches(
        ring, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, d),
        LC_CurveOffset::makeOffsetOptions(ring, d), LC_CurveOffset::makeDirectSourceBudget());
    CHECK_FALSE((geometry.status == LC_CurveOffsetStatus::Ok && geometry.branches.empty()));
}

TEST_CASE("Polyline picks use all nearest occurrences", "[curve-offset][polyline][side]") {
    RS_Polyline path;
    SECTION("two equally near valleys of a zigzag") {
        for (int i = 0; i <= 6; ++i) path.addVertex({double(i), i % 2 ? 2.0 : 0.0});
        const auto pick = LC_CurveOffset::resolveSide(path, {3, -.5}, LC_CurveOffset::makeDirectOptions(path, .1));
        REQUIRE(pick.status == LC_CurveOffsetStatus::Ok);
        CHECK(pick.side == LC_CurveOffsetSide::Right);
        CHECK(pick.distance == Approx(std::sqrt(1.25)));
        REQUIRE(pick.occurrences.size() == 2);
        CHECK(pick.occurrences[0] == Approx(2 * std::sqrt(5.0)));
        CHECK(pick.occurrences[1] == Approx(4 * std::sqrt(5.0)));
    }
    SECTION("radial projection inside a semicircle span") {
        path.addVertex({-2, 0});
        path.addVertex({0, 0}, 1.0);
        path.addVertex({2, 0});
        const auto pick = LC_CurveOffset::resolveSide(path, {1, -2}, LC_CurveOffset::makeDirectOptions(path, .1));
        REQUIRE(pick.status == LC_CurveOffsetStatus::Ok);
        CHECK(pick.side == LC_CurveOffsetSide::Right);
        CHECK(pick.distance == Approx(1.0));
        REQUIRE(pick.occurrences.size() == 1);
        CHECK(pick.occurrences.front() == Approx(2 + M_PI_2));
    }
}

TEST_CASE("Offset source snapshots own every supported source type") {
    RS_EllipseData ellipseData;
    ellipseData.center = {1.0, 2.0};
    ellipseData.majorP = {4.0, 0.0};
    ellipseData.ratio = .5;
    RS_Ellipse ellipse{nullptr, ellipseData};

    RS_SplineData splineData{2, false};
    splineData.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    splineData.knotslist = {0, 0, 0, 1, 1, 1};
    splineData.weights = {1, .7, 1};
    RS_Spline spline{nullptr, splineData};

    LC_SplinePointsData pointsData{false, false};
    pointsData.useControlPoints = true;
    pointsData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePoints points{nullptr, pointsData};

    LC_Parabola parabola{nullptr, LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}};
    LC_Hyperbola hyperbola{nullptr, LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}};
    LC_Hyperbola unbounded{nullptr, LC_HyperbolaData{{0, 0}, {2, 0}, .5}};
    RS_Line line{nullptr, RS_LineData{{0, 0}, {1, 0}}};
    RS_Arc arc{nullptr, RS_ArcData{{2, 3}, 4.0, .25, 1.5, true}};
    RS_Circle circle{nullptr, RS_CircleData{{-2, 3}, 5.0}};
    RS_Polyline polyline;
    polyline.addVertex({0, 0}, 1.0); polyline.addVertex({2, 0}); polyline.addVertex({2, 2});

    const std::array<const RS_Entity*, 9> entities{&ellipse, &spline, &points, &parabola, &hyperbola,
                                                    &line, &arc, &circle, &polyline};
    const std::array<LC_OffsetSourceGeometry::Kind, 9> kinds{
        LC_OffsetSourceGeometry::Kind::Ellipse,
        LC_OffsetSourceGeometry::Kind::Spline,
        LC_OffsetSourceGeometry::Kind::SplinePoints,
        LC_OffsetSourceGeometry::Kind::Parabola,
        LC_OffsetSourceGeometry::Kind::BoundedHyperbola,
        LC_OffsetSourceGeometry::Kind::Line,
        LC_OffsetSourceGeometry::Kind::Arc,
        LC_OffsetSourceGeometry::Kind::Circle,
        LC_OffsetSourceGeometry::Kind::Polyline};
    for (std::size_t i = 0; i < entities.size(); ++i) {
        auto snapshot = LC_OffsetSourceGeometry::capture(*entities[i]);
        REQUIRE(snapshot);
        CHECK(snapshot->kind() == kinds[i]);
        CHECK(snapshot->isWellFormed());
        auto restored = snapshot->makeEntity();
        REQUIRE(restored);
        CHECK(restored->rtti() == entities[i]->rtti());
        auto recaptured = LC_OffsetSourceGeometry::capture(*restored);
        REQUIRE(recaptured);
        CHECK(recaptured->kind() == kinds[i]);
        switch (kinds[i]) {
        case LC_OffsetSourceGeometry::Kind::Ellipse: {
            const auto* value = dynamic_cast<const RS_Ellipse*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().center == ellipseData.center);
            CHECK(value->getData().majorP == ellipseData.majorP);
            CHECK(value->getData().ratio == ellipseData.ratio);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Spline: {
            const auto* value = dynamic_cast<const RS_Spline*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().controlPoints == splineData.controlPoints);
            CHECK(value->getData().knotslist == splineData.knotslist);
            CHECK(value->getData().weights == splineData.weights);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::SplinePoints: {
            const auto* value = dynamic_cast<const LC_SplinePoints*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().controlPoints == pointsData.controlPoints);
            CHECK(value->getData().useControlPoints == pointsData.useControlPoints);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Parabola: {
            const auto* value = dynamic_cast<const LC_Parabola*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().m_controlPoints[0] == parabola.getData().m_controlPoints[0]);
            CHECK(value->getData().m_controlPoints[1] == parabola.getData().m_controlPoints[1]);
            CHECK(value->getData().m_controlPoints[2] == parabola.getData().m_controlPoints[2]);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::BoundedHyperbola: {
            const auto* value = dynamic_cast<const LC_Hyperbola*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().center == hyperbola.getData().center);
            CHECK(value->getData().majorP == hyperbola.getData().majorP);
            CHECK(value->getData().angle1 == hyperbola.getData().angle1);
            CHECK(value->getData().angle2 == hyperbola.getData().angle2);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Line: {
            const auto* value = dynamic_cast<const RS_Line*>(restored.get());
            REQUIRE(value);
            CHECK(value->getStartpoint() == line.getStartpoint());
            CHECK(value->getEndpoint() == line.getEndpoint());
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Arc: {
            const auto* value = dynamic_cast<const RS_Arc*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().center == arc.getData().center);
            CHECK(value->getData().radius == arc.getData().radius);
            CHECK(value->getData().angle1 == arc.getData().angle1);
            CHECK(value->getData().angle2 == arc.getData().angle2);
            CHECK(value->getData().reversed == arc.getData().reversed);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Circle: {
            const auto* value = dynamic_cast<const RS_Circle*>(restored.get());
            REQUIRE(value);
            CHECK(value->getData().center == circle.getData().center);
            CHECK(value->getData().radius == circle.getData().radius);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Polyline: {
            const auto* value = dynamic_cast<const RS_Polyline*>(restored.get());
            REQUIRE(value);
            CHECK(value->isClosed() == polyline.isClosed());
            CHECK(value->getStartpoint() == polyline.getStartpoint());
            CHECK(value->getEndpoint() == polyline.getEndpoint());
            CHECK(value->size() == polyline.size());
            REQUIRE(value->size() == 2);
            CHECK(value->entityAt(0)->rtti() == RS2::EntityArc);
            CHECK(value->entityAt(1)->rtti() == RS2::EntityLine);
            break;
        }
        case LC_OffsetSourceGeometry::Kind::Invalid:
            FAIL("valid source snapshot has invalid kind");
        }
    }

    auto capturedParabola = LC_OffsetSourceGeometry::capture(parabola);
    REQUIRE(capturedParabola);
    CHECK(std::holds_alternative<LC_ParabolaData>(capturedParabola->value));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(unbounded));
    CHECK(LC_OffsetSourceGeometry::capture(line));
    RS_Line degenerateLine{nullptr, RS_LineData{{1, 1}, {1, 1}}};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(degenerateLine));
    auto nonPlanarEllipseData = ellipseData;
    nonPlanarEllipseData.center.z = 1.0;
    RS_Ellipse nonPlanarEllipse{nullptr, nonPlanarEllipseData};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(nonPlanarEllipse));
    auto degenerateEllipseData = ellipseData;
    degenerateEllipseData.majorP = {0, 0};
    RS_Ellipse degenerateEllipse{nullptr, degenerateEllipseData};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(degenerateEllipse));

    LC_OffsetPolylineData disconnected{{0, 0}, {2, 0}, false,
        {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1.1, 0}, {2, 0}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{disconnected}.isWellFormed());
    LC_OffsetPolylineData inconsistentHeader{{0, 0}, {3, 0}, false,
        {RS_LineData{{0, 0}, {2, 0}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{inconsistentHeader}.isWellFormed());
    LC_OffsetPolylineData closedChain{{0, 0}, {1, 1}, true,
        {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {1, 1}},
         RS_LineData{{1, 1}, {0, 0}}}};
    CHECK(LC_OffsetSourceGeometry{closedChain}.isWellFormed());

    auto ownedSpline = LC_OffsetSourceGeometry::capture(spline);
    REQUIRE(ownedSpline);
    spline.getData().controlPoints[0] = {99, 99};
    CHECK(std::get<RS_SplineData>(ownedSpline->value).controlPoints[0] == RS_Vector{0, 0});

    RS_SplineData malformedSplineData = splineData;
    malformedSplineData.knotslist.pop_back();
    RS_Spline malformedSpline{nullptr, malformedSplineData};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(malformedSpline));

    LC_SplinePointsData degeneratePointsData{false, false};
    degeneratePointsData.useControlPoints = true;
    degeneratePointsData.controlPoints = {{0, 0}};
    LC_SplinePoints degeneratePoints{nullptr, degeneratePointsData};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(degeneratePoints));

    LC_OffsetSourceDefinition definition{*ownedSpline, 2.0, 1e-4, false};
    CHECK(definition.isWellFormed());
    definition.signedDistance = std::numeric_limits<double>::infinity();
    CHECK_FALSE(definition.isWellFormed());
}

TEST_CASE("A zero-length spline-points source refuses offsets without mutation", "[curve-offset][direct][spline-points][degenerate]") {
    const std::vector<RS_Vector> controls{{0.0, 0.0}, {0.0, 0.0}};
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controls;
    LC_SplinePoints source{nullptr, data};
    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(snapshot->isWellFormed());

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25),
                                                            options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == LC_CurveOffsetStatus::UndefinedTangent);
    CHECK(result.branches.empty());
    CHECK(source.getData().controlPoints == controls);
    const auto after = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(after);
    CHECK(after->kind() == snapshot->kind());
    CHECK(std::get<LC_SplinePointsData>(after->value).controlPoints == controls);
}

TEST_CASE("Stationary spline-points spans are removed before offsetting moving spans",
          "[curve-offset][direct][spline-points][degenerate]") {
    const std::vector<RS_Vector> controls{{0.0, 0.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {2.0, 0.0}};
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controls;
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.getSegmentCount() == 3);
    LC_CurveJet stationaryJet;
    REQUIRE(source.tryEvaluateJet(1.5, LC_CurveEvaluationSide::Interior, stationaryJet));
    CHECK(stationaryJet.first == RS_Vector(0.0, 0.0, 0.0));

    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(snapshot->isWellFormed());

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25),
                                                            options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) + bezier[3] * (t * t * t);
    };
    size_t checkedSamples = 0;
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            if (piece.provenance.arcCentre.valid) {
                continue;
            }
            for (const int sample : {3, 9, 15, 21, 27, 33}) {
                const double fraction = sample / 37.0;
                const double parameter = piece.provenance.sourceT0 + fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                CHECK(((parameter < 1.0) || (parameter > 2.0)));
                LC_CurveJet jet;
                REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                const double speed = jet.first.magnitude();
                REQUIRE(speed > 0.0);
                const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (0.25 / speed);
                CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                ++checkedSamples;
            }
        }
    }
    CHECK(checkedSamples > 0);
    CHECK(source.getData().controlPoints == controls);
    const auto after = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(after);
    CHECK(after->kind() == snapshot->kind());
    CHECK(std::get<LC_SplinePointsData>(after->value).controlPoints == controls);
}

TEST_CASE("Multiple stationary spline-points spans are omitted from offset provenance",
          "[curve-offset][direct][spline-points][degenerate]") {
    const std::vector<RS_Vector> controls{{0.0, 0.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {2.0, 0.0},
                                         {3.0, 1.0}, {3.0, 1.0}, {3.0, 1.0}, {4.0, 0.0}};
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controls;
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.getSegmentCount() == 7);
    for (const double parameter : {1.5, 5.5}) {
        LC_CurveJet stationaryJet;
        REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, stationaryJet));
        CHECK(stationaryJet.first == RS_Vector(0.0, 0.0, 0.0));
    }

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());

    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) +
               bezier[3] * (t * t * t);
    };
    size_t checkedSamples = 0;
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            if (piece.provenance.arcCentre.valid) {
                continue;
            }
            for (const int sample : {3, 9, 15, 21, 27, 33}) {
                const double fraction = sample / 37.0;
                const double parameter = piece.provenance.sourceT0 + fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                CHECK(((parameter < 1.0) || (parameter > 2.0 && parameter < 5.0) || (parameter > 6.0)));
                LC_CurveJet jet;
                REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                const double speed = jet.first.magnitude();
                REQUIRE(speed > 0.0);
                const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (0.25 / speed);
                CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                ++checkedSamples;
            }
        }
    }
    CHECK(checkedSamples > 0);
    CHECK(source.getData().controlPoints == controls);
}

TEST_CASE("Stationary spline-points plateaus and separated spans are omitted",
          "[curve-offset][direct][spline-points][degenerate]") {
    const std::vector<RS_Vector> controls{{0.0, 0.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0},
                                         {1.0, 1.0}, {2.0, 0.0}, {3.0, 1.0}, {3.0, 1.0}, {3.0, 1.0},
                                         {4.0, 0.0}};
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controls;
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.getSegmentCount() == 9);
    for (const double parameter : {1.5, 2.5, 3.5, 7.5}) {
        LC_CurveJet stationaryJet;
        REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, stationaryJet));
        CHECK(stationaryJet.first == RS_Vector(0.0, 0.0, 0.0));
    }

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) +
               bezier[3] * (t * t * t);
    };
    size_t checkedSamples = 0;
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            if (piece.provenance.arcCentre.valid) {
                continue;
            }
            for (const int sample : {3, 9, 15, 21, 27, 33}) {
                const double fraction = sample / 37.0;
                const double parameter = piece.provenance.sourceT0 + fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                CHECK(((parameter < 1.0) || (parameter > 4.0 && parameter < 7.0) || (parameter > 8.0)));
                LC_CurveJet jet;
                REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                const double speed = jet.first.magnitude();
                REQUIRE(speed > 0.0);
                const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (0.25 / speed);
                CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                ++checkedSamples;
            }
        }
    }
    CHECK(checkedSamples > 0);
    CHECK(source.getData().controlPoints == controls);
}

TEST_CASE("Endpoint stationary spline-points spans are omitted before offsetting",
          "[curve-offset][direct][spline-points][degenerate]") {
    const std::array<std::vector<RS_Vector>, 2> profiles{{
        {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {1.0, 1.0}, {2.0, 0.0}, {3.0, 1.0}},
        {{0.0, 0.0}, {1.0, 1.0}, {2.0, 0.0}, {3.0, 1.0}, {3.0, 1.0}, {3.0, 1.0}},
    }};
    const std::array<std::pair<double, double>, 2> stationaryIntervals{{{0.0, 1.0}, {3.0, 4.0}}};
    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) +
               bezier[3] * (t * t * t);
    };

    for (std::size_t i = 0; i < profiles.size(); ++i) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = profiles[i];
        LC_SplinePoints source{nullptr, data};
        REQUIRE(source.getSegmentCount() == 4);
        LC_CurveJet stationaryJet;
        const auto [stationaryStart, stationaryEnd] = stationaryIntervals[i];
        REQUIRE(source.tryEvaluateJet((stationaryStart + stationaryEnd) / 2.0, LC_CurveEvaluationSide::Interior, stationaryJet));
        CHECK(stationaryJet.first == RS_Vector(0.0, 0.0, 0.0));

        const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
            LC_CurveOffset::makeDirectSourceBudget());
        INFO("profile " << i);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE_FALSE(result.branches.empty());
        size_t checkedSamples = 0;
        for (const LC_OffsetBranch& branch : result.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                if (piece.provenance.arcCentre.valid) {
                    continue;
                }
                for (const int sample : {3, 9, 15, 21, 27, 33}) {
                    const double fraction = sample / 37.0;
                    const double parameter = piece.provenance.sourceT0 + fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                    CHECK(((parameter < stationaryStart) || (parameter > stationaryEnd)));
                    LC_CurveJet jet;
                    REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                    const double speed = jet.first.magnitude();
                    REQUIRE(speed > 0.0);
                    const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (0.25 / speed);
                    CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                    ++checkedSamples;
                }
            }
        }
        CHECK(checkedSamples > 0);
        CHECK(source.getData().controlPoints == profiles[i]);
    }
}

TEST_CASE("Stationary spline-points profiles preserve exact normals on both offset sides",
          "[curve-offset][direct][spline-points][oracle]") {
    struct Profile {
        std::vector<RS_Vector> controls;
        std::vector<std::pair<double, double>> stationary;
    };
    const std::array<Profile, 5> profiles{{
        {{{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}}, {{1.0, 2.0}}},
        {{{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}}, {{1.0, 2.0}, {5.0, 6.0}}},
        {{{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}},
         {{1.0, 4.0}, {7.0, 8.0}}},
        {{{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}}, {{0.0, 1.0}}},
        {{{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}}, {{3.0, 4.0}}},
    }};
    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) +
               bezier[3] * (t * t * t);
    };

    for (std::size_t i = 0; i < profiles.size(); ++i) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = profiles[i].controls;
        LC_SplinePoints source{nullptr, data};
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(i, side);
            const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, 0.25), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            const double signedDistance = side == LC_CurveOffsetSide::Left ? 0.25 : -0.25;
            size_t checkedSamples = 0;
            for (const LC_OffsetBranch& branch : result.branches) {
                for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                    if (piece.provenance.arcCentre.valid) {
                        continue;
                    }
                    for (const int sample : {3, 9, 15, 21, 27, 33}) {
                        const double fraction = sample / 37.0;
                        const double parameter = piece.provenance.sourceT0 +
                                                 fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                        for (const auto& interval : profiles[i].stationary) {
                            CHECK(((parameter < interval.first) || (parameter > interval.second)));
                        }
                        LC_CurveJet jet;
                        REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                        const double speed = jet.first.magnitude();
                        REQUIRE(speed > 0.0);
                        const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (signedDistance / speed);
                        CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                        ++checkedSamples;
                    }
                }
            }
            CHECK(checkedSamples > 0);
        }
        CHECK(source.getData().controlPoints == profiles[i].controls);
    }
}

TEST_CASE("Closed spline-points stationary spans preserve seam-aware offset normals",
          "[curve-offset][direct][spline-points][closed][oracle]") {
    struct Profile {
        std::vector<RS_Vector> controls;
        double stationaryStart;
        double stationaryEnd;
    };
    const std::array<Profile, 2> profiles{{
        {{{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {-1, -1}}, 2.0, 3.0},
        {{{0, 0}, {0, 0}, {10, 0}, {13, 8}, {4, 13}, {0, 0}}, 0.0, 1.0},
    }};
    const auto cubicAt = [](const std::array<RS_Vector, 4>& bezier, const double t) {
        const double u = 1.0 - t;
        return bezier[0] * (u * u * u) + bezier[1] * (3.0 * u * u * t) + bezier[2] * (3.0 * u * t * t) +
               bezier[3] * (t * t * t);
    };

    for (std::size_t i = 0; i < profiles.size(); ++i) {
        LC_SplinePointsData data{true, false};
        data.useControlPoints = true;
        data.controlPoints = profiles[i].controls;
        LC_SplinePoints source{nullptr, data};
        REQUIRE(source.isClosed());
        REQUIRE(source.getSegmentCount() == profiles[i].controls.size());
        LC_CurveJet stationaryJet;
        const double stationaryParameter = (profiles[i].stationaryStart + profiles[i].stationaryEnd) / 2.0;
        REQUIRE(source.tryEvaluateJet(stationaryParameter, LC_CurveEvaluationSide::Interior, stationaryJet));
        CHECK(stationaryJet.first == RS_Vector(0.0, 0.0, 0.0));
        const double domainEnd = static_cast<double>(source.getSegmentCount());

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(i, side);
            const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, 0.25), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            const double signedDistance = side == LC_CurveOffsetSide::Left ? 0.25 : -0.25;
            size_t checkedSamples = 0;
            for (const LC_OffsetBranch& branch : result.branches) {
                for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                    if (piece.provenance.arcCentre.valid) {
                        continue;
                    }
                    for (const int sample : {3, 9, 15, 21, 27, 33}) {
                        const double fraction = sample / 37.0;
                        const double rawParameter = piece.provenance.sourceT0 +
                                                    fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                        double parameter = std::fmod(rawParameter, domainEnd);
                        if (parameter < 0.0)
                            parameter += domainEnd;
                        CHECK(((parameter < profiles[i].stationaryStart) ||
                               (parameter > profiles[i].stationaryEnd)));
                        LC_CurveJet jet;
                        REQUIRE(source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet));
                        const double speed = jet.first.magnitude();
                        REQUIRE(speed > 0.0);
                        const RS_Vector exact = jet.point + RS_Vector{-jet.first.y, jet.first.x} * (signedDistance / speed);
                        CHECK(cubicAt(piece.bezier, fraction).distanceTo(exact) <= options.tolerance.requestedGeometry);
                        ++checkedSamples;
                    }
                }
            }
            CHECK(checkedSamples > 0);
        }
        CHECK(source.getData().controlPoints == profiles[i].controls);
    }
}

TEST_CASE("Large translated parabola remains an eligible typed source", "[lc-offsetcurve][source][parabola][precision]") {
    const double base = 1e308;
    const double step = std::nextafter(base, std::numeric_limits<double>::infinity()) - base;
    const LC_Parabola parabola{
        nullptr, LC_ParabolaData{{RS_Vector{base, base}, RS_Vector{base + 2.0 * step, base + step}, RS_Vector{base + 4.0 * step, base}}}};

    REQUIRE(parabola.getData().isValid());
    CHECK(std::isfinite(parabola.getData().m_vertex.x));
    CHECK(std::isfinite(parabola.getData().m_focus.x));
    const auto& splinePoints = static_cast<const LC_SplinePoints&>(parabola).getData().splinePoints;
    REQUIRE(splinePoints.size() == 3);
    CHECK(LC_OffsetSourceDetail::finite(splinePoints[1]));
    const auto source = LC_OffsetSourceGeometry::capture(parabola);
    REQUIRE(source);
    CHECK(source->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    auto restoredEntity = source->makeEntity();
    REQUIRE(restoredEntity);
    const auto* restored = dynamic_cast<const LC_Parabola*>(restoredEntity.get());
    REQUIRE(restored);
    const auto& restoredSplinePoints =
        static_cast<const LC_SplinePoints&>(*restored).getData().splinePoints;
    REQUIRE(restoredSplinePoints.size() == 3);
    CHECK(LC_OffsetSourceDetail::finite(restoredSplinePoints[1]));
}

TEST_CASE("Offset source capture rejects lossy polyline preview projections",
          "[lc-offsetcurve][source][polyline][provenance]") {
    const auto makePolyline = [] {
        RS_Polyline polyline;
        polyline.addVertex({0.0, 0.0}, 0.0);
        polyline.addVertex({2.0, 0.0}, 0.0);
        return polyline;
    };

    auto ordinary = makePolyline();
    CHECK(LC_OffsetSourceGeometry::capture(ordinary));

    auto nativeLwpolyline = makePolyline();
    nativeLwpolyline.setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_LWPOLYLINE"),
        std::make_shared<DRW_Variant>(1040, 0.0)});
    CHECK(LC_OffsetSourceGeometry::capture(nativeLwpolyline));

    for (const char* marker : {"LibreCAD_POLYLINE_MESH",
                               "LibreCAD_POLYLINE_PFACE",
                               "LibreCAD_MLINE",
                               "LibreCAD_UNDERLAY",
                               "LibreCAD_POLYLINE_OCS",
                               "librecad_polyline_mesh"}) {
        CAPTURE(marker);
        auto projection = makePolyline();
        projection.setDrwExtData({
            std::make_shared<DRW_Variant>(1001, marker),
            std::make_shared<DRW_Variant>(1000, "unrelated payload")});
        CHECK_FALSE(LC_OffsetSourceGeometry::capture(projection));
    }

    auto unrelatedXData = makePolyline();
    unrelatedXData.setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "CUSTOM_APP"),
        std::make_shared<DRW_Variant>(1000, "LibreCAD_POLYLINE_MESH")});
    CHECK(LC_OffsetSourceGeometry::capture(unrelatedXData));

    auto malformedAppId = makePolyline();
    malformedAppId.setDrwExtData({std::make_shared<DRW_Variant>(1001, 42)});
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(malformedAppId));

    auto nullXData = makePolyline();
    nullXData.setDrwExtData({nullptr});
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(nullXData));
}

TEST_CASE("Offset source capture rejects projected arbitrary-OCS conics",
          "[lc-offsetcurve][source][provenance][ocs]") {
    RS_Ellipse projected{nullptr,
        {RS_Vector{4.0, -2.0}, RS_Vector{3.0, 1.0}, 0.4, 0.0, 0.0, false}};
    CHECK(LC_OffsetSourceGeometry::capture(projected));

    projected.setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS"),
        std::make_shared<DRW_Variant>(1070, 0),
        std::make_shared<DRW_Variant>(1010, DRW_Coord{0.3, 0.4, 0.8660254037844386})});
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(projected));

    projected.setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "CUSTOM_APP"),
        std::make_shared<DRW_Variant>(1000, "LibreCAD_CONIC_OCS")});
    CHECK(LC_OffsetSourceGeometry::capture(projected));
}

TEST_CASE("Polyline source topology validation accepts its maximum bounded segment count",
          "[lc-offsetcurve][source][polyline][bounded]") {
    constexpr std::size_t segmentCount = 65536;
    LC_OffsetPolylineData data;
    data.startpoint = {0, 0};
    data.endpoint = {static_cast<double>(segmentCount), 0};
    data.segments.reserve(segmentCount);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double start = static_cast<double>(i);
        data.segments.emplace_back(RS_LineData{{start, 0}, {start + 1.0, 0}});
    }

    CHECK(LC_OffsetSourceGeometry{std::move(data)}.isWellFormed());
}

TEST_CASE("Offset source capture rejects oversized spline payloads",
          "[lc-offsetcurve][source][bounded]") {
    const std::size_t limit = LC_OffsetSourceDetail::MaximumSourceItems;
    RS_SplineData initial{2, false};
    initial.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    initial.knotslist = {0, 0, 0, 1, 1, 1};
    RS_Spline spline{nullptr, initial};
    auto& data = spline.getData();
    SECTION("control points") { data.controlPoints.resize(limit + 1); }
    SECTION("weights") { data.weights.resize(limit + 1); }
    SECTION("fit points") { data.fitPoints.resize(limit + 1); }
    SECTION("knots") { data.knotslist.resize(2 * limit + 1); }
    SECTION("saved open knots") { data.savedOpenKnots.resize(2 * limit + 1); }
    CHECK_FALSE(LC_OffsetSourceDetail::boundedSourceSize(data));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(spline));
}

TEST_CASE("Offset source capture rejects oversized spline-point payloads",
          "[lc-offsetcurve][source][bounded]") {
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = {{0, 0}, {1, 1}};
    LC_SplinePoints points{nullptr, data};
    auto& stored = points.getData();
    SECTION("control points") { stored.controlPoints.resize(LC_OffsetSourceDetail::MaximumSourceItems + 1); }
    SECTION("fit points") { stored.splinePoints.resize(LC_OffsetSourceDetail::MaximumSourceItems + 1); }
    CHECK_FALSE(LC_OffsetSourceDetail::boundedSourceSize(stored));
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(points));
}

TEST_CASE("Offset source capture keeps bounded spline size boundaries",
          "[lc-offsetcurve][source][bounded]") {
    const std::size_t limit = LC_OffsetSourceDetail::MaximumSourceItems;
    RS_SplineData initial{1, false};
    initial.controlPoints = {{0, 0}, {1, 0}};
    initial.knotslist = {0, 0, 1, 1};
    RS_Spline spline{nullptr, initial};
    auto& data = spline.getData();
    data.controlPoints.resize(limit);
    for (std::size_t i = 0; i < limit; ++i) data.controlPoints[i] = {static_cast<double>(i), 0};
    data.knotslist.resize(limit + 2);
    data.knotslist[0] = data.knotslist[1] = 0;
    for (std::size_t i = 2; i < limit; ++i) data.knotslist[i] = static_cast<double>(i - 1);
    data.knotslist[limit] = data.knotslist[limit + 1] = static_cast<double>(limit - 1);
    data.weights.assign(limit, 1.0);
    data.fitPoints.assign(limit, RS_Vector{0, 0});
    data.savedOpenKnots.assign(2 * limit, 0.0);
    REQUIRE(LC_OffsetSourceDetail::boundedSourceSize(data));
    CHECK(LC_OffsetSourceGeometry::capture(spline));

    LC_SplinePointsData pointData{false, false};
    pointData.useControlPoints = true;
    pointData.controlPoints = {{0, 0}, {1, 1}};
    LC_SplinePoints points{nullptr, pointData};
    points.getData().controlPoints.resize(limit, RS_Vector{1, 1});
    points.getData().splinePoints.resize(limit, RS_Vector{0, 0});
    REQUIRE(LC_OffsetSourceDetail::boundedSourceSize(points.getData()));
    CHECK(LC_OffsetSourceGeometry::capture(points));
}

TEST_CASE("Offset source capture rejects an oversized polyline",
          "[lc-offsetcurve][source][bounded]") {
    RS_Polyline polyline;
    for (std::size_t i = 0; i <= LC_OffsetSourceDetail::MaximumSourceItems; ++i) {
        polyline.push_back(new RS_Line(&polyline, RS_LineData{{0, 0}, {1, 0}}));
    }
    REQUIRE(polyline.size() == LC_OffsetSourceDetail::MaximumSourceItems + 1);
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(polyline));
}

TEST_CASE("Polyline source topology validation rejects segment self-intersections",
          "[lc-offsetcurve][source][polyline][topology]") {
    const LC_OffsetPolylineData bowTie{{0, 0}, {2, 0}, false,
        {RS_LineData{{0, 0}, {2, 2}}, RS_LineData{{2, 2}, {0, 2}},
         RS_LineData{{0, 2}, {2, 0}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{bowTie}.isWellFormed());

    const LC_OffsetPolylineData arcCrossing{{1, 0}, {0, 0.5}, false,
        {RS_ArcData{{0, 0}, 1.0, 0.0, M_PI, false},
         RS_LineData{{-1, 0}, {-2, 0}}, RS_LineData{{-2, 0}, {0, 0.5}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{arcCrossing}.isWellFormed());

    const double intersectionY = std::sqrt(3.0) / 2.0;
    const LC_OffsetPolylineData arcArcCrossing{{1, 0}, {2, 0}, false,
        {RS_ArcData{{0, 0}, 1.0, 0.0, M_PI / 3.0, true},
         RS_ArcData{{1, 0}, 1.0, 2.0 * M_PI / 3.0, 0.0, false}}};
    CHECK(LC_OffsetSourceDetail::sameEndpoint(
        {0.5, intersectionY}, {1.0 + std::cos(2.0 * M_PI / 3.0),
                               std::sin(2.0 * M_PI / 3.0)}));
    CHECK_FALSE(LC_OffsetSourceGeometry{arcArcCrossing}.isWellFormed());

    const LC_OffsetPolylineData overlappingArcs{{1, 0}, {0.5, intersectionY}, false,
        {RS_ArcData{{0, 0}, 1.0, 0.0, 2.0 * M_PI / 3.0, false},
         RS_ArcData{{0, 0}, 1.0, 2.0 * M_PI / 3.0, M_PI / 3.0, false}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{overlappingArcs}.isWellFormed());

    const LC_OffsetPolylineData touchingArcs{{1, 0}, {-1, 0}, false,
        {RS_ArcData{{0, 0}, 1.0, 0.0, 2.0 * M_PI / 3.0, false},
         RS_ArcData{{0, 0}, 1.0, 2.0 * M_PI / 3.0, M_PI, false}}};
    CHECK(LC_OffsetSourceGeometry{touchingArcs}.isWellFormed());

    const double nearTangentOffset = 1.0e-10;
    const double nearTangentY = 1.0 - nearTangentOffset;
    const double nearTangentX = std::sqrt(1.0 - nearTangentY * nearTangentY);
    const double nearTangentJoin = std::atan2(nearTangentY, nearTangentX);
    const double nearTangentStart = nearTangentJoin - 1.0e-6;
    const double nearTangentEnd = nearTangentJoin + 1.0e-3;
    constexpr double lineHalfLength = 1.0e-6;
    const LC_OffsetPolylineData nearTangentCrossing{
        {nearTangentX - lineHalfLength, nearTangentY},
        {std::cos(nearTangentEnd), std::sin(nearTangentEnd)}, false,
        {RS_LineData{{nearTangentX - lineHalfLength, nearTangentY},
                     {nearTangentX + lineHalfLength, nearTangentY}},
         RS_LineData{{nearTangentX + lineHalfLength, nearTangentY},
                     {std::cos(nearTangentStart), std::sin(nearTangentStart)}},
         RS_ArcData{{0, 0}, 1.0, nearTangentStart, nearTangentEnd, false}}};
    const RS_Line nearTangentLine{nullptr,
        std::get<RS_LineData>(nearTangentCrossing.segments[0])};
    const RS_Arc nearTangentArc{nullptr,
        std::get<RS_ArcData>(nearTangentCrossing.segments[2])};
    const RS_Vector nearTangentIntersection{nearTangentX, nearTangentY};
    CHECK(nearTangentLine.isPointOnEntity(nearTangentIntersection, 1.0e-12));
    CHECK(nearTangentArc.isPointOnEntity(nearTangentIntersection, 1.0e-12));
    CHECK_FALSE(LC_OffsetSourceGeometry{nearTangentCrossing}.isWellFormed());

    constexpr double shallowCrossing = 1.0e-10;
    const LC_OffsetPolylineData nearParallelCrossing{{0, 0}, {1, -shallowCrossing}, false,
        {RS_LineData{{0, 0}, {3, 0}},
         RS_LineData{{3, 0}, {2, shallowCrossing}},
         RS_LineData{{2, shallowCrossing}, {1, -shallowCrossing}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{nearParallelCrossing}.isWellFormed());

    constexpr double highOrigin = 1.0e12;
    constexpr double rotation = 0.37;
    const double cosine = std::cos(rotation);
    const double sine = std::sin(rotation);
    const auto world = [=](const double x, const double y) {
        return RS_Vector{highOrigin + cosine * x - sine * y,
                         -2.0 * highOrigin + sine * x + cosine * y};
    };
    constexpr double shallowHeight = 1.0;
    const RS_Vector crossStart = world(0, 0);
    const RS_Vector crossTop = world(3.0e5, 0);
    const RS_Vector crossNear = world(2.0e5, shallowHeight);
    const RS_Vector crossFar = world(1.0e5, -shallowHeight);
    const LC_OffsetPolylineData highOriginNearParallelCrossing{
        crossStart, crossFar, false,
        {RS_LineData{crossStart, crossTop}, RS_LineData{crossTop, crossNear},
         RS_LineData{crossNear, crossFar}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{highOriginNearParallelCrossing}.isWellFormed());

    constexpr double extremeOrigin = 1.0e13;
    constexpr double extremeRotation = 0.9;
    const double extremeCosine = std::cos(extremeRotation);
    const double extremeSine = std::sin(extremeRotation);
    const auto extremeWorld = [=](const double x, const double y) {
        return RS_Vector{extremeOrigin + extremeCosine * x - extremeSine * y,
                         -2.0 * extremeOrigin + extremeSine * x + extremeCosine * y};
    };
    const RS_Vector extremeStart = extremeWorld(0, 0);
    const RS_Vector extremeTop = extremeWorld(3.0e5, 0);
    const RS_Vector extremeNear = extremeWorld(2.0e5, shallowHeight);
    const RS_Vector extremeFar = extremeWorld(1.0e5, -shallowHeight);
    const LC_OffsetPolylineData extremeHighOriginNearParallelCrossing{
        extremeStart, extremeFar, false,
        {RS_LineData{extremeStart, extremeTop}, RS_LineData{extremeTop, extremeNear},
         RS_LineData{extremeNear, extremeFar}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{extremeHighOriginNearParallelCrossing}.isWellFormed());

    const double nearConcentricShift = 1.0e-8;
    const double nearConcentricRadius = std::hypot(nearConcentricShift, 1.0);
    double nearConcentricJoinAngle = std::atan2(-1.0, -nearConcentricShift);
    if (nearConcentricJoinAngle < 0.0) nearConcentricJoinAngle += 2.0 * M_PI;
    const LC_OffsetPolylineData nearConcentricCrossing{{1, 0},
        {nearConcentricShift + nearConcentricRadius, 0}, false,
        {RS_ArcData{{0, 0}, 1.0, 0.0, 3.0 * M_PI / 2.0, false},
         RS_ArcData{{nearConcentricShift, 0}, nearConcentricRadius,
                    nearConcentricJoinAngle, 0.0, true}}};
    const RS_Arc nearConcentricFirstArc{nullptr,
        std::get<RS_ArcData>(nearConcentricCrossing.segments[0])};
    const RS_Arc nearConcentricSecondArc{nullptr,
        std::get<RS_ArcData>(nearConcentricCrossing.segments[1])};
    CHECK(nearConcentricFirstArc.isPointOnEntity({0, 1}, 1.0e-12));
    CHECK(nearConcentricSecondArc.isPointOnEntity({0, 1}, 1.0e-12));
    CHECK_FALSE(LC_OffsetSourceGeometry{nearConcentricCrossing}.isWellFormed());

    const LC_OffsetPolylineData simpleChain{{0, 0}, {3, 1}, false,
        {RS_LineData{{0, 0}, {1, 0}}, RS_LineData{{1, 0}, {2, 1}},
         RS_LineData{{2, 1}, {3, 1}}}};
    CHECK(LC_OffsetSourceGeometry{simpleChain}.isWellFormed());

    const LC_OffsetPolylineData overlappingLines{{0, 0}, {5, 0}, false,
        {RS_LineData{{0, 0}, {4, 0}}, RS_LineData{{4, 0}, {2, 0}},
         RS_LineData{{2, 0}, {5, 0}}}};
    CHECK_FALSE(LC_OffsetSourceGeometry{overlappingLines}.isWellFormed());
}

TEST_CASE("Offset polyline source snapshots preserve positive and negative bulge arcs",
          "[lc-offsetcurve][source][polyline]") {
    const double bulge = std::tan(M_PI / 16.0);
    RS_Polyline source;
    source.addVertex({0, 0}, bulge);
    source.addVertex({2, 0}, -bulge);
    source.addVertex({4, 0});
    source.addVertex({6, 0});

    REQUIRE(source.size() == 3);
    REQUIRE(source.entityAt(0)->rtti() == RS2::EntityArc);
    REQUIRE(source.entityAt(1)->rtti() == RS2::EntityArc);
    REQUIRE(source.entityAt(2)->rtti() == RS2::EntityLine);
    const auto* first = dynamic_cast<const RS_Arc*>(source.entityAt(0));
    const auto* second = dynamic_cast<const RS_Arc*>(source.entityAt(1));
    REQUIRE(first);
    REQUIRE(second);
    CHECK_FALSE(first->getData().reversed);
    CHECK(second->getData().reversed);

    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    REQUIRE(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& data = std::get<LC_OffsetPolylineData>(snapshot->value);
    REQUIRE(data.segments.size() == 3);
    REQUIRE(std::holds_alternative<RS_ArcData>(data.segments[0]));
    REQUIRE(std::holds_alternative<RS_ArcData>(data.segments[1]));
    const auto checkArcData = [](const RS_ArcData& actual, const RS_ArcData& expected) {
        CHECK(actual.center == expected.center);
        CHECK(actual.radius == expected.radius);
        CHECK(actual.angle1 == expected.angle1);
        CHECK(actual.angle2 == expected.angle2);
        CHECK(actual.reversed == expected.reversed);
    };
    checkArcData(std::get<RS_ArcData>(data.segments[0]), first->getData());
    checkArcData(std::get<RS_ArcData>(data.segments[1]), second->getData());

    auto restoredEntity = snapshot->makeEntity();
    const auto* restored = dynamic_cast<const RS_Polyline*>(restoredEntity.get());
    REQUIRE(restored);
    REQUIRE(restored->size() == source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        const auto* expected = dynamic_cast<const RS_Arc*>(source.entityAt(i));
        const auto* actual = dynamic_cast<const RS_Arc*>(restored->entityAt(i));
        if (expected) {
            REQUIRE(actual);
            checkArcData(actual->getData(), expected->getData());
        } else {
            CHECK(restored->entityAt(i)->rtti() == RS2::EntityLine);
        }
    }
}
