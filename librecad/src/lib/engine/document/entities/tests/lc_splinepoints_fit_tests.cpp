/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include "lc_splinebuilders.h"
#include "lc_splinemidpoint.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstring>
#include <limits>

TEST_CASE("Fit spline identity transforms preserve stored geometry and constraints",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    const auto bits = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
    const auto samePoint = [&](const RS_Vector& a, const RS_Vector& b) {
        CHECK(bits(a.x,b.x)); CHECK(bits(a.y,b.y)); CHECK(bits(a.z,b.z)); CHECK(a.valid == b.valid);
    };
    const auto check = [&](const LC_SplinePointsData& a, const LC_SplinePointsData& b) {
        REQUIRE(a.splinePoints.size() == b.splinePoints.size());
        REQUIRE(a.controlPoints.size() == b.controlPoints.size());
        for (size_t i=0;i<a.splinePoints.size();++i) samePoint(a.splinePoints[i],b.splinePoints[i]);
        for (size_t i=0;i<a.controlPoints.size();++i) samePoint(a.controlPoints[i],b.controlPoints[i]);
        CHECK(a.fitTangentsConstrained == b.fitTangentsConstrained);
        CHECK(bits(a.fitTolerance,b.fitTolerance)); samePoint(a.fitStartTangent,b.fitStartTangent); samePoint(a.fitEndTangent,b.fitEndTangent);
    };
    {
        const int mode=GENERATE(0,1,2);
        INFO("mode=" << mode);
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
        CountingSpline spline(data);
        spline.getData().controlPoints[1].x += 1e-12;
        LC_CurveJet start,end;
        REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right,start));
        REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()),LC_CurveEvaluationSide::Left,end));
        spline.getData().fitTangentsConstrained=true;
        spline.getData().fitStartTangent=start.first;
        spline.getData().fitEndTangent=end.first;
        spline.getData().fitTolerance=1e-7;
        REQUIRE(spline.fitTangentsMatchCurve());
        if (mode==1) spline.getData().useControlPoints=true;
        if (mode==2) spline.getData().cut=true;
        const auto before=spline.getData();
        SECTION("zero translation") { spline.move({-0.,0.,-0.}); }
        SECTION("zero angle with aliased pivot") { spline.rotate(spline.getData().splinePoints[1],-0.); }
        SECTION("identity vector rotation with aliased pivot") { spline.rotate(spline.getData().controlPoints[1],RS_Vector{1.,0.}); }
        SECTION("unit scale with aliased pivot") { spline.scale(spline.getData().splinePoints[1],RS_Vector{1.,1.}); }
        SECTION("zero shear") { spline.shear(-0.); }
        CHECK(spline.updates==0);
        check(spline.getData(),before);
    }
}

TEST_CASE("Identity-transform guard preserves real and invalid transform behavior",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    LC_SplinePointsData data{false,false};
    data.splinePoints={{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
    CountingSpline spline(data);
    SECTION("Nonzero translation") { spline.move({1.,0.}); }
    SECTION("Nonzero scalar rotation") { spline.rotate({0.,0.},0.1); }
    SECTION("Nonidentity vector rotation") { spline.rotate({0.,0.},RS_Vector{0.,1.}); }
    SECTION("Nonunit planar scale") { spline.scale({0.,0.},RS_Vector{2.,1.}); }
    SECTION("Nonzero shear") { spline.shear(0.1); }
    SECTION("Invalid zero displacement retains prior update behavior") { spline.move(RS_Vector(false)); }
    SECTION("Invalid pivot retains prior update behavior") { spline.rotate(RS_Vector(false),0.); }
    SECTION("Invalid stored point retains prior update behavior") {
        spline.getData().controlPoints[1].valid=false;
        spline.move({0.,0.});
    }
    SECTION("Nonfinite stored point retains prior update behavior") {
        spline.getData().controlPoints[1].x=std::numeric_limits<double>::infinity();
        spline.move({0.,0.});
    }
    SECTION("Unit XY scale with a real tangent Z change") {
        spline.getData().fitStartTangent.z=3.;
        spline.scale({0.,0.},RS_Vector{1.,1.,2.});
        CHECK(spline.getData().fitStartTangent.z==6.);
    }
    CHECK(spline.updates==1);
}

TEST_CASE("Unit XYZ scale preserves nonplanar tangent metadata",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    LC_SplinePointsData data{false,false};
    data.splinePoints={{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
    CountingSpline spline(data);
    spline.getData().fitStartTangent.z=3.;
    spline.getData().fitEndTangent.z=-2.;
    spline.scale({0.,0.},RS_Vector{1.,1.,1.});
    CHECK(spline.updates==0);
    CHECK(spline.getData().fitStartTangent.z==3.);
    CHECK(spline.getData().fitEndTangent.z==-2.);
}

TEST_CASE("Identity transforms refresh spline bounds without refitting",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    LC_SplinePointsData data{false,false};
    data.useControlPoints=true;
    data.controlPoints={{0.,0.},{1.,2.},{4.,0.}};
    LC_SplinePoints spline(nullptr,data);
    const double oldLength=spline.getLength();
    REQUIRE(spline.getMax().x < 20.);
    spline.getData().controlPoints.back()={20.,0.};
    SECTION("zero translation") { spline.move({0.,0.}); }
    SECTION("zero scalar rotation") { spline.rotate({0.,0.},0.); }
    SECTION("identity vector rotation") { spline.rotate({0.,0.},RS_Vector{1.,0.}); }
    SECTION("unit scale") { spline.scale({0.,0.},RS_Vector{1.,1.}); }
    SECTION("zero shear") { spline.shear(0.); }
    SECTION("zero reference move") { spline.moveRef({0.,0.},{0.,0.}); }
    SECTION("unmatched reference move") { spline.moveRef({100.,100.},{1.,0.}); }
    SECTION("rounded-away reference move") { spline.moveRef({20.,0.},{1e-300,0.}); }
    CHECK(spline.getData().controlPoints.back().x==20.);
    CHECK(spline.getMax().x==20.);
    CHECK(spline.getLength()>oldLength);
}

TEST_CASE("Rounded-away fit-spline transforms preserve the stored net",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    const auto sameBits = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
    const auto checkPoints = [&](const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
        REQUIRE(a.size() == b.size());
        for (size_t i = 0; i < a.size(); ++i) {
            CHECK(sameBits(a[i].x, b[i].x)); CHECK(sameBits(a[i].y, b[i].y));
            CHECK(sameBits(a[i].z, b[i].z)); CHECK(a[i].valid == b[i].valid);
        }
    };
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    spline.getData().controlPoints[1].x += 1e-12;
    const auto before = spline.getData();
    SECTION("Nonzero translation rounds away") { spline.move({1e-300, 1e-300, 0.}); }
    SECTION("Nonzero rotation rounds away") { spline.rotate({0.,0.,0.}, RS_Vector{1.,1e-300,0.}); }
    SECTION("Nonzero shear rounds away") { spline.shear(1e-300); }
    CHECK(spline.updates == 0);
    checkPoints(spline.getData().splinePoints, before.splinePoints);
    checkPoints(spline.getData().controlPoints, before.controlPoints);
    CHECK(spline.getData().fitTangentsConstrained == before.fitTangentsConstrained);
}

TEST_CASE("Nonidentity scale fixing a fit-spline line does not refit it",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{1.,2.},{1.,3.},{1.,4.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    for (auto& point : spline.getData().controlPoints) point.x = 1.;
    spline.getData().controlPoints[1].y += 1e-12;
    LC_CurveJet start, end;
    REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
    REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()), LC_CurveEvaluationSide::Left, end));
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = start.first;
    spline.getData().fitEndTangent = end.first;
    REQUIRE(spline.fitTangentsMatchCurve());
    const auto before = spline.getData();
    spline.scale({1.,0.,0.}, {2.,1.,1.});
    CHECK(spline.updates == 0);
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.x, &before.fitStartTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.y, &before.fitStartTangent.y, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.x, &before.fitEndTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.y, &before.fitEndTangent.y, sizeof(double)) == 0);
    REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
    for (size_t i = 0; i < before.controlPoints.size(); ++i) {
        CHECK(std::memcmp(&spline.getData().controlPoints[i].x, &before.controlPoints[i].x, sizeof(double)) == 0);
        CHECK(std::memcmp(&spline.getData().controlPoints[i].y, &before.controlPoints[i].y, sizeof(double)) == 0);
    }
}

TEST_CASE("Rounded-transform guard retains real tangent edits and empty-net fallback",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    SECTION("A changed tangent is not treated as a no-op") {
        CountingSpline spline(data);
        spline.getData().fitStartTangent = {0.,1.,0.};
        spline.rotate({0.,0.,0.}, RS_Vector{1.,1e-300,0.});
        CHECK(spline.updates == 1);
        CHECK(spline.getData().fitStartTangent.x == -1e-300);
    }
    SECTION("Empty control mode still takes the fit fallback") {
        data.useControlPoints = true;
        CountingSpline spline(data);
        REQUIRE(spline.getData().controlPoints.empty());
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
        CHECK_FALSE(spline.getData().controlPoints.empty());
    }
}

TEST_CASE("Rounded-away shear retains matching fit tangent metadata",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    spline.getData().controlPoints[1].x += 1e-12;
    LC_CurveJet start, end;
    REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
    REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()), LC_CurveEvaluationSide::Left, end));
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = start.first;
    spline.getData().fitEndTangent = end.first;
    REQUIRE(spline.fitTangentsMatchCurve());
    const auto before = spline.getData();
    spline.shear(1e-300);
    CHECK(spline.updates == 0);
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.x, &before.fitStartTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.y, &before.fitStartTangent.y, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.x, &before.fitEndTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.y, &before.fitEndTangent.y, sizeof(double)) == 0);
}

TEST_CASE("Rounded-transform guard handles control-only and incomplete modes",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    const std::vector<RS_Vector> controls{{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    for (const bool closed : {false, true}) {
        for (const bool cut : {false, true}) {
            for (size_t count = 1; count <= controls.size(); ++count) {
                INFO("closed=" << closed << " cut=" << cut << " count=" << count);
                LC_SplinePointsData data{closed, cut};
                data.useControlPoints = true;
                data.controlPoints.assign(controls.begin(), controls.begin() + count);
                CountingSpline spline(data);
                spline.move({1e-300, 1e-300, 0.});
                CHECK(spline.updates == 0);
                REQUIRE(spline.getData().controlPoints.size() == count);
                for (size_t i = 0; i < count; ++i) {
                    CHECK(spline.getData().controlPoints[i].x == controls[i].x);
                    CHECK(spline.getData().controlPoints[i].y == controls[i].y);
                }
            }
        }
    }
    SECTION("Incomplete fit mode retains the old update path") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        CountingSpline spline(data);
        spline.getData().useControlPoints = false;
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
    }
    SECTION("Invalid geometry retains the old update path") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        CountingSpline spline(data);
        spline.getData().controlPoints[1].valid = false;
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
    }
    SECTION("A changed signed-zero point is not a no-op") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = {{-0., 1.}, {2., 3.}, {4., 2.}};
        CountingSpline spline(data);
        spline.move({1e-300, 0., 0.});
        CHECK(spline.updates == 1);
        CHECK(spline.getData().controlPoints.front().x == 1e-300);
    }
}

TEST_CASE("Rounded-transform guard keeps incomplete duplicate fits on the update path",
          "[spline][LC_SplinePoints][rounded-transform-audit][duplicate-fits]") {
    struct Example { const char* name; bool closed; std::vector<RS_Vector> fits; };
    const RS_Vector a{1., 1., 0.}, az{1., 1., -0.}, b{2., 3., 0.}, c{4., 2., 0.};
    const std::vector<Example> incomplete{
        {"open consecutive duplicates", false, {a, az, a, az}},
        {"closed two points", true, {a, b}},
        {"closed duplicate runs", true, {a, az, b, b}},
        {"closed repeated endpoint", true, {a, b, az}},
        {"closed duplicate runs and endpoint", true, {a, az, b, b, a, az}},
        {"closed alternating two positions", true, {a, b, az, b}}
    };
    const std::vector<RS_Vector> controls{{1.,1.,0.}, {2.,3.,0.}, {4.,2.,0.}, {5.,1.,0.}};
    const auto sameBits = [](double x, double y) { return std::memcmp(&x, &y, sizeof(double)) == 0; };
    for (const auto& example : incomplete) {
        INFO(example.name);
        LC_SplinePointsData data{example.closed, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        data.splinePoints = example.fits;
        CountingSpline actual(data);
        LC_SplinePoints expected(nullptr, data);
        actual.getData().useControlPoints = false;
        expected.getData().useControlPoints = false;
        expected.update();
        actual.move({1e-300, 1e-300, -0.});
        CHECK(actual.updates == 1);
        const auto& aControls = actual.getData().controlPoints;
        const auto& eControls = expected.getData().controlPoints;
        CHECK(aControls.size() == eControls.size());
        for (size_t i = 0; i < std::min(aControls.size(), eControls.size()); ++i) {
            CHECK(sameBits(aControls[i].x, eControls[i].x));
            CHECK(sameBits(aControls[i].y, eControls[i].y));
            CHECK(sameBits(aControls[i].z, eControls[i].z));
            CHECK(aControls[i].valid == eControls[i].valid);
        }
    }
    const std::vector<Example> complete{
        {"open two positions with duplicates", false, {a, az, b, b}},
        {"closed three positions and repeated endpoint", true, {a, az, b, b, c, c, az}}
    };
    for (const auto& example : complete) {
        INFO(example.name);
        LC_SplinePointsData data{example.closed, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        data.splinePoints = example.fits;
        CountingSpline actual(data);
        actual.getData().useControlPoints = false;
        const auto before = actual.getData().controlPoints;
        actual.move({1e-300, 1e-300, -0.});
        CHECK(actual.updates == 0);
        REQUIRE(actual.getData().controlPoints.size() == before.size());
        for (size_t i = 0; i < before.size(); ++i) {
            CHECK(sameBits(actual.getData().controlPoints[i].x, before[i].x));
            CHECK(sameBits(actual.getData().controlPoints[i].y, before[i].y));
            CHECK(sameBits(actual.getData().controlPoints[i].z, before[i].z));
        }
    }
}

TEST_CASE("LC_SplinePoints mirror preserves an exact no-op fit and refreshes derived state",
          "[spline][LC_SplinePoints][mirror]") {
    const auto sameBits = [](double a, double b) {
        return std::memcmp(&a, &b, sizeof(double)) == 0;
    };
    const auto samePoint = [&](const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameBits(a.x, b.x) && sameBits(a.y, b.y) &&
               sameBits(a.z, b.z);
    };
    const auto horizontalFit = [] {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1., 0.};
        data.fitEndTangent = {1., 0.};
        return data;
    };

    SECTION("fixed axis preserves fit/control/tangent bits and refreshes bounds/length") {
        CountingSpline spline(horizontalFit());
        REQUIRE(spline.getData().controlPoints.size() >= 3);
        for (size_t i = 0; i < spline.getData().controlPoints.size(); ++i) {
            spline.getData().controlPoints[i] = {static_cast<double>(i + 1), 0.};
        }
        spline.getData().controlPoints[1].x += 0.125;
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().splinePoints.size() == before.splinePoints.size());
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.splinePoints.size(); ++i) {
            CHECK(samePoint(spline.getData().splinePoints[i], before.splinePoints[i]));
        }
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
        CHECK(samePoint(spline.getData().fitStartTangent, before.fitStartTangent));
        CHECK(samePoint(spline.getData().fitEndTangent, before.fitEndTangent));
    }

    SECTION("no-op refreshes bounds and length for cut control geometry") {
        LC_SplinePointsData data{false, true};
        data.useControlPoints = true;
        data.controlPoints = {{0., 0.}, {1., 0.}, {4., 0.}};
        CountingSpline spline(std::move(data));
        const double staleMaximum = spline.getMax().x;
        const double staleLength = spline.getLength();
        spline.getData().controlPoints.back().x = 100.;

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        CHECK(spline.getMax().x > staleMaximum);
        CHECK(spline.getMax().x >= 100.);
        CHECK(spline.getLength() > staleLength);
    }

    SECTION("closed fixed-axis fit also preserves its wrapped stored net") {
        LC_SplinePointsData data{true, false};
        data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
        CountingSpline spline(std::move(data));
        REQUIRE_FALSE(spline.getData().controlPoints.empty());
        for (size_t i = 0; i < spline.getData().controlPoints.size(); ++i) {
            spline.getData().controlPoints[i] = {static_cast<double>(i + 1), 0.};
        }
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
    }

    SECTION("nonzero mirror rounded away at every stored point is a no-op") {
        const RS_Vector axis{4.727776836727315, 9.234225161033518};
        const RS_Vector point{14.607403864929505, 28.53096941019812};
        RS_Vector reflected = point;
        reflected.mirror({0., 0.}, axis);
        REQUIRE(samePoint(reflected, point));
        REQUIRE(point.x * axis.y != point.y * axis.x);

        LC_SplinePointsData data{false, false};
        data.splinePoints = {point, point * 2., point * 4., point * 8.};
        data.fitStartTangent = point;
        data.fitEndTangent = point * 2.;
        CountingSpline spline(std::move(data));
        spline.getData().controlPoints = {point * 2., point * 4., point * 8., point * 16.};
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, axis);

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().splinePoints.size() == before.splinePoints.size());
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.splinePoints.size(); ++i) {
            CHECK(samePoint(spline.getData().splinePoints[i], before.splinePoints[i]));
        }
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
        CHECK(samePoint(spline.getData().fitStartTangent, before.fitStartTangent));
        CHECK(samePoint(spline.getData().fitEndTangent, before.fitEndTangent));
    }

    SECTION("real and degenerate mirrors keep the existing update path") {
        CountingSpline changed(horizontalFit());
        changed.getData().splinePoints[1].y = 2.;
        changed.mirror({0., 0.}, {1., 0.});
        CHECK(changed.updates == 1);
        CHECK(changed.getData().splinePoints[1].y == -2.);

        CountingSpline degenerate(horizontalFit());
        degenerate.mirror({0., 0.}, {0., 0.});
        CHECK(degenerate.updates == 1);
    }

    SECTION("invalid, incomplete and signed-zero cases keep the existing update path") {
        CountingSpline invalid(horizontalFit());
        invalid.getData().controlPoints[1].valid = false;
        invalid.mirror({0., 0.}, {1., 0.});
        CHECK(invalid.updates == 1);

        LC_SplinePointsData incompleteData = horizontalFit();
        incompleteData.splinePoints = {{1., 0.}, {1., 0.}};
        CountingSpline incomplete(std::move(incompleteData));
        incomplete.mirror({0., 0.}, {1., 0.});
        CHECK(incomplete.updates == 1);

        CountingSpline signedZero(horizontalFit());
        signedZero.getData().controlPoints[1].y = -0.;
        signedZero.mirror({0., 0.}, {1., 0.});
        CHECK(signedZero.updates == 1);

        CountingSpline nonfiniteAxis(horizontalFit());
        nonfiniteAxis.mirror({0., 0.},
            {std::numeric_limits<double>::infinity(), 0.});
        CHECK(nonfiniteAxis.updates == 1);
    }
}

TEST_CASE("LC_SplinePoints mirror preserves ambient rounding mode and raised flags",
          "[spline][LC_SplinePoints][mirror][fenv]") {
    std::fenv_t originalEnvironment;
    REQUIRE(std::fegetenv(&originalEnvironment) == 0);
    struct RestoreEnvironment {
        std::fenv_t environment;
        ~RestoreEnvironment() { std::fesetenv(&environment); }
    } restore{originalEnvironment};

    const int originalRounding = std::fegetround();
    REQUIRE(originalRounding != -1);
    REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
    REQUIRE(std::feraiseexcept(FE_DIVBYZERO) == 0);
    const int beforeFlags = std::fetestexcept(FE_ALL_EXCEPT);
    REQUIRE((beforeFlags & FE_DIVBYZERO) != 0);

    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
    LC_SplinePoints spline(nullptr, data);
    spline.mirror({0., 0.}, {1., 0.});

    const int afterFlags = std::fetestexcept(FE_ALL_EXCEPT);
    CHECK((afterFlags & beforeFlags) == beforeFlags);
    CHECK(std::fegetround() == originalRounding);
}

TEST_CASE("LC_SplinePoints certifies XYZ distance at fit tolerance boundaries",
          "[spline][LC_SplinePoints][fit-tangents][certificate]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0.5, 0}, {1, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0, 0}, {1, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = fit.fitEndTangent = {1, 0};
    const auto tiny = std::numeric_limits<double>::denorm_min();
    const auto tolerance = fit.fitTolerance;
    SECTION("an endpoint at tolerance is accepted but extra Z is outside") {
        fit.splinePoints.front() = {0, tolerance, 0};
        CHECK(spline.fitTangentsMatchCurve());
        fit.splinePoints.front().z = tiny;
        const auto before = fit.splinePoints;
        CHECK_FALSE(spline.fitTangentsMatchCurve());
        CHECK(fit.splinePoints == before);
    }
    SECTION("an interior point is certified on the represented segment") {
        fit.splinePoints[1] = {0.5, tolerance, 0};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        fit.splinePoints[1].z = tiny;
        const auto before = fit.splinePoints;
        CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        CHECK(fit.splinePoints == before);
        CHECK_FALSE(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK(exhausted);
    }
}

TEST_CASE("LC_SplinePoints certifies fit samples across multiple quadratic segments",
          "[spline][LC_SplinePoints][fit-tangents][certificate][multi-segment]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0.75, 0.875}, {2.25, -0.25}, {3, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1, 2};
    fit.fitEndTangent = {1, 1};
    // Quadratic midpoint values are computed independently from Bernstein
    // coefficients; they lie on the two represented segments.
    fit.splinePoints[1] = {0.875, 1.125};
    fit.splinePoints[2] = {2.125, -0.375};
    REQUIRE(spline.getSegmentCount() == 2);
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(4, exhausted));
    CHECK_FALSE(exhausted);
    fit.splinePoints[1].y += 0.1;
    CHECK_FALSE(spline.fitTangentsMatchCurve(4, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("LC_SplinePoints fit certification handles high origins and global work limits",
          "[spline][LC_SplinePoints][fit-tangents][certificate][budget]") {
    SECTION("large origin keeps an independently known quadratic sample") {
        constexpr double origin = 1e16;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{origin, origin}, {origin + 8192, origin + 8192},
                             {origin + 16384, origin}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints = {{origin, origin}, {origin + 8192, origin + 16384},
                             {origin + 16384, origin}};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = {1, 2};
        fit.fitEndTangent = {1, -2};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        fit.splinePoints[1].y += 1024;
        CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
    }
    SECTION("endpoint-only input is capped before control-net scanning") {
        constexpr std::size_t limit = std::size_t{1} << 20;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints.assign(limit, {0, 0});
        fit.controlPoints[1] = {1, 0};
        fit.controlPoints[limit - 2] = {static_cast<double>(limit - 2), 0};
        fit.controlPoints[limit - 1] = {static_cast<double>(limit - 1), 0};
        fit.splinePoints.back() = fit.controlPoints.back();
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK_FALSE(exhausted);
        fit.controlPoints.emplace_back(static_cast<double>(limit), 0);
        fit.splinePoints.back() = fit.controlPoints.back();
        const auto* originalStorage = fit.controlPoints.data();
        CHECK_FALSE(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK(exhausted);
        CHECK(fit.controlPoints.size() == limit + 1);
        CHECK(fit.controlPoints.data() == originalStorage);
        CHECK((fit.controlPoints.front() == RS_Vector{0, 0}));
        CHECK((fit.controlPoints.back() == RS_Vector{static_cast<double>(limit), 0}));
    }
    SECTION("fit-vector length is capped even when the point-span product fits") {
        constexpr std::size_t limit = std::size_t{1} << 20;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints = {{0, 0}, {1, 0}};
        fit.splinePoints.assign(limit + 1, {0, 0});
        fit.splinePoints.back() = {1, 0};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        REQUIRE(LC_SplinePoints::fitTangentChecksWithinBudget(
            fit.splinePoints.size(), spline.getSegmentCount(), limit));
        const auto* originalStorage = fit.splinePoints.data();
        bool exhausted = false;
        CHECK_FALSE(spline.fitTangentsMatchCurve(std::numeric_limits<std::size_t>::max(), exhausted));
        CHECK(exhausted);
        CHECK(fit.splinePoints.size() == limit + 1);
        CHECK(fit.splinePoints.data() == originalStorage);
        CHECK((fit.splinePoints.back() == RS_Vector{1, 0}));
    }
    SECTION("the global operation preflight refuses before point-by-span work") {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints.clear();
        for (int i = 0; i < 1027; ++i) fit.controlPoints.emplace_back(i, 0);
        fit.splinePoints.assign(1027, {0, 0});
        fit.splinePoints.back() = {1026, 0};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        REQUIRE(spline.getSegmentCount() == 1025);
        const auto beforeControl = fit.controlPoints;
        const auto beforeFit = fit.splinePoints;
        bool exhausted = false;
        CHECK_FALSE(spline.fitTangentsMatchCurve(std::numeric_limits<std::size_t>::max(), exhausted));
        CHECK(exhausted);
        CHECK_FALSE(spline.fitTangentsMatchCurve());
        CHECK(fit.controlPoints == beforeControl);
        CHECK(fit.splinePoints == beforeFit);
    }
}

TEST_CASE("LC_SplinePoints bounds a nearly constant span at a 3D tolerance boundary",
          "[spline][LC_SplinePoints][fit-tangents][certificate][boundary-hull]") {
    const double tiny = std::numeric_limits<double>::denorm_min();
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0, 1e-8}, {1, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    // The first quadratic varies by one subnormal unit in x; it is not a
    // constant segment. Both segments have z = 0 and y = 0 throughout.
    fit.controlPoints = {{0, 0}, {tiny, 0}, {tiny, 0}, {1, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {0, 0};
    fit.fitEndTangent = {1, 0};
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(2, exhausted));
    CHECK_FALSE(exhausted);
    // The extra positive z makes every point farther than tolerance even
    // though a rounded floating-point norm cannot distinguish that distance.
    fit.splinePoints[1].z = tiny;
    CHECK_FALSE(spline.fitTangentsMatchCurve(2, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("Spline-points midpoint avoids overflow while preserving ordinary rounding",
          "[spline][LC_SplinePoints][midpoint]") {
    const double m = std::numeric_limits<double>::max();
    const double tiny = std::numeric_limits<double>::denorm_min();
    for (const auto& pair : std::vector<std::pair<double, double>>{
             {m, m}, {-m, -m}, {m, m * 0.6}, {-m, -m * 0.6}}) {
        const double actual = LC_SplineMidpoint::coordinate(pair.first, pair.second);
        CHECK(std::isfinite(actual));
        CHECK(actual == pair.first * 0.5 + pair.second * 0.5);
    }
    for (const auto& pair : std::vector<std::pair<double, double>>{
             {m, -m}, {1., 3.}, {-3., 1.}, {tiny, tiny}, {-0., -0.}}) {
        const double expected = (pair.first + pair.second) * 0.5;
        const double actual = LC_SplineMidpoint::coordinate(pair.first, pair.second);
        CHECK(std::memcmp(&actual, &expected, sizeof(double)) == 0);
    }
}

TEST_CASE("Spline-points segment joins remain finite at large origins",
          "[spline][LC_SplinePoints][midpoint]") {
    const double origin = std::ldexp(1., 1023);
    const double step = std::ldexp(1., 985);
    for (const double sign : {1., -1.}) {
        const std::vector<RS_Vector> controls = {{sign * origin, 0},
            {sign * (origin + step), step}, {sign * (origin + 2 * step), 0},
            {sign * (origin + 3 * step), step}};
        for (const bool closed : {false, true}) {
            const auto spline = fromControlPoints(controls, closed);
            LC_SplinePointsSegment previous;
            for (size_t i = 0; i < spline.getSegmentCount(); ++i) {
                LC_SplinePointsSegment segment;
                REQUIRE(spline.tryGetSegment(i, segment));
                CHECK(std::isfinite(segment.start.x));
                CHECK(std::isfinite(segment.end.x));
                RS_Vector start, control, end;
                REQUIRE(spline.getQuadPoints(static_cast<int>(i + 1), &start, &control, &end) == 3);
                CHECK(start == segment.start);
                CHECK(control == segment.control);
                CHECK(end == segment.end);
                if (i != 0) CHECK(previous.end == segment.start);
                previous = segment;
            }
            if (closed) {
                LC_SplinePointsSegment first;
                REQUIRE(spline.tryGetSegment(0, first));
                CHECK(previous.end == first.start);
            }
        }
    }
}

TEST_CASE("Spline-points bounds enclose high-origin quadratic extrema",
          "[spline][LC_SplinePoints][midpoint][bounds]") {
    const double m = std::numeric_limits<double>::max();
    for (const double sign : {1., -1.}) {
        const auto spline = fromControlPoints({{sign * m * 0.6, 0}, {sign * m * 0.9, 0},
                                                {sign * m * 0.6, 0}, {sign * m * 0.6, 0}});
        // First segment's interior at t=1/2, evaluated with weights before
        // adding so the independent witness itself cannot overflow.
        const double sample = sign * (m * 0.6 * 0.25 + m * 0.9 * 0.5 + m * 0.75 * 0.25);
        CHECK(spline.getMin().x <= sample);
        CHECK(spline.getMax().x >= sample);
    }
}

TEST_CASE("LC_SplinePoints fit verification handles large interior joins safely",
          "[spline][LC_SplinePoints][fit-tangents][certificate][overflow]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 0}, {0, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    const double m = std::numeric_limits<double>::max();
    fit.controlPoints = {{0, 0}, {m * 0.25, 0}, {m * 0.6, 0}, {m * 0.75, 0},
                         {m * 0.75, 0}, {m * 0.2, 0}, {0, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1, 0};
    fit.fitEndTangent = {-1, 0};
    const auto beforeControl = fit.controlPoints;
    const auto beforeFit = fit.splinePoints;
    LC_SplinePointsSegment segment;
    REQUIRE(spline.tryGetSegment(2, segment));
    CHECK(std::isfinite(segment.start.x));
    CHECK(std::isfinite(segment.end.x));
    bool exhausted = true;
    bool matched = true;
    CHECK_NOTHROW(matched = spline.fitTangentsMatchCurve(5, exhausted));
    // The first continuous segment runs from x=0 past x=1, so the
    // interior fit sample lies on it; the final sample returns to x=0.
    CHECK(matched);
    CHECK_FALSE(exhausted);
    CHECK(fit.controlPoints == beforeControl);
    CHECK(fit.splinePoints == beforeFit);
}

TEST_CASE("LC_SplinePoints certifies samples at a self-intersection",
          "[spline][LC_SplinePoints][fit-tangents][certificate][loop]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0,0}, {1.25,1.5}, {1,10.0/9.0}, {0.75,1.5}, {2,0}};
    data.fitTolerance = 1e-10;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0,0}, {2,2}, {0,2}, {2,0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1,1};
    fit.fitEndTangent = {1,-1};
    REQUIRE(spline.getSegmentCount() == 2);
    // The two independently derived quadratic pieces cross at (1, 10/9),
    // with local parameters 1/3 and 2/3. This checks point proximity, not
    // fit-sample ordering or which branch the author intended.
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(6, exhausted));
    CHECK_FALSE(exhausted);
    fit.splinePoints[2].y += 0.2;
    CHECK_FALSE(spline.fitTangentsMatchCurve(6, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("LC_SplinePoints reports actual interval-work exhaustion",
          "[spline][LC_SplinePoints][fit-tangents][certificate][exhaustion][.slow]") {
    constexpr double h = 1.0 / 16.0;
    const double tiny = std::numeric_limits<double>::denorm_min();
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0,0}, {0.375 - 3*h, 0.140625 + 4*h, tiny}, {1,1}};
    data.fitTolerance = 5*h;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0,0}, {0.5,0}, {1,1}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1,0};
    fit.fitEndTangent = {1,2};
    // Q(t)=(t,t^2). The xy distance is minimized uniquely at t=3/8
    // (its derivative is 2t^3 + 7t/32 - 3/16, strictly increasing).
    // There the xy distance equals 5/16; any positive z lies outside.
    const auto beforeFit = fit.splinePoints;
    const auto beforeControls = fit.controlPoints;
    bool exhausted = false;
    CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
    CHECK(exhausted);
    CHECK(fit.splinePoints == beforeFit);
    CHECK(fit.controlPoints == beforeControls);
}
