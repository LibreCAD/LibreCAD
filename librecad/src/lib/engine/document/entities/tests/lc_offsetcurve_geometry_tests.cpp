/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse offset geometry: basis normalization, reference frames and rates, and work budgets.

#include "lc_offsetcurve_geometry_fixture.h"

TEST_CASE("Offset basis normalization distinguishes raw whole, full and tiny sweeps", "[lc-offsetcurve][geometry]") {
    auto whole = basis();
    REQUIRE(geo::normaliseBasis(whole));
    CHECK(whole.angle1 == 0.0);
    CHECK(whole.angle2 == 0.0);
    CHECK_FALSE(whole.isArc);

    for (const bool reverse : {false, true}) {
        for (const double direction : {-1.0, 1.0}) {
            auto full = basis(5.0, 2.0, 0.7, 0.7 + direction * 2.0 * M_PI, reverse);
            REQUIRE(geo::normaliseBasis(full));
            CHECK(full.ratio == 0.5);
            CHECK(full.angle1 == 0.0);
            CHECK(full.angle2 == 0.0);
            CHECK_FALSE(full.isArc);
            CHECK(full.reversed == reverse);
            CHECK(full.majorP.magnitude() == Catch::Approx(10.0));
        }
    }
    for (const double delta : {0.0, 0.5 * RS_TOLERANCE_ANGLE, 4.0 * M_PI}) {
        auto invalid = basis(10.0, 0.5, 0.7, 0.7 + delta);
        invalid.angleDegrees = 42.0;
        const auto original = invalid;
        CHECK_FALSE(geo::normaliseBasis(invalid));
        checkSameFields(invalid, original);
    }
    auto tiny = basis(10.0, 0.5, RS_TOLERANCE_ANGLE * 0.1, RS_TOLERANCE_ANGLE * 0.2);
    CHECK_FALSE(geo::normaliseBasis(tiny));
    tiny.reversed = true;
    CHECK_FALSE(geo::normaliseBasis(tiny)); // near-full, but the native API would collapse both angles to zero

    auto wrappedAlmostFull = basis(10.0, 0.5, 0.0, -0.5 * RS_TOLERANCE_ANGLE);
    REQUIRE(geo::normaliseBasis(wrappedAlmostFull));
    CHECK(wrappedAlmostFull.isArc);
    REQUIRE(geo::sweep(wrappedAlmostFull));
    CHECK(geo::sweep(wrappedAlmostFull)->signedSweep > 6.0);
}

TEST_CASE("Offset full-turn allowance is distinct from tiny-arc allowance", "[lc-offsetcurve][geometry]") {
    const double allowance = 1e-12 * 2.0 * M_PI;
    auto accepted = basis(10.0, 0.5, 0.0, 2.0 * M_PI + allowance * 0.5);
    REQUIRE(geo::normaliseBasis(accepted));
    CHECK_FALSE(accepted.isArc);
    auto tooManyTurns = basis(10.0, 0.5, 0.0, 2.0 * M_PI + allowance * 2.0);
    CHECK_FALSE(geo::normaliseBasis(tooManyTurns));
    auto almostFull = basis(10.0, 0.5, 0.0, 2.0 * M_PI - allowance * 2.0);
    REQUIRE(geo::normaliseBasis(almostFull));
    CHECK(almostFull.isArc);
    auto smallUsable = basis(10.0, 0.5, 0.7, 0.7 + RS_TOLERANCE_ANGLE * 2.0);
    REQUIRE(geo::normaliseBasis(smallUsable));
    CHECK(smallUsable.isArc);
}

TEST_CASE("Offset source sweep matches wrapped and reversed engine conventions", "[lc-offsetcurve][geometry]") {
    for (const bool reverse : {false, true}) {
        const auto data = reverse ? basis(10.0, 0.5, 0.2, 6.0, true) : basis(10.0, 0.5, 6.0, 0.2);
        const auto interval = geo::sweep(data);
        REQUIRE(interval);
        CHECK_FALSE(interval->whole);
        CHECK(interval->contains(0.0));
        CHECK(interval->contains(data.angle1));
        CHECK(interval->contains(data.angle2, 1e-14));
        CHECK_FALSE(interval->contains(M_PI));
        CHECK((interval->signedSweep < 0.0) == reverse);
    }
    REQUIRE(geo::sweep(basis()));
    CHECK(geo::sweep(basis())->start == M_PI_4);
    CHECK(geo::sweep(basis())->whole);
    CHECK_FALSE(geo::sweep(basis())->contains(std::numeric_limits<double>::infinity()));
    CHECK_FALSE(geo::sweep(basis())->contains(0.0, -1.0));
}

TEST_CASE("Offset axis normalization preserves arc endpoints at large world centres", "[lc-offsetcurve][geometry]") {
    auto data = basis(3.0, 2.0, 0.3, 4.2, true);
    data.center = RS_Vector{1e12, -1e12};
    const RS_Vector oldMinor{-data.majorP.y * data.ratio, data.majorP.x * data.ratio};
    const RS_Vector first = data.center + data.majorP * std::cos(data.angle1) + oldMinor * std::sin(data.angle1);
    const RS_Vector last = data.center + data.majorP * std::cos(data.angle2) + oldMinor * std::sin(data.angle2);
    REQUIRE(geo::normaliseBasis(data));
    CHECK(data.ratio == 0.5);
    CHECK(data.reversed);
    CHECK(geo::ellipsePoint(data, data.angle1).distanceTo(first) <= 0.0003);
    CHECK(geo::ellipsePoint(data, data.angle2).distanceTo(last) <= 0.0003);
    CHECK(data.angle1 >= 0.0);
    CHECK(data.angle1 < 2.0 * M_PI);
    CHECK(data.angle2 >= 0.0);
    CHECK(data.angle2 < 2.0 * M_PI);
}

TEST_CASE("Offset basis refuses invalid and unrepresentable two-dimensional input", "[lc-offsetcurve][geometry]") {
    for (const double ratio : {0.0, -1.0, std::numeric_limits<double>::infinity()}) {
        auto data = basis(10.0, ratio);
        CHECK_FALSE(geo::normaliseBasis(data));
    }
    auto data = basis();
    data.center.z = 1.0;
    CHECK_FALSE(geo::normaliseBasis(data));
    data = basis();
    data.majorP = RS_Vector{false};
    CHECK_FALSE(geo::normaliseBasis(data));
    data = basis();
    data.angle2 = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(geo::normaliseBasis(data));
    data = basis(1.2e308);
    CHECK_FALSE(geo::normaliseBasis(data));
    data = basis(1e-10);
    data.center = RS_Vector{1e12, 1e12};
    CHECK_FALSE(geo::normaliseBasis(data));
    data = basis();
    data.majorP.z = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(geo::normaliseBasis(data));
}

TEST_CASE("Offset normalization preserves libm endpoints for huge raw angles", "[lc-offsetcurve][geometry]") {
    for (const double ratio : {0.5, 2.0}) {
        for (const double start : {-1e16, 1e16}) {
            for (const bool reverse : {false, true}) {
                auto data = basis(10.0, ratio, start, start + (reverse ? -2.0 : 2.0), reverse);
                data.center = RS_Vector{17.0, -23.0};
                const RS_Vector first = data.center + RS_Vector{10.0 * std::cos(data.angle1),
                                                                10.0 * ratio * std::sin(data.angle1)};
                const RS_Vector last = data.center + RS_Vector{10.0 * std::cos(data.angle2),
                                                               10.0 * ratio * std::sin(data.angle2)};
                REQUIRE(geo::normaliseBasis(data));
                CHECK(data.isArc);
                CHECK(data.reversed == reverse);
                CHECK(geo::ellipsePoint(data, data.angle1).distanceTo(first) <= 1e-11);
                CHECK(geo::ellipsePoint(data, data.angle2).distanceTo(last) <= 1e-11);
                REQUIRE(geo::sweep(data));
                CHECK(std::abs(geo::sweep(data)->signedSweep) == Catch::Approx(2.0).margin(1e-13));
            }
        }
    }
}

TEST_CASE("Offset closed forms preserve small and large finite local scales", "[lc-offsetcurve][geometry]") {
    for (const double scale : {1e-100, 1.0, 1e100}) {
        auto data = basis(scale);
        REQUIRE(geo::normaliseBasis(data));
        const auto n = geo::outwardNormal(data, 0.0);
        REQUIRE(n.valid);
        CHECK(n.x == Catch::Approx(1.0));
        CHECK(n.y == 0.0);
        const auto point = geo::exactOffsetPoint(data, 0.0, scale * 0.1);
        REQUIRE(point.valid);
        CHECK(point.x / scale == Catch::Approx(1.1));
        CHECK(geo::minRadiusOfCurvature(data) / scale == Catch::Approx(0.25));
        CHECK(geo::radiusOfCurvature(data, M_PI_2) / scale == Catch::Approx(2.0));
    }
}

TEST_CASE("Offset point derivative and normal satisfy independent ellipse identities", "[lc-offsetcurve][geometry]") {
    std::mt19937_64 generator{2961};
    std::uniform_real_distribution<double> parameter(0.0, 2.0 * M_PI);
    for (const double ratio : {0.05, 0.2, 0.5, 0.99, 1.0}) {
        auto data = basis(13.0, ratio);
        data.majorP.rotate(0.37);
        data.center = RS_Vector{17.0, -23.0};
        REQUIRE(geo::normaliseBasis(data));
        for (int i = 0; i < 30; ++i) {
            const double eta = parameter(generator);
            const auto p = geo::ellipsePoint(data, eta);
            const auto derivative = geo::ellipseDerivative(data, eta);
            const auto normal = geo::outwardNormal(data, eta);
            REQUIRE(p.valid);
            REQUIRE(derivative.valid);
            REQUIRE(normal.valid);
            CHECK(normal.magnitude() == Catch::Approx(1.0).epsilon(1e-12));
            CHECK(std::abs(dot(normal, derivative)) <= 1e-12 * 13.0);
            CHECK(dot(normal, p - data.center) > 0.0);
            const double expectedRadius = std::pow(std::hypot(13.0 * std::sin(eta), 13.0 * ratio * std::cos(eta)), 3.0) /
                                          (13.0 * 13.0 * ratio);
            CHECK(geo::radiusOfCurvature(data, eta) == Catch::Approx(expectedRadius).epsilon(1e-12));
            for (const double distance : {-2.0, 0.0, 3.0}) {
                const auto offset = geo::exactOffsetPoint(data, eta, distance);
                REQUIRE(offset.valid);
                CHECK(offset.distanceTo(p) == Catch::Approx(std::abs(distance)).margin(1e-12));
            }
        }
        CHECK(geo::isInside(data, data.center));
        CHECK_FALSE(geo::isInside(data, data.center + data.majorP * 2.0));
    }
}

TEST_CASE("Offset curvature avoids underflow before a representable result", "[lc-offsetcurve][geometry]") {
    const auto data = basis(1.0, 1e-250);
    const double radius = geo::radiusOfCurvature(data, 1e-165);
    REQUIRE(std::isfinite(radius));
    CHECK(radius / 1e-245 == Catch::Approx(1.0).epsilon(1e-12));
    CHECK_FALSE(geo::lensTrimAngle(data, 0.0));
    CHECK_FALSE(geo::lensTrimAngle(data, -1.0));
}

TEST_CASE("Offset curvature minimum follows the actual arc sweep", "[lc-offsetcurve][geometry]") {
    for (const auto data : {basis(10.0, 0.5, 0.4, 2.2), basis(10.0, 0.5, 2.2, 0.4, true),
                            basis(10.0, 0.5, 6.0, 0.2), basis(10.0, 1.0)}) {
        const auto interval = geo::sweep(data);
        REQUIRE(interval);
        double sampled = std::numeric_limits<double>::infinity();
        for (int i = 0; i <= 4096; ++i) {
            const double eta = interval->start + interval->signedSweep * i / 4096.0;
            const double speed = std::hypot(10.0 * std::sin(eta), 10.0 * data.ratio * std::cos(eta));
            sampled = std::min(sampled, speed * speed * speed / (100.0 * data.ratio));
        }
        const double minimum = geo::minRadiusOfCurvature(data);
        CHECK(minimum <= sampled + 1e-12);
        CHECK(sampled - minimum <= 1e-4);
    }
}

TEST_CASE("Offset inward lens corners agree with both exact offset occurrences", "[lc-offsetcurve][geometry]") {
    for (const double ratio : {0.05, 0.5, 0.95}) {
        auto data = basis(100.0, ratio);
        const double b = 100.0 * ratio;
        const double minimum = b * ratio;
        for (const double d : {minimum, (minimum + b) * 0.5, b * (1.0 - 1e-8)}) {
            const auto angle = geo::lensTrimAngle(data, d);
            const auto corners = geo::lensCorners(data, d);
            REQUIRE(angle);
            REQUIRE(corners.size() == 2);
            CHECK(corners[0].distanceTo(geo::exactOffsetPoint(data, *angle, -d)) <= 1e-10);
            CHECK(corners[0].distanceTo(geo::exactOffsetPoint(data, -*angle, -d)) <= 1e-10);
            CHECK(corners[1].distanceTo(geo::exactOffsetPoint(data, M_PI - *angle, -d)) <= 1e-10);
        }
        CHECK_FALSE(geo::lensTrimAngle(data, minimum * 0.9));
        CHECK_FALSE(geo::lensTrimAngle(data, b));
    }
    CHECK(geo::lensCorners(basis(10.0, 1.0), 5.0).empty());
}

TEST_CASE("Offset original distance reuses analytic ellipse query in a local frame", "[lc-offsetcurve][geometry]") {
    std::mt19937_64 generator{3112};
    std::uniform_real_distribution<double> coordinate(-30.0, 30.0);
    for (const double ratio : {0.05, 0.5, 1.0}) {
        const auto data = basis(10.0, ratio);
        for (int sample = 0; sample < 8; ++sample) {
            const RS_Vector point{coordinate(generator), coordinate(generator)};
            double dense = std::numeric_limits<double>::infinity();
            for (int i = 0; i < 20000; ++i) {
                const double eta = 2.0 * M_PI * i / 20000.0;
                dense = std::min(dense, std::hypot(point.x - 10.0 * std::cos(eta),
                                                  point.y - 10.0 * ratio * std::sin(eta)));
            }
            double foot = -1.0;
            const double distance = geo::distanceToOriginal(data, point, &foot);
            CHECK(distance <= dense + 1e-10);
            CHECK(dense - distance <= 10.0 * M_PI / 20000.0);
            CHECK(point.distanceTo(geo::ellipsePoint(data, foot)) == Catch::Approx(distance).margin(1e-10));
        }
    }
    double foot = 0.0;
    CHECK(std::isinf(geo::distanceToOriginal(basis(), RS_Vector{false}, &foot)));
    CHECK(std::isnan(foot));
}

TEST_CASE("Offset tolerance helper agrees with existing engine options", "[lc-offsetcurve][geometry]") {
    for (const double scale : {0.001, 10.0, 1e6}) {
        for (const bool arc : {false, true}) {
            const RS_Ellipse source{nullptr, arc ? basis(scale, 0.5, 0.3, 4.0) : basis(scale)};
            const double factor = LC_CurveOffset::relativeOffsetTolerance(source);
            CHECK(factor == LC_CurveOffset::kEllipseRelativeOffsetTolerance);
            for (const double distance : {scale * 0.01, scale * 3.0}) {
                const double tolerance = LC_CurveOffset::toleranceFor(source, distance, factor);
                CHECK(tolerance == LC_CurveOffset::makeOffsetOptions(source, distance).tolerance.requestedGeometry);
                CHECK(LC_CurveOffset::makeOffsetOptions(source, distance, tolerance).tolerance.requestedGeometry == tolerance);
            }
        }
    }
    const RS_Ellipse source{nullptr, basis()};
    CHECK(std::isnan(LC_CurveOffset::toleranceFor(source, 0.0, 1e-4)));
    CHECK(std::isnan(LC_CurveOffset::toleranceFor(source, 1.0, -1.0)));
    CHECK(std::isnan(LC_CurveOffset::toleranceFor(source, 1.0, std::numeric_limits<double>::infinity())));
    const RS_Line line{nullptr, RS_LineData{RS_Vector{0.0, 0.0}, RS_Vector{1.0, 0.0}}};
    CHECK(LC_CurveOffset::relativeOffsetTolerance(line) == LC_CurveOffset::kDefaultRelativeOffsetTolerance);
    const double lineTolerance = LC_CurveOffset::toleranceFor(line, 1.0, 1e-6);
    CHECK(std::isfinite(lineTolerance));
    CHECK(lineTolerance > 0.0);

    auto distantData = basis();
    distantData.center = RS_Vector{1e12, -1e12};
    const RS_Ellipse distant{nullptr, distantData};
    CHECK(std::isnan(LC_CurveOffset::toleranceFor(distant, 1.0, 1e-4)));
    CHECK(std::isnan(LC_CurveOffset::makeOffsetOptions(distant, 1.0).tolerance.requestedGeometry));
}

TEST_CASE("Offset original distance cannot accept a far query as its own foot", "[lc-offsetcurve][geometry]") {
    for (const double scale : {1e-100, 10.0, 1e100}) {
        for (const double ratio : {0.05, 0.5, 1.0}) {
            const auto data = basis(scale, ratio);
            for (const auto direction : {RS_Vector{1.0, 0.0}, RS_Vector{0.0, 1.0}, RS_Vector{-0.6, 0.8}}) {
                const RS_Vector query = direction * (scale * 1e11);
                double parameter = -1.0;
                const double distance = geo::distanceToOriginal(data, query, &parameter);
                REQUIRE(std::isfinite(distance));
                CHECK(distance > scale * (1e11 - 2.0));
                CHECK(distance <= scale * 1e11);
                CHECK(query.distanceTo(geo::ellipsePoint(data, parameter)) == Catch::Approx(distance).epsilon(1e-12));
                const auto foot = geo::ellipsePoint(data, parameter);
                CHECK(std::hypot(foot.x / scale, foot.y / (scale * ratio)) == Catch::Approx(1.0).epsilon(1e-12));
            }
        }
    }
    const auto thin = basis(1.0, 1e-250);
    double parameter = 0.0;
    const double distance = geo::distanceToOriginal(thin, RS_Vector{0.5, 1e12}, &parameter);
    REQUIRE(std::isfinite(distance));
    CHECK(distance == Catch::Approx(1e12));
    CHECK(std::cos(parameter) == Catch::Approx(0.5).margin(1e-12));
}

TEST_CASE("Offset closed forms reject nonfinite results", "[lc-offsetcurve][geometry]") {
    const double infinity = std::numeric_limits<double>::infinity();
    CHECK_FALSE(geo::ellipsePoint(basis(), infinity).valid);
    CHECK_FALSE(geo::ellipseDerivative(basis(), infinity).valid);
    CHECK_FALSE(geo::outwardNormal(basis(), infinity).valid);
    CHECK_FALSE(geo::exactOffsetPoint(basis(), 0.0, infinity).valid);
    CHECK(std::isnan(geo::radiusOfCurvature(basis(), infinity)));
    CHECK_FALSE(geo::isInside(basis(), RS_Vector{infinity, 0.0}));
    CHECK_FALSE(geo::lensTrimAngle(basis(), infinity));
    auto invalid = basis();
    invalid.ratio = 0.0;
    CHECK_FALSE(geo::outwardNormal(invalid, 0.0).valid);
    CHECK(std::isnan(geo::minRadiusOfCurvature(invalid)));
}

TEST_CASE("Offset original distance preserves thin-query quadrant and tiny distances", "[lc-offsetcurve][geometry]") {
    for (const double ratio : {1e-20, 1e-160, 1e-250}) {
        const auto data = basis(1.0, ratio);
        const double expected = (1.0 - std::sqrt(0.75)) * ratio;
        for (const double signX : {-1.0, 1.0}) {
            double plusFoot = 0.0;
            double minusFoot = 0.0;
            const double plus = geo::distanceToOriginal(data, RS_Vector{signX * 0.5, ratio}, &plusFoot);
            const double minus = geo::distanceToOriginal(data, RS_Vector{signX * 0.5, -ratio}, &minusFoot);
            CHECK(plus / expected == Catch::Approx(1.0).epsilon(1e-12));
            CHECK(minus / expected == Catch::Approx(1.0).epsilon(1e-12));
            CHECK(std::sin(plusFoot) > 0.0);
            CHECK(std::sin(minusFoot) < 0.0);
            for (const double signY : {-1.0, 1.0}) {
                const double atVertex = geo::distanceToOriginal(data, RS_Vector{signX, signY * ratio});
                REQUIRE(std::isfinite(atVertex));
                CHECK(atVertex / ratio == Catch::Approx(1.0).epsilon(1e-12));
            }
        }
    }
}

TEST_CASE("Offset original distance scales before overflowing intermediate coordinates", "[lc-offsetcurve][geometry]") {
    double parameter = 0.0;
    CHECK(geo::distanceToOriginal(basis(1e-300, 1.0), RS_Vector{1e10, 0.0}, &parameter) == Catch::Approx(1e10));
    CHECK(parameter == 0.0);
    auto data = basis(6e307, 1.0);
    data.center = RS_Vector{-1e308, 0.0};
    const double distance = geo::distanceToOriginal(data, RS_Vector{1e308, 0.0}, &parameter);
    REQUIRE(std::isfinite(distance));
    CHECK(distance / 1e308 == Catch::Approx(1.4).epsilon(1e-12));
    CHECK(parameter == 0.0);
}

TEST_CASE("Reference frames enclose independent dense source and offset jets at every scale",
          "[lc-offsetcurve][geometry][reference-frame]") {
    for (const double a : {1e-280, 10.0, 1e280}) {
        for (const double ratio : {0.02, 0.5, 1.0}) {
            for (const bool reversed : {false, true}) {
                for (const double distanceFactor : {-0.25, 0.2}) {
                    CAPTURE(a, ratio, reversed, distanceFactor);
                    auto data = basis(a, ratio, 0.0, 0.0, reversed);
                    data.majorP = RS_Vector{0.6 * a, 0.8 * a};
                    const double distance = distanceFactor * a;
                    const auto frame = geo::ReferenceFrame::create(data, distance);
                    REQUIRE(frame);
                    REQUIRE(frame->scale() > 0.0);
                    REQUIRE(std::isfinite(frame->scale()));
                    for (int window = 0; window < 12; ++window) {
                        const double from = frame->parameterEnd() * (static_cast<double>(window) / 12.0);
                        const double to = frame->parameterEnd() * (static_cast<double>(window + 1) / 12.0);
                        LC_CurveJetBounds source;
                        LC_CurveJetBounds offset;
                        REQUIRE(frame->boundSourceJet(from, to, source));
                        REQUIRE(frame->boundOffsetJet(from, to, offset));
                        for (int sample = 0; sample <= 8; ++sample) {
                            const double t = sample == 0 ? from : sample == 8 ? to :
                                from + (to - from) * (static_cast<double>(sample) / 8.0);
                            CAPTURE(window, sample, t);
                            checkEnclosure(source, referenceOracle(data, *frame, distance, t, false));
                            checkEnclosure(offset, referenceOracle(data, *frame, distance, t, true));
                        }
                        const double middle = from + 0.5 * (to - from);
                        REQUIRE(frame->boundSourceJet(middle, middle, source));
                        REQUIRE(frame->boundOffsetJet(middle, middle, offset));
                        checkEnclosure(source, referenceOracle(data, *frame, distance, middle, false));
                        checkEnclosure(offset, referenceOracle(data, *frame, distance, middle, true));
                    }
                }
            }
        }
    }
}

TEST_CASE("Reference frames preserve traversal signs wrapped arcs and the canonical whole seam",
          "[lc-offsetcurve][geometry][reference-frame]") {
    for (const bool reversed : {false, true}) {
        for (const bool whole : {false, true}) {
            auto data = whole ? basis(10.0, 0.5, 0.7, 0.7 + (reversed ? -2.0 : 2.0) * M_PI, reversed) :
                reversed ? basis(10.0, 0.5, 0.2, 6.0, true) : basis(10.0, 0.5, 6.0, 0.2);
            const auto frame = geo::ReferenceFrame::create(data, -1.0);
            REQUIRE(frame);
            CHECK(frame->sourceSweep().whole == whole);
            CHECK((frame->sourceSweep().signedSweep < 0.0) == reversed);
            CHECK(frame->engineSignedDistance() == (reversed ? -1.0 : 1.0));
            if (whole) {
                CHECK(frame->sourceSweep().start == M_PI_4);
                CHECK(frame->parameterEnd() == 2.0 * M_PI);
                LC_CurveJet first;
                LC_CurveJet last;
                REQUIRE(frame->sourceJet(0.0, first));
                REQUIRE(frame->sourceJet(frame->parameterEnd(), last));
                checkSameJet(first, last);
                REQUIRE(frame->offsetJet(0.0, first));
                REQUIRE(frame->offsetJet(frame->parameterEnd(), last));
                checkSameJet(first, last);
                LC_CurveJetBounds source;
                LC_CurveJetBounds offset;
                REQUIRE(frame->boundSourceJet(frame->parameterEnd() - 0.01, frame->parameterEnd(), source));
                REQUIRE(frame->boundOffsetJet(frame->parameterEnd() - 0.01, frame->parameterEnd(), offset));
                for (const bool canonical : {false, true}) {
                    checkEnclosure(source, referenceOracle(data, *frame, -1.0, frame->parameterEnd(), false, canonical));
                    checkEnclosure(offset, referenceOracle(data, *frame, -1.0, frame->parameterEnd(), true, canonical));
                }
            } else {
                CHECK(frame->parameterEnd() < 0.5);
                for (int k = 0; k <= 16; ++k) {
                    const double t = frame->parameterEnd() * (static_cast<double>(k) / 16.0);
                    LC_CurveJetBounds source;
                    LC_CurveJetBounds offset;
                    REQUIRE(frame->boundSourceJet(t, t, source));
                    REQUIRE(frame->boundOffsetJet(t, t, offset));
                    checkEnclosure(source, referenceOracle(data, *frame, -1.0, t, false));
                    checkEnclosure(offset, referenceOracle(data, *frame, -1.0, t, true));
                }
            }
        }
    }
}

TEST_CASE("Reference offset bounds preserve circle cancellation near circles and cusp zeros",
          "[lc-offsetcurve][geometry][reference-frame]") {
    for (const double ratio : {1.0, std::nextafter(1.0, 0.0), 1e-8}) {
        const auto data = basis(100.0, ratio);
        const auto frame = geo::ReferenceFrame::create(data, -99.99);
        REQUIRE(frame);
        for (int k = 0; k <= 64; ++k) {
            const double t = frame->parameterEnd() * (static_cast<double>(k) / 64.0);
            LC_CurveJetBounds bounds;
            REQUIRE(frame->boundOffsetJet(t, t, bounds));
            checkEnclosure(bounds, referenceOracle(data, *frame, -99.99, t, true));
        }
        if (ratio == 1.0) {
            LC_CurveJetBounds bounds;
            REQUIRE(frame->boundOffsetJet(0.0, frame->parameterEnd(), bounds));
            CHECK(std::max(std::abs(bounds.x.lo()), std::abs(bounds.x.hi())) < 0.001);
            CHECK(std::max(std::abs(bounds.y.lo()), std::abs(bounds.y.hi())) < 0.001);
            REQUIRE(frame->boundOffsetJet(0.0, 0.0, bounds));
            LC_CurveJet estimate;
            REQUIRE(frame->offsetJet(0.0, estimate));
            // Evaluation uncertainty is governed by the original radius, not only the tiny offset result.
            CHECK(bounds.x.width() > 64.0 * std::numeric_limits<double>::epsilon() * std::abs(estimate.point.x));
        }
    }
    const auto cusp = geo::ReferenceFrame::create(basis(100.0, 0.5, 0.0, 1.0), -25.0);
    REQUIRE(cusp);
    LC_CurveJetBounds bounds;
    REQUIRE(cusp->boundOffsetJet(0.0, 0.0, bounds));
    CHECK(bounds.dx.containsZero());
    CHECK(bounds.dy.containsZero());
    CHECK(bounds.ddx.containsZero());
    CHECK(bounds.ddy.containsZero());
    LC_CurveJet jet;
    REQUIRE(cusp->offsetJet(0.0, jet));
    CHECK(jet.first.magnitude() < 1e-12);
    const auto collapsed = geo::ReferenceFrame::create(basis(100.0, 1.0), -100.0);
    REQUIRE(collapsed);
    REQUIRE(collapsed->boundOffsetJet(0.0, collapsed->parameterEnd(), bounds));
    for (const LC_Interval interval : {bounds.x, bounds.y, bounds.dx, bounds.dy, bounds.ddx, bounds.ddy,
                                       bounds.speedSquaredProduct, bounds.crossProduct}) {
        CHECK(interval.containsZero());
    }
    REQUIRE(collapsed->offsetJet(0.0, jet));
    CHECK(jet.point.magnitude() < 1e-12);
    CHECK(jet.first.magnitude() < 1e-12);
    CHECK(jet.second.magnitude() < 1e-12);
}

TEST_CASE("Reference frame conversions enclose exact input differences and refuse unbounded outputs",
          "[lc-offsetcurve][geometry][reference-frame]") {
    auto data = basis(10.0, 0.5);
    data.center = RS_Vector{1e12, -1e12};
    data.majorP = RS_Vector{6.0, 8.0};
    const auto frame = geo::ReferenceFrame::create(data, 1.0);
    REQUIRE(frame);
    LC_Interval x;
    LC_Interval y;
    const RS_Vector world{data.center.x + 0.125, data.center.y - 0.25};
    REQUIRE(frame->pointToFrame(world, x, y));
    checkEnclosure(x, (Quad(world.x) - Quad(data.center.x)) / Quad(frame->scale()));
    checkEnclosure(y, (Quad(world.y) - Quad(data.center.y)) / Quad(frame->scale()));
    const RS_Vector local{0.375, -0.625};
    REQUIRE(frame->pointToWorld(local, x, y));
    checkEnclosure(x, Quad(data.center.x) + Quad(local.x) * Quad(frame->scale()));
    checkEnclosure(y, Quad(data.center.y) + Quad(local.y) * Quad(frame->scale()));

    data = basis(6e307, 0.5);
    data.center = RS_Vector{-1e308, 0.0};
    const auto distant = geo::ReferenceFrame::create(data, 0.0);
    REQUIRE(distant);
    const RS_Vector opposite{1e308, 0.0};
    REQUIRE_FALSE(std::isfinite(opposite.x - data.center.x));
    REQUIRE(distant->pointToFrame(opposite, x, y));
    checkEnclosure(x, (Quad(opposite.x) - Quad(data.center.x)) / Quad(distant->scale()));
    CHECK(y.containsZero());
    for (const double localX : {-8.0, -2.0}) {
        REQUIRE_FALSE(distant->pointToWorld({localX, 0.0}, x, y));
        CHECK_FALSE(x.isValid());
        CHECK_FALSE(y.isValid());
    }
    REQUIRE_FALSE(frame->pointToFrame({std::numeric_limits<double>::infinity(), 0.0}, x, y));
    CHECK_FALSE(x.isValid());
    CHECK_FALSE(y.isValid());
    REQUIRE_FALSE(frame->pointToWorld({0.0, 0.0, 1.0}, x, y));
    CHECK_FALSE(x.isValid());
    CHECK_FALSE(y.isValid());

    const auto tinyData = basis(1e-310, 1.0);
    const auto tiny = geo::ReferenceFrame::create(tinyData, -5e-311);
    REQUIRE(tiny);
    REQUIRE(std::fpclassify(tiny->scale()) == FP_SUBNORMAL);
    LC_CurveJetBounds bounds;
    REQUIRE(tiny->boundOffsetJet(0.0, 0.0, bounds));
    checkEnclosure(bounds, referenceOracle(tinyData, *tiny, -5e-311, 0.0, true));
    const double least = std::numeric_limits<double>::denorm_min();
    REQUIRE(least * tiny->scale() == 0.0);
    REQUIRE(tiny->pointToWorld({least, 0.0}, x, y));
    checkEnclosure(x, Quad(least) * Quad(tiny->scale()));
    CHECK(x.width() > 0.0); // underflow is enclosed, not silently rounded into an exact zero
    REQUIRE(tiny->pointToFrame({least, 0.0}, x, y));
    checkEnclosure(x, Quad(least) / Quad(tiny->scale()));
    int scaleExponent = 0;
    std::frexp(tiny->scale(), &scaleExponent);
    const double normalBoundary = std::scalbn(1.0, std::numeric_limits<double>::min_exponent - scaleExponent);
    const double justBelow = std::nextafter(normalBoundary, 0.0);
    REQUIRE(tiny->pointToWorld({justBelow, 0.0}, x, y));
    checkEnclosure(x, Quad(justBelow) * Quad(tiny->scale()));
}

TEST_CASE("Reference factories and failed jet queries never publish usable partial geometry",
          "[lc-offsetcurve][geometry][reference-frame]") {
    CHECK_FALSE(geo::ReferenceFrame::create(basis(10.0, 2.0), 1.0));
    CHECK_FALSE(geo::ReferenceFrame::create(basis(10.0, 0.5, -0.1, 0.2), 1.0));
    CHECK_FALSE(geo::ReferenceFrame::create(basis(10.0, 0.5, 0.7, 0.7), 1.0));
    CHECK_FALSE(geo::ReferenceFrame::create(basis(), std::numeric_limits<double>::quiet_NaN()));
    auto invalid = basis();
    invalid.majorP.z = 1.0;
    CHECK_FALSE(geo::ReferenceFrame::create(invalid, 1.0));
    CHECK_FALSE(geo::ReferenceFrame::create(basis(1e-300), 1e300)); // source lost at this scale
    const auto frame = geo::ReferenceFrame::create(basis(), 1.0);
    REQUIRE(frame);
    for (const double t : {-1.0, frame->parameterEnd() + 1.0, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()}) {
        LC_CurveJetBounds bounds;
        REQUIRE(frame->boundSourceJet(0.0, 0.1, bounds));
        CHECK_FALSE(frame->boundSourceJet(t, t, bounds));
        checkCleared(bounds);
        REQUIRE(frame->boundOffsetJet(0.0, 0.1, bounds));
        CHECK_FALSE(frame->boundOffsetJet(t, t, bounds));
        checkCleared(bounds);
        LC_CurveJet jet;
        REQUIRE(frame->sourceJet(0.0, jet));
        CHECK_FALSE(frame->sourceJet(t, jet));
        CHECK_FALSE(jet.point.valid);
        CHECK_FALSE(jet.first.valid);
        CHECK_FALSE(jet.second.valid);
        REQUIRE(frame->offsetJet(0.0, jet));
        CHECK_FALSE(frame->offsetJet(t, jet));
        CHECK_FALSE(jet.point.valid);
        CHECK_FALSE(jet.first.valid);
        CHECK_FALSE(jet.second.valid);
    }
    LC_CurveJetBounds bounds;
    CHECK_FALSE(frame->boundOffsetJet(0.2, 0.1, bounds));
    checkCleared(bounds);
    const auto thin = geo::ReferenceFrame::create(basis(1.0, 1e-250, 0.0, 1.0), -0.25);
    REQUIRE(thin);
    REQUIRE(thin->boundSourceJet(0.0, 0.0, bounds));
    CHECK_FALSE(thin->boundOffsetJet(0.0, 0.0, bounds)); // cannot prove a positive representable denominator
    checkCleared(bounds);
    LC_CurveJet jet;
    CHECK_FALSE(thin->offsetJet(0.0, jet));
    CHECK_FALSE(jet.point.valid);
    CHECK_FALSE(jet.first.valid);
    CHECK_FALSE(jet.second.valid);
}

TEST_CASE("Reference rates enclose raw endpoint sweeps without reducing unwrapped angles",
          "[lc-offsetcurve][geometry][reference-rate]") {
    for (const auto& data : rateSources()) {
        CAPTURE(data.angle1, data.angle2, data.reversed);
        const auto domain = geo::sweep(data);
        const auto frame = geo::ReferenceFrame::create(data, -25.0);
        REQUIRE(domain);
        REQUIRE(frame);
        CHECK(frame->parameterEnd() == std::abs(domain->signedSweep));
        CHECK(frame->sourceSweep().start == domain->start);
        CHECK(frame->sourceSweep().signedSweep == domain->signedSweep);
        CHECK(frame->sourceSweep().whole == domain->whole);
        CHECK(frame->engineSignedDistance() == (data.reversed ? -25.0 : 25.0));
        const Quad directed = idealDirectedSweep(data, domain->whole);
        const Quad rate = abs(directed) / Quad(frame->parameterEnd());
        checkEnclosure(frame->traversalRate(), rate);
        REQUIRE(frame->traversalRate().isPositive());
        const Quad start = domain->whole ? Quad(M_PI_4) : Quad(data.angle1);
        for (int window = 0; window < 8; ++window) {
            const double from = frame->parameterEnd() * (static_cast<double>(window) / 8.0);
            const double to = frame->parameterEnd() * (static_cast<double>(window + 1) / 8.0);
            LC_Interval angle;
            REQUIRE(frame->boundUnwrappedAngle(from, to, angle));
            for (const double t : {from, from + 0.5 * (to - from), to}) {
                const Quad expected = start + directed * Quad(t) / Quad(frame->parameterEnd());
                checkEnclosure(angle, expected);
                LC_Interval pointAngle;
                REQUIRE(frame->boundUnwrappedAngle(t, t, pointAngle));
                checkEnclosure(pointAngle, expected);
            }
        }
        LC_Interval end;
        REQUIRE(frame->boundUnwrappedAngle(frame->parameterEnd(), frame->parameterEnd(), end));
        checkEnclosure(end, start + directed);
        if (domain->whole) {
            CHECK_FALSE(end.contains(domain->start));
        } else if (!data.reversed && data.angle2 < data.angle1) {
            CHECK(end.lo() > data.angle2);
        } else if (data.reversed && data.angle2 > data.angle1) {
            CHECK(end.hi() < data.angle2);
        } else {
            CHECK(end.contains(data.angle2));
        }
    }
}

TEST_CASE("Exact sweep jets and products enclose dense independent arc and whole formulas",
          "[lc-offsetcurve][geometry][reference-rate]") {
    for (auto data : rateSources()) {
        for (const double ratio : {0.02, 0.5, 1.0}) {
            data.ratio = ratio;
            data.majorP = RS_Vector{60.0, 80.0};
            data.center = RS_Vector{1e200, -1e200};
            for (const double delta : {0.0, -25.0, 20.0}) {
                CAPTURE(data.angle1, data.angle2, data.reversed, ratio, delta);
                const auto frame = geo::ReferenceFrame::create(data, delta);
                REQUIRE(frame);
                for (int window = 0; window < 8; ++window) {
                    const double from = frame->parameterEnd() * (static_cast<double>(window) / 8.0);
                    const double to = frame->parameterEnd() * (static_cast<double>(window + 1) / 8.0);
                    LC_CurveJetBounds source;
                    LC_CurveJetBounds offset;
                    REQUIRE(frame->boundSourceJet(from, to, source));
                    REQUIRE(frame->boundOffsetJet(from, to, offset));
                    for (const double t : {from, from + 0.5 * (to - from), to}) {
                        checkEnclosure(source, referenceOracle(data, *frame, delta, t, false, false));
                        checkEnclosure(offset, referenceOracle(data, *frame, delta, t, true, false));
                    }
                    const double middle = from + 0.5 * (to - from);
                    REQUIRE(frame->boundSourceJet(middle, middle, source));
                    REQUIRE(frame->boundOffsetJet(middle, middle, offset));
                    checkEnclosure(source, referenceOracle(data, *frame, delta, middle, false));
                    checkEnclosure(offset, referenceOracle(data, *frame, delta, middle, true));
                    if (delta == 0.0) {
                        const std::array<LC_Interval, 8> a{{source.x, source.y, source.dx, source.dy,
                            source.ddx, source.ddy, source.speedSquaredProduct, source.crossProduct}};
                        const std::array<LC_Interval, 8> b{{offset.x, offset.y, offset.dx, offset.dy,
                            offset.ddx, offset.ddy, offset.speedSquaredProduct, offset.crossProduct}};
                        for (std::size_t k = 0; k < a.size(); ++k) {
                            CHECK(a[k].lo() == b[k].lo());
                            CHECK(a[k].hi() == b[k].hi());
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Tiny real-period wraps distinguish every rate factor from unit-rate jets",
          "[lc-offsetcurve][geometry][reference-rate]") {
    for (const bool reversed : {false, true}) {
        const double nearPeriod = 2.0 * M_PI - 2.0 * RS_TOLERANCE_ANGLE;
        for (const double a : {1e-280, 100.0, 1e280}) {
            const auto data = reversed ? basis(a, 0.5, 0.0, nearPeriod, true) :
                basis(a, 0.5, nearPeriod, 0.0);
            for (const double delta : {0.0, 0.2 * a}) {
                CAPTURE(reversed, a, delta);
                const auto frame = geo::ReferenceFrame::create(data, delta);
                REQUIRE(frame);
                REQUIRE_FALSE(frame->sourceSweep().whole);
                REQUIRE(frame->parameterEnd() > RS_TOLERANCE_ANGLE);
                const Quad rate = abs(idealDirectedSweep(data, false)) / Quad(frame->parameterEnd());
                CHECK(rate - 1 > Quad("1e-9"));
                checkEnclosure(frame->traversalRate(), rate);
                const double t = 0.5 * frame->parameterEnd();
                LC_CurveJetBounds bounds;
                REQUIRE(frame->boundOffsetJet(t, t, bounds));
                const QuadJet exact = referenceOracle(data, *frame, delta, t, true);
                checkEnclosure(bounds, exact);
                const QuadJet unit = referenceOracle(data, *frame, delta, t, true, false, true);
                // Missing rate factors cannot hide inside ordinary component-rounding padding.
                // Correct outward bounds need not exclude the unit-rate values as well.
                CHECK(abs(exact[3] - unit[3]) > abs(unit[3]) * Quad("1e-9"));
                CHECK(abs(exact[4] - unit[4]) > abs(unit[4]) * Quad("1e-9"));
                const Quad unitSpeedSquared = unit[2] * unit[2] + unit[3] * unit[3];
                const Quad unitCross = unit[2] * unit[5] - unit[3] * unit[4];
                CHECK(abs(exact[2] * exact[2] + exact[3] * exact[3] - unitSpeedSquared) >
                      abs(unitSpeedSquared) * Quad("1e-9"));
                CHECK(abs(exact[2] * exact[5] - exact[3] * exact[4] - unitCross) >
                      abs(unitCross) * Quad("1e-9"));
                for (const double endpoint : {0.0, frame->parameterEnd()}) {
                    REQUIRE(frame->boundOffsetJet(endpoint, endpoint, bounds));
                    checkEnclosure(bounds, referenceOracle(data, *frame, delta, endpoint, true));
                    checkEnclosure(bounds, referenceOracle(data, *frame, delta, endpoint, true, false));
                }
            }
        }
    }
}

TEST_CASE("Exact whole and arc endpoints agree with their continuous one-sided jet limits",
          "[lc-offsetcurve][geometry][reference-rate]") {
    for (auto data : rateSources()) {
        for (const double ratio : {0.5, 1.0}) {
            data.ratio = ratio;
            data.majorP = RS_Vector{60.0, 80.0};
            for (const double delta : {0.0, -99.99, 20.0}) {
                CAPTURE(data.angle1, data.angle2, data.reversed, ratio, delta);
                const auto frame = geo::ReferenceFrame::create(data, delta);
                REQUIRE(frame);
                const double end = frame->parameterEnd();
                const double before = std::nextafter(end, 0.0);
                const double after = std::nextafter(0.0, end);
                for (const bool offset : {false, true}) {
                    LC_CurveJetBounds atStart;
                    LC_CurveJetBounds startLimit;
                    LC_CurveJetBounds atEnd;
                    LC_CurveJetBounds limit;
                    REQUIRE((offset ? frame->boundOffsetJet(0.0, 0.0, atStart) :
                                      frame->boundSourceJet(0.0, 0.0, atStart)));
                    REQUIRE((offset ? frame->boundOffsetJet(0.0, after, startLimit) :
                                      frame->boundSourceJet(0.0, after, startLimit)));
                    REQUIRE((offset ? frame->boundOffsetJet(end, end, atEnd) :
                                      frame->boundSourceJet(end, end, atEnd)));
                    REQUIRE((offset ? frame->boundOffsetJet(before, end, limit) :
                                      frame->boundSourceJet(before, end, limit)));
                    const QuadJet canonical = referenceOracle(data, *frame, delta, end, offset);
                    const QuadJet continuous = referenceOracle(data, *frame, delta, end, offset, false);
                    const QuadJet first = referenceOracle(data, *frame, delta, 0.0, offset);
                    checkEnclosure(atStart, first);
                    checkEnclosure(startLimit, first);
                    checkEnclosure(startLimit, referenceOracle(data, *frame, delta, after, offset, false));
                    checkEnclosure(atEnd, canonical);
                    checkEnclosure(atEnd, continuous);
                    checkEnclosure(limit, continuous);
                    checkEnclosure(limit, referenceOracle(data, *frame, delta, before, offset, false));
                    for (std::size_t k = 0; k < canonical.size(); ++k) {
                        CHECK(abs(canonical[k] - continuous[k]) < Quad("1e-29"));
                    }
                    if (frame->sourceSweep().whole) {
                        for (std::size_t k = 0; k < first.size(); ++k) {
                            CHECK(abs(first[k] - continuous[k]) < Quad("1e-29"));
                        }
                        LC_CurveJet startJet;
                        LC_CurveJet endJet;
                        REQUIRE((offset ? frame->offsetJet(0.0, startJet) : frame->sourceJet(0.0, startJet)));
                        REQUIRE((offset ? frame->offsetJet(end, endJet) : frame->sourceJet(end, endJet)));
                        checkSameJet(startJet, endJet);
                    }
                }
            }
        }
    }
}

TEST_CASE("Exact reference versus unit-rate geometry has an outward Lipschitz discrepancy bound",
          "[lc-offsetcurve][geometry][reference-rate]") {
    for (const auto& data : rateSources()) {
        for (const double delta : {-25.0, 0.0, 20.0}) {
            CAPTURE(data.angle1, data.angle2, data.reversed, delta);
            const auto frame = geo::ReferenceFrame::create(data, delta);
            REQUIRE(frame);
            const LC_Interval mx = LC_Interval::point(data.majorP.x) / LC_Interval::point(frame->scale());
            const LC_Interval my = LC_Interval::point(data.majorP.y) / LC_Interval::point(frame->scale());
            const LC_Interval axis = sqrt(sqr(mx) + sqr(my));
            const LC_Interval d = LC_Interval::point(std::abs(delta)) / LC_Interval::point(frame->scale());
            const LC_Interval lipschitz = axis + d / LC_Interval::point(data.ratio);
            const LC_Interval difference = frame->traversalRate() - LC_Interval::point(1.0);
            const double rateError = std::max(std::abs(difference.lo()), std::abs(difference.hi()));
            // |Q'_eta| <= a + |delta|/ratio; integrate over at most T*|gamma-1|.
            const LC_Interval discrepancy = lipschitz * LC_Interval::point(frame->parameterEnd()) *
                LC_Interval::point(rateError);
            REQUIRE(std::isfinite(discrepancy.hi()));
            CHECK(discrepancy.hi() < 1e-12);
            auto localData = data;
            localData.center = RS_Vector{0.0, 0.0};
            localData.majorP = RS_Vector{data.majorP.x / frame->scale(), data.majorP.y / frame->scale()};
            for (int k = 0; k <= 32; ++k) {
                const double t = frame->parameterEnd() * (static_cast<double>(k) / 32.0);
                const QuadJet exact = referenceOracle(data, *frame, delta, t, true, false);
                const QuadJet unit = referenceOracle(data, *frame, delta, t, true, false, true);
                const Quad dx = exact[0] - unit[0];
                const Quad dy = exact[1] - unit[1];
                CHECK(sqrt(dx * dx + dy * dy) <= Quad(discrepancy.hi()));
                const double angle = frame->sourceSweep().start + (data.reversed ? -t : t);
                const RS_Vector old = geo::exactOffsetPoint(localData, angle, delta / frame->scale());
                REQUIRE(geo::isFinite2D(old));
                const Quad errorX = Quad(old.x) - unit[0];
                const Quad errorY = Quad(old.y) - unit[1];
                // Empirical libm regression only: this is NOT part of the certified bound above.
                const Quad floatingError = sqrt(errorX * errorX + errorY * errorY);
                CHECK(floatingError < Quad(64.0 * std::numeric_limits<double>::epsilon() * lipschitz.hi()));
                const Quad actualX = Quad(old.x) - exact[0];
                const Quad actualY = Quad(old.y) - exact[1];
                CHECK(sqrt(actualX * actualX + actualY * actualY) <= Quad(discrepancy.hi()) + floatingError);
            }
        }
    }
}

TEST_CASE("Invalid exact-sweep queries clear angle and jet outputs",
          "[lc-offsetcurve][geometry][reference-rate]") {
    const auto frame = geo::ReferenceFrame::create(basis(10.0, 0.5, 6.0, 0.2), 1.0);
    REQUIRE(frame);
    const double end = frame->parameterEnd();
    for (const auto range : std::array<std::array<double, 2>, 7>{{
             {{-1.0, 0.0}}, {{0.0, std::nextafter(end, std::numeric_limits<double>::infinity())}},
             {{end, 0.0}}, {{0.0, std::numeric_limits<double>::infinity()}},
             {{std::numeric_limits<double>::quiet_NaN(), 0.0}},
             {{0.0, std::numeric_limits<double>::quiet_NaN()}},
             {{-std::numeric_limits<double>::infinity(), 0.0}}}}) {
        LC_Interval angle = LC_Interval::point(123.0);
        CHECK_FALSE(frame->boundUnwrappedAngle(range[0], range[1], angle));
        CHECK_FALSE(angle.isValid());
        LC_CurveJetBounds bounds;
        REQUIRE(frame->boundSourceJet(0.0, 0.0, bounds));
        CHECK_FALSE(frame->boundSourceJet(range[0], range[1], bounds));
        checkCleared(bounds);
        REQUIRE(frame->boundOffsetJet(0.0, 0.0, bounds));
        CHECK_FALSE(frame->boundOffsetJet(range[0], range[1], bounds));
        checkCleared(bounds);
    }
    CHECK_FALSE(geo::ReferenceFrame::create(basis(10.0, 0.5, 0.0, 0.5 * RS_TOLERANCE_ANGLE), 0.0));
    CHECK_FALSE(geo::ReferenceFrame::create(basis(10.0, 0.5, 0.0, 2.0 * M_PI + 1e-6), 0.0));
    const auto collapsed = geo::ReferenceFrame::create(basis(100.0, 1.0), -100.0);
    REQUIRE(collapsed);
    LC_CurveJetBounds bounds;
    REQUIRE(collapsed->boundOffsetJet(0.0, collapsed->parameterEnd(), bounds));
    for (const LC_Interval value : {bounds.x, bounds.y, bounds.dx, bounds.dy, bounds.ddx, bounds.ddy,
                                    bounds.speedSquaredProduct, bounds.crossProduct}) {
        CHECK(value.containsZero());
    }
}

TEST_CASE("Shared reference budgets consume exact allowances once and latch every refusal",
          "[lc-offsetcurve][geometry][reference-frame]") {
    static_assert(!std::is_copy_constructible_v<geo::WorkBudget>);
    static_assert(!std::is_copy_assignable_v<geo::WorkBudget>);
    const LC_OffsetCheckLimits limits{3, 5, 7, 2};
    for (int resource = 0; resource < 4; ++resource) {
        CAPTURE(resource);
        geo::WorkBudget budget{limits};
        CHECK(budget.status() == geo::BudgetStatus::Ok);
        REQUIRE(budget.checkDepth(0));
        REQUIRE(budget.consumePieces(1));
        REQUIRE(budget.consumeVertices(2));
        REQUIRE(budget.consumePairs(3));
        REQUIRE(budget.checkDepth(1));
        CHECK(budget.remainingPieces() == 2);
        CHECK(budget.remainingVertices() == 3);
        CHECK(budget.remainingPairs() == 4);
        REQUIRE(budget.consumePieces(2));
        REQUIRE(budget.consumeVertices(3));
        REQUIRE(budget.consumePairs(4));
        REQUIRE(budget.checkDepth(2));
        REQUIRE(budget.consumePairs(0));
        CHECK(budget.remainingPieces() == 0);
        CHECK(budget.remainingVertices() == 0);
        CHECK(budget.remainingPairs() == 0);
        const bool accepted = resource == 0 ? budget.consumePieces(1) : resource == 1 ? budget.consumeVertices(1) :
            resource == 2 ? budget.consumePairs(1) : budget.checkDepth(3);
        CHECK_FALSE(accepted);
        CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
        CHECK(budget.consumed().cacheSpans == 3);
        CHECK(budget.consumed().vertices == 5);
        CHECK(budget.consumed().distancePairs == 7);
        CHECK(budget.consumed().deepest == 2);
        CHECK_FALSE(budget.consumePieces(0));
        CHECK_FALSE(budget.consumeVertices(0));
        CHECK_FALSE(budget.consumePairs(0));
        CHECK_FALSE(budget.checkDepth(0));
    }
    geo::WorkBudget oneLess{LC_OffsetCheckLimits{2, 4, 6, 1}};
    REQUIRE(oneLess.consumeVertices(3));
    CHECK_FALSE(oneLess.consumeVertices(2));
    CHECK(oneLess.consumed().vertices == 3);
    CHECK(oneLess.consumed().cacheSpans == 0);
    CHECK(oneLess.consumed().distancePairs == 0);
    CHECK(oneLess.remainingPieces() == 0);
    CHECK(oneLess.remainingVertices() == 0);
    CHECK(oneLess.remainingPairs() == 0);
    CHECK_FALSE(oneLess.consumePairs(1));
    CHECK(oneLess.consumed().distancePairs == 0);
    for (int resource = 0; resource < 3; ++resource) {
        geo::WorkBudget shortBudget{LC_OffsetCheckLimits{2, 4, 6, 1}};
        const bool accepted = resource == 0 ? shortBudget.consumePieces(3) : resource == 1 ?
            shortBudget.consumeVertices(5) : shortBudget.consumePairs(7);
        CHECK_FALSE(accepted);
        CHECK(shortBudget.status() == geo::BudgetStatus::LimitExceeded);
        CHECK(shortBudget.consumed().cacheSpans == 0);
        CHECK(shortBudget.consumed().vertices == 0);
        CHECK(shortBudget.consumed().distancePairs == 0);
    }
}

TEST_CASE("Shared reference budgets reject zero limits and cannot overflow counters",
          "[lc-offsetcurve][geometry][reference-frame]") {
    const std::array<LC_OffsetCheckLimits, 4> zeroLimits{{{0, 1, 1, 1}, {1, 0, 1, 1}, {1, 1, 0, 1}, {1, 1, 1, 0}}};
    for (const LC_OffsetCheckLimits& limits : zeroLimits) {
        geo::WorkBudget invalid{limits};
        CHECK(invalid.status() == geo::BudgetStatus::InvalidInput);
        CHECK_FALSE(invalid.consumePieces(0));
        CHECK_FALSE(invalid.consumeVertices(0));
        CHECK_FALSE(invalid.consumePairs(0));
        CHECK_FALSE(invalid.checkDepth(0));
        CHECK(invalid.consumed().cacheSpans == 0);
        CHECK(invalid.consumed().vertices == 0);
        CHECK(invalid.consumed().distancePairs == 0);
        CHECK(invalid.consumed().deepest == 0);
        CHECK(invalid.remainingPieces() == 0);
        CHECK(invalid.remainingVertices() == 0);
        CHECK(invalid.remainingPairs() == 0);
    }
    const auto maximum = std::numeric_limits<std::size_t>::max();
    for (int resource = 0; resource < 3; ++resource) {
        geo::WorkBudget budget{LC_OffsetCheckLimits{maximum, maximum, maximum, std::numeric_limits<unsigned>::max()}};
        REQUIRE(budget.consumePieces(maximum - 1));
        REQUIRE(budget.consumeVertices(maximum - 1));
        REQUIRE(budget.consumePairs(maximum - 1));
        REQUIRE(budget.checkDepth(std::numeric_limits<unsigned>::max()));
        const bool accepted = resource == 0 ? budget.consumePieces(2) : resource == 1 ? budget.consumeVertices(2) :
            budget.consumePairs(2);
        CHECK_FALSE(accepted);
        CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
        CHECK(budget.consumed().cacheSpans == maximum - 1);
        CHECK(budget.consumed().vertices == maximum - 1);
        CHECK(budget.consumed().distancePairs == maximum - 1);
        CHECK_FALSE(budget.consumeVertices(1));
    }
    geo::WorkBudget exact{LC_OffsetCheckLimits{maximum, maximum, maximum, 1}};
    REQUIRE(exact.consumePieces(maximum));
    REQUIRE(exact.consumeVertices(maximum));
    REQUIRE(exact.consumePairs(maximum));
    CHECK(exact.consumed().cacheSpans == maximum);
    CHECK(exact.consumed().vertices == maximum);
    CHECK(exact.consumed().distancePairs == maximum);
    CHECK_FALSE(exact.consumePairs(1));
    CHECK(exact.consumed().distancePairs == maximum);
}

TEST_CASE("shared work budget preserves sticky refusal",
          "[lc-offsetcurve][geometry][cache-budget-accounting][budget-core]") {
    const geo::CheckWork spent{2, 3, 5, 2, 7};
    const geo::CheckWork delta{11, 13, 17, 5, 19};
    const geo::CheckWork total{13, 16, 22, 5, 26};
    const LC_OffsetCheckLimits limits{total.cacheSpans, total.vertices, total.distancePairs,
                                    total.deepest, total.orderingComparisons};
    const auto preSpend = [&](geo::WorkBudget& budget) {
        REQUIRE(budget.consumePieces(spent.cacheSpans));
        REQUIRE(budget.consumeVertices(spent.vertices));
        REQUIRE(budget.consumePairs(spent.distancePairs));
        REQUIRE(budget.checkDepth(spent.deepest));
        REQUIRE(budget.consumeOrderingComparisons(spent.orderingComparisons));
        checkWork(budget.consumed(), spent);
    };

    SECTION("complete adoption reaches every exact cap from pre-spent state") {
        geo::WorkBudget budget{limits};
        preSpend(budget);
        CHECK(budget.remainingPieces() == delta.cacheSpans);
        CHECK(budget.remainingVertices() == delta.vertices);
        CHECK(budget.remainingPairs() == delta.distancePairs);
        CHECK(budget.remainingOrderingComparisons() == delta.orderingComparisons);
        REQUIRE(budget.adoptWork(delta));
        CHECK(budget.status() == geo::BudgetStatus::Ok);
        checkWork(budget.consumed(), total);
        CHECK(budget.remainingPieces() == 0);
        CHECK(budget.remainingVertices() == 0);
        CHECK(budget.remainingPairs() == 0);
        CHECK(budget.remainingOrderingComparisons() == 0);
        REQUIRE(budget.adoptWork({}));
        REQUIRE(budget.adoptWork({0, 0, 0, 1, 0}));
        REQUIRE(budget.checkDepth(limits.maxDepth));
        REQUIRE(budget.checkDepth(0));
        checkWork(budget.consumed(), total);
    }

    SECTION("each isolated one-short additive cap refuses the entire delta") {
        for (int resource = 0; resource < 4; ++resource) {
            CAPTURE(resource);
            auto shortLimits = limits;
            if (resource == 0) { --shortLimits.maxCacheSpans; }
            else if (resource == 1) { --shortLimits.maxVertices; }
            else if (resource == 2) { --shortLimits.maxDistancePairs; }
            else { --shortLimits.maxOrderingComparisons; }
            geo::WorkBudget budget{shortLimits};
            preSpend(budget);
            CHECK_FALSE(budget.adoptWork(delta));
            CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
            checkWork(budget.consumed(), spent);
            CHECK(budget.remainingPieces() == 0);
            CHECK(budget.remainingVertices() == 0);
            CHECK(budget.remainingPairs() == 0);
            CHECK(budget.remainingOrderingComparisons() == 0);
            CHECK_FALSE(budget.adoptWork({}));
            checkWork(budget.consumed(), spent);
            CHECK_FALSE(budget.adoptWork(delta));
            checkWork(budget.consumed(), spent);
        }
    }

    SECTION("over-depth adoption and direct depth refusal preserve every counter") {
        auto shortLimits = limits;
        shortLimits.maxDepth = delta.deepest - 1;
        for (const bool adopt : {false, true}) {
            CAPTURE(adopt);
            geo::WorkBudget budget{shortLimits};
            preSpend(budget);
            REQUIRE(budget.checkDepth(shortLimits.maxDepth - 1));
            REQUIRE(budget.checkDepth(shortLimits.maxDepth));
            const auto before = budget.consumed();
            const bool accepted = adopt ? budget.adoptWork(delta) : budget.checkDepth(delta.deepest);
            CHECK_FALSE(accepted);
            CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
            checkWork(budget.consumed(), before);
            CHECK_FALSE(budget.checkDepth(0));
            CHECK_FALSE(budget.adoptWork({}));
            checkWork(budget.consumed(), before);
        }
    }

    SECTION("each additive dimension rejects size_t overflow without partial debit") {
        const auto maximum = std::numeric_limits<std::size_t>::max();
        const auto maximumDepth = std::numeric_limits<unsigned>::max();
        const LC_OffsetCheckLimits large{maximum, maximum, maximum, maximumDepth, maximum};
        const geo::CheckWork nearLimit{maximum - 1, maximum - 1, maximum - 1, 2, maximum - 1};
        const std::array<std::size_t geo::CheckWork::*, 4> counters{{
            &geo::CheckWork::cacheSpans, &geo::CheckWork::vertices,
            &geo::CheckWork::distancePairs, &geo::CheckWork::orderingComparisons}};
        const std::array<bool (geo::WorkBudget::*)(std::size_t), 4> admissions{{
            &geo::WorkBudget::consumePieces, &geo::WorkBudget::consumeVertices,
            &geo::WorkBudget::consumePairs, &geo::WorkBudget::consumeOrderingComparisons}};
        for (std::size_t resource = 0; resource < counters.size(); ++resource) {
            for (const bool adopt : {false, true}) {
                CAPTURE(resource, adopt);
                geo::WorkBudget budget{large};
                REQUIRE(budget.adoptWork(nearLimit));
                auto overflow = geo::CheckWork{1, 1, 1, 3, 1};
                overflow.*counters[resource] = 2;
                const bool accepted = adopt ? budget.adoptWork(overflow) : (budget.*admissions[resource])(2);
                CHECK_FALSE(accepted);
                CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
                checkWork(budget.consumed(), nearLimit);
                CHECK_FALSE(budget.adoptWork({}));
                checkWork(budget.consumed(), nearLimit);
            }
        }
        geo::WorkBudget exact{large};
        REQUIRE(exact.adoptWork(nearLimit));
        REQUIRE(exact.adoptWork({1, 1, 1, maximumDepth, 1}));
        const geo::CheckWork atLimit{maximum, maximum, maximum, maximumDepth, maximum};
        checkWork(exact.consumed(), atLimit);
        CHECK(exact.remainingPieces() == 0);
        CHECK(exact.remainingVertices() == 0);
        CHECK(exact.remainingPairs() == 0);
        CHECK(exact.remainingOrderingComparisons() == 0);
        REQUIRE(exact.adoptWork({}));
        REQUIRE(exact.checkDepth(maximumDepth));
        REQUIRE(exact.checkDepth(0));
        checkWork(exact.consumed(), atLimit);
    }

    SECTION("ordering comparisons and geometric pairs have independent allowances") {
        for (const bool orderingFirst : {false, true}) {
            CAPTURE(orderingFirst);
            geo::WorkBudget budget{LC_OffsetCheckLimits{3, 5, 7, 2, 11}};
            if (orderingFirst) {
                REQUIRE(budget.consumeOrderingComparisons(11));
                CHECK(budget.remainingPairs() == 7);
                CHECK(budget.consumed().distancePairs == 0);
                REQUIRE(budget.consumePairs(7));
            } else {
                REQUIRE(budget.consumePairs(7));
                CHECK(budget.remainingOrderingComparisons() == 11);
                CHECK(budget.consumed().orderingComparisons == 0);
                REQUIRE(budget.consumeOrderingComparisons(11));
            }
            const geo::CheckWork expected{0, 0, 7, 0, 11};
            checkWork(budget.consumed(), expected);
            CHECK(budget.remainingPairs() == 0);
            CHECK(budget.remainingOrderingComparisons() == 0);
            CHECK(budget.remainingPieces() == 3);
            CHECK(budget.remainingVertices() == 5);
            const bool accepted = orderingFirst ? budget.consumePairs(1) : budget.consumeOrderingComparisons(1);
            CHECK_FALSE(accepted);
            CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
            checkWork(budget.consumed(), expected);
        }
    }

    SECTION("legacy four-field aggregates keep their meanings and ordering defaults") {
        static_assert(std::is_aggregate_v<LC_OffsetCheckLimits>);
        static_assert(std::is_aggregate_v<geo::CheckWork>);
        const LC_OffsetCheckLimits legacyLimits{3, 5, 7, 2};
        CHECK(legacyLimits.maxCacheSpans == 3);
        CHECK(legacyLimits.maxVertices == 5);
        CHECK(legacyLimits.maxDistancePairs == 7);
        CHECK(legacyLimits.maxDepth == 2);
        CHECK(legacyLimits.maxOrderingComparisons == (std::size_t{1} << 20));
        const geo::CheckWork legacyWork{1, 2, 3, 2};
        checkWork(legacyWork, geo::CheckWork{1, 2, 3, 2, 0});
        geo::WorkBudget budget{legacyLimits};
        REQUIRE(budget.adoptWork(legacyWork));
        CHECK(budget.depthLimit() == 2);
        CHECK(budget.remainingOrderingComparisons() == (std::size_t{1} << 20));
        REQUIRE(budget.consumeOrderingComparisons(std::size_t{1} << 20));
        checkWork(budget.consumed(), geo::CheckWork{1, 2, 3, 2, std::size_t{1} << 20});
    }

    SECTION("adoption can alias consumed work on both success and refusal") {
        geo::WorkBudget budget{LC_OffsetCheckLimits{8, 12, 20, 7, 43}};
        REQUIRE(budget.adoptWork({2, 3, 5, 7, 11}));
        const auto& alias = budget.consumed();
        REQUIRE(budget.adoptWork(alias));
        const geo::CheckWork doubled{4, 6, 10, 7, 22};
        checkWork(alias, doubled);
        CHECK_FALSE(budget.adoptWork(alias));
        CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
        checkWork(alias, doubled);
        CHECK_FALSE(budget.adoptWork(alias));
        checkWork(budget.consumed(), doubled);
    }
}

TEST_CASE("work budget terminal latches preserve counters",
          "[lc-offsetcurve][geometry][cache-budget-accounting][budget-core]") {
    const auto checkLatched = [](const geo::WorkBudget& budget, const geo::BudgetStatus status,
                                const geo::CheckWork& before) {
        CHECK(budget.status() == status);
        checkWork(budget.consumed(), before);
        CHECK(budget.remainingPieces() == 0);
        CHECK(budget.remainingVertices() == 0);
        CHECK(budget.remainingPairs() == 0);
        CHECK(budget.remainingOrderingComparisons() == 0);
    };
    const auto retryLatched = [&](geo::WorkBudget& budget, const geo::BudgetStatus status,
                                  const geo::CheckWork& before) {
        for (const auto count : {std::size_t{0}, std::size_t{1}, std::numeric_limits<std::size_t>::max()}) {
            CAPTURE(count);
            CHECK_FALSE(budget.consumePieces(count));
            checkLatched(budget, status, before);
            CHECK_FALSE(budget.consumeVertices(count));
            checkLatched(budget, status, before);
            CHECK_FALSE(budget.consumePairs(count));
            checkLatched(budget, status, before);
            CHECK_FALSE(budget.consumeOrderingComparisons(count));
            checkLatched(budget, status, before);
        }
        for (const unsigned depth : {0u, 1u, std::numeric_limits<unsigned>::max()}) {
            CHECK_FALSE(budget.checkDepth(depth));
            checkLatched(budget, status, before);
        }
        CHECK_FALSE(budget.adoptWork({}));
        checkLatched(budget, status, before);
        CHECK_FALSE(budget.adoptWork({1, 1, 1, 1, 1}));
        checkLatched(budget, status, before);
        CHECK_FALSE(budget.adoptWork(budget.consumed()));
        checkLatched(budget, status, before);
    };

    SECTION("the first explicit terminal reason wins in either latch order") {
        for (const bool invalidFirst : {false, true}) {
            for (const bool preSpent : {false, true}) {
                CAPTURE(invalidFirst, preSpent);
                geo::WorkBudget budget{LC_OffsetCheckLimits{13, 17, 19, 5, 23}};
                if (preSpent) { REQUIRE(budget.adoptWork({2, 3, 5, 2, 7})); }
                const auto before = budget.consumed();
                const auto status = invalidFirst ? geo::BudgetStatus::InvalidInput : geo::BudgetStatus::LimitExceeded;
                if (invalidFirst) { budget.latchInvalidInput(); }
                else { budget.latchLimitExceeded(); }
                checkLatched(budget, status, before);
                for (int repeat = 0; repeat < 2; ++repeat) {
                    budget.latchInvalidInput();
                    checkLatched(budget, status, before);
                    budget.latchLimitExceeded();
                    checkLatched(budget, status, before);
                }
                retryLatched(budget, status, before);
            }
        }
    }

    SECTION("every zero constructor limit starts with sticky invalid input and no work") {
        const std::array<LC_OffsetCheckLimits, 5> invalidLimits{{
            {0, 1, 1, 1, 1}, {1, 0, 1, 1, 1}, {1, 1, 0, 1, 1},
            {1, 1, 1, 0, 1}, {1, 1, 1, 1, 0}}};
        for (const auto& limits : invalidLimits) {
            CAPTURE(limits.maxCacheSpans, limits.maxVertices, limits.maxDistancePairs,
                    limits.maxDepth, limits.maxOrderingComparisons);
            geo::WorkBudget budget{limits};
            checkLatched(budget, geo::BudgetStatus::InvalidInput, {});
            budget.latchLimitExceeded();
            checkLatched(budget, geo::BudgetStatus::InvalidInput, {});
            budget.latchInvalidInput();
            checkLatched(budget, geo::BudgetStatus::InvalidInput, {});
            retryLatched(budget, geo::BudgetStatus::InvalidInput, {});
        }
    }

    SECTION("admission refusals cannot be replaced by invalid input or refund admitted work") {
        const LC_OffsetCheckLimits limits{3, 5, 7, 2, 11};
        const geo::CheckWork spent{3, 5, 7, 2, 11};
        for (int resource = 0; resource < 6; ++resource) {
            CAPTURE(resource);
            geo::WorkBudget budget{limits};
            REQUIRE(budget.adoptWork(spent));
            const bool accepted = resource == 0 ? budget.consumePieces(1) :
                resource == 1 ? budget.consumeVertices(1) : resource == 2 ? budget.consumePairs(1) :
                resource == 3 ? budget.consumeOrderingComparisons(1) : resource == 4 ? budget.checkDepth(3) :
                budget.adoptWork({1, 1, 1, 3, 1});
            CHECK_FALSE(accepted);
            checkLatched(budget, geo::BudgetStatus::LimitExceeded, spent);
            budget.latchInvalidInput();
            checkLatched(budget, geo::BudgetStatus::LimitExceeded, spent);
            budget.latchLimitExceeded();
            checkLatched(budget, geo::BudgetStatus::LimitExceeded, spent);
            retryLatched(budget, geo::BudgetStatus::LimitExceeded, spent);
        }
    }
}

TEST_CASE("axis inventory ordering comparisons are separately budgeted",
          "[lc-offsetcurve][geometry][cache-budget-accounting][reference-accounting]") {
    for (const bool reversed : {false, true}) {
        // Whole sources start at M_PI_4, not an axis: four maps (six comparisons
        // each), then three ascending or six descending insertion predicates.
        const std::size_t expected = 24 + (reversed ? 6 : 3);
        for (const bool prespent : {false, true}) {
            for (const bool shortCap : {false, true}) {
                CAPTURE(reversed, prespent, shortCap);
                LC_OffsetCheckLimits limits;
                limits.maxOrderingComparisons = expected + (prespent ? 7 : 0) - shortCap;
                geo::WorkBudget budget{limits};
                if (prespent) { REQUIRE(budget.consumeOrderingComparisons(7)); }
                const auto result = geo::analyseCritical(basis(100, .5, 0, 0, reversed), 1, budget);
                CHECK(result.status == (shortCap ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                CHECK(bool(result.adapter) == !shortCap);
                CHECK(result.work.orderingComparisons == limits.maxOrderingComparisons);
                checkWork(result.work, budget.consumed());
                if (result.adapter) { checkCriticalCoverage(*result.adapter); }
                else {
                    const auto stopped = budget.consumed();
                    CHECK(geo::analyseCritical(basis(100, .5), 1, budget).status == LC_IntersectionStatus::LimitExceeded);
                    checkWork(budget.consumed(), stopped);
                }
            }
        }
    }
    geo::WorkBudget noOrdering{LC_OffsetCheckLimits{4096, 65536, 1u << 20, 20, 1}};
    const auto empty = geo::analyseCritical(basis(100, .5, .01, .05), 1, noOrdering);
    REQUIRE(empty.status == LC_IntersectionStatus::Ok);
    CHECK(empty.work.orderingComparisons == 0); // No axis or occurrence to order/map.
}

TEST_CASE("critical occurrence ordering comparisons are separately budgeted",
          "[lc-offsetcurve][geometry][cache-budget-accounting][reference-accounting]") {
    for (const bool reversed : {false, true}) {
        // Axis work as A05; four cusp maps cost 24, then three/six insertion predicates.
        const std::size_t expected = 24 + (reversed ? 6 : 3) + 24 + (reversed ? 6 : 3);
        for (const bool retained : {false, true}) {
            for (const bool shortCap : {false, true}) {
                CAPTURE(reversed, retained, shortCap);
                LC_OffsetCheckLimits limits;
                // Each retained occurrence adds its six-comparison map and two six-comparison image products.
                limits.maxOrderingComparisons = expected + (retained ? 72 : 0) - shortCap;
                geo::WorkBudget budget{limits};
                const auto source = basis(100, .5, 0, 0, reversed);
                if (retained) {
                    auto result = geo::analyseCriticalRetained(source, -30, budget);
                    CHECK(result.status == (shortCap ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                    CHECK(bool(result.adapter) == !shortCap); CHECK(bool(result.refinement) == !shortCap);
                    if (result.adapter) { CHECK(result.adapter->criticalOccurrences().size() == 4); checkCriticalCoverage(*result.adapter); }
                } else {
                    const auto result = geo::analyseCritical(source, -30, budget);
                    CHECK(result.status == (shortCap ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                    CHECK(bool(result.adapter) == !shortCap);
                    if (result.adapter) { CHECK(result.adapter->criticalOccurrences().size() == 4); checkCriticalCoverage(*result.adapter); }
                }
                CHECK(budget.consumed().orderingComparisons == limits.maxOrderingComparisons);
                if (shortCap) {
                    const auto stopped = budget.consumed();
                    CHECK(geo::analyseCriticalRetained(source, -30, budget).status == LC_IntersectionStatus::LimitExceeded);
                    checkWork(budget.consumed(), stopped);
                }
            }
        }
    }
    for (const bool prespent : {false, true}) {
        for (const bool shortCap : {false, true}) {
            LC_OffsetCheckLimits limits;
            // Forward issuance: 54 for the inventory + 4*(6 map + 12 image).
            // A compound contraction stages all four images with the same 18 predicates apiece.
            limits.maxOrderingComparisons = 54 + 72 + 72 + (prespent ? 7 : 0) - shortCap;
            geo::WorkBudget budget{limits};
            if (prespent) { REQUIRE(budget.consumeOrderingComparisons(7)); }
            auto query = geo::analyseCriticalRetained(basis(100, .5), -30, budget);
            REQUIRE(query.status == LC_IntersectionStatus::Ok);
            const auto handle = query.refinement->occurrenceHandle(0);
            const auto original = *query.refinement->snapshot(handle);
            const auto refined = query.refinement->contract(handle, budget);
            CHECK(refined.status == (shortCap ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(bool(refined.snapshot) == !shortCap);
            CHECK(refined.entered.orderingComparisons == 72 - shortCap);
            CHECK(refined.work.orderingComparisons == limits.maxOrderingComparisons);
            if (shortCap) {
                const auto unchanged = *query.refinement->snapshot(handle);
                CHECK(unchanged.occurrence.parameter.lo() == original.occurrence.parameter.lo());
                CHECK(unchanged.occurrence.parameter.hi() == original.occurrence.parameter.hi());
                const auto stopped = budget.consumed();
                CHECK(query.refinement->contract(handle, budget).status == LC_IntersectionStatus::LimitExceeded);
                checkWork(budget.consumed(), stopped);
            }
        }
    }
}

TEST_CASE("critical fixed scans charge before iteration",
          "[lc-offsetcurve][geometry][cache-budget-accounting][reference-accounting]") {
    const auto source = basis(100, .5);
    for (std::size_t visits = 0; visits < 21; ++visits) {
        CAPTURE(visits);
        LC_OffsetCheckLimits limits;
        limits.maxDistancePairs = 1 + visits; // Classify/frame root, then indices -8 through 12.
        geo::WorkBudget budget{limits};
        const auto result = geo::analyseCritical(source, 1, budget);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.adapter);
        CHECK(result.work.distancePairs == limits.maxDistancePairs);
        const auto accepted = visits < 10 ? 0 : std::min<std::size_t>(4, visits - 9);
        CHECK(result.work.vertices == 1 + accepted);
        CHECK(result.work.orderingComparisons == 6 * accepted);
        const auto stopped = budget.consumed();
        CHECK(geo::analyseCritical(source, 1, budget).status == LC_IntersectionStatus::LimitExceeded);
        checkWork(budget.consumed(), stopped);
    }
    for (std::size_t adjacent = 0; adjacent <= 3; ++adjacent) {
        CAPTURE(adjacent);
        LC_OffsetCheckLimits limits;
        limits.maxDistancePairs = 1 + 21 + adjacent;
        geo::WorkBudget budget{limits};
        const auto result = geo::analyseCritical(source, 1, budget);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.adapter);
        CHECK(result.work.distancePairs == limits.maxDistancePairs);
        CHECK(result.work.vertices == 5); CHECK(result.work.orderingComparisons == 27);
    }
    for (std::size_t visits = 0; visits < 4; ++visits) {
        CAPTURE(visits);
        LC_OffsetCheckLimits limits;
        limits.maxDistancePairs = 1 + 21 + 3 + visits;
        geo::WorkBudget budget{limits};
        const auto result = geo::analyseCritical(source, -25, budget); // Exact minimum stationary threshold.
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.adapter);
        CHECK(result.work.distancePairs == limits.maxDistancePairs);
        CHECK(result.work.vertices == 5 + visits / 2);
        CHECK(result.work.orderingComparisons == 27);
    }
}

TEST_CASE("geometry root and retained-record capacity checks precede debit",
          "[lc-offsetcurve][geometry][cache-budget-accounting][reference-accounting]") {
    const auto source = basis(100, .5);
    SECTION("either exhausted root dimension refuses both debits before classification") {
        for (const bool vertices : {false, true}) {
            for (const bool retained : {false, true}) {
                LC_OffsetCheckLimits limits{2, 3, 5, 20};
                geo::WorkBudget budget{limits};
                REQUIRE(budget.consumePieces(1)); REQUIRE(budget.checkDepth(7));
                REQUIRE(budget.consumeVertices(vertices ? 3 : 2));
                REQUIRE(budget.consumePairs(vertices ? 4 : 5));
                const auto before = budget.consumed();
                if (retained) {
                    const auto result = geo::analyseCriticalRetained(source, -30, budget);
                    CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
                    CHECK_FALSE(result.adapter); CHECK_FALSE(result.refinement);
                } else {
                    const auto result = geo::analyseCritical(source, -30, budget);
                    CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.adapter);
                }
                checkWork(budget.consumed(), before);
            }
        }
    }
    SECTION("retained records are preflighted and published as one complete inventory") {
        geo::WorkBudget legacyBudget;
        const auto legacy = geo::analyseCritical(source, -30, legacyBudget);
        REQUIRE(legacy.status == LC_IntersectionStatus::Ok);
        const auto count = legacy.adapter->criticalOccurrences().size(); REQUIRE(count == 4);
        // Three metadata records, one canonical state, one issuer, and all occurrence records.
        const auto extra = 3 + 1 + 1 + count;
        for (const bool oneShort : {false, true}) {
            LC_OffsetCheckLimits limits;
            limits.maxVertices = legacy.work.vertices + extra - oneShort;
            geo::WorkBudget budget{limits};
            const auto result = geo::analyseCriticalRetained(source, -30, budget);
            CHECK(result.status == (oneShort ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(bool(result.adapter) == !oneShort); CHECK(bool(result.refinement) == !oneShort);
            CHECK(result.work.vertices == legacy.work.vertices + (oneShort ? 0 : extra));
            if (oneShort) { checkWork(result.work, legacy.work); }
        }
    }
    SECTION("staged contraction capacity is prepared before its complete record debit") {
        geo::WorkBudget measured;
        const auto issued = geo::analyseCriticalRetained(source, -30, measured);
        REQUIRE(issued.status == LC_IntersectionStatus::Ok);
        const auto count = issued.refinement->occurrenceCount();
        for (const bool oneShort : {false, true}) {
            LC_OffsetCheckLimits limits;
            limits.maxVertices = issued.work.vertices + 1 + count - oneShort;
            geo::WorkBudget budget{limits};
            auto query = geo::analyseCriticalRetained(source, -30, budget);
            REQUIRE(query.status == LC_IntersectionStatus::Ok);
            const auto handle = query.refinement->occurrenceHandle(0);
            const auto original = *query.refinement->snapshot(handle);
            const auto result = query.refinement->contract(handle, budget);
            CHECK(result.status == (oneShort ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(bool(result.snapshot) == !oneShort);
            CHECK(result.work.vertices == issued.work.vertices + 1 + (oneShort ? 0 : count));
            if (oneShort) {
                const auto unchanged = *query.refinement->snapshot(handle);
                CHECK(unchanged.occurrence.parameter.lo() == original.occurrence.parameter.lo());
                CHECK(unchanged.occurrence.parameter.hi() == original.occurrence.parameter.hi());
                const auto stopped = budget.consumed();
                CHECK(query.refinement->contract(handle, budget).status == LC_IntersectionStatus::LimitExceeded);
                checkWork(budget.consumed(), stopped);
            }
        }
    }
    SECTION("one-shot solver handoff adopts the actual complete delta exactly once on refusal") {
        const auto circle = basis(10, 1);
        const double tolerance = std::ldexp(1.0, -10);
        const auto queryCore = [&](geo::WorkBudget& ledger) {
            auto prepared = geo::prepareReferenceContactProviders(circle, 1, ledger);
            REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
            REQUIRE(ledger.consumePairs(1)); // Local-tolerance conversion in the production handoff.
            LC_IntersectionOptions options;
            options.tolerance = tolerance / prepared.provider->frame().scale();
            options.strict = true; options.anchoredBranches = 1;
            options.maxDepth = options.maxLeafDepth = ledger.depthLimit();
            options.maxBoxPairs = ledger.remainingPairs();
            options.maxLeaves = options.maxGeneratedItems = ledger.remainingVertices();
            options.maxOrderingComparisons = ledger.remainingOrderingComparisons();
            const auto before = ledger.consumed();
            LC_IntersectionWorkStats entered;
            const auto result = findCertifiedIntersections(std::move(prepared.provider), options, &entered);
            CHECK(entered.generatedItems == result.work.generatedItems);
            CHECK(entered.totalBoxPairs == result.work.totalBoxPairs);
            CHECK(entered.orderingComparisons == result.work.orderingComparisons);
            return std::make_pair(before, entered);
        };
        geo::WorkBudget measurement;
        const auto baseline = queryCore(measurement);
        REQUIRE(baseline.second.generatedItems > 1); REQUIRE(baseline.second.orderingComparisons > 1);
        for (const unsigned shortDimension : {0u, 1u, 2u}) {
            CAPTURE(shortDimension);
            LC_OffsetCheckLimits limits;
            limits.maxVertices = baseline.first.vertices + baseline.second.generatedItems - (shortDimension == 1);
            limits.maxOrderingComparisons = baseline.first.orderingComparisons + baseline.second.orderingComparisons -
                (shortDimension == 2);
            geo::WorkBudget direct{limits};
            const auto expected = queryCore(direct);
            REQUIRE(direct.adoptWork({0, expected.second.generatedItems, expected.second.totalBoxPairs,
                expected.second.deepest(), expected.second.orderingComparisons}));
            geo::WorkBudget production{limits};
            const auto refused = geo::analyseReferenceEvents(circle, 1, tolerance, production);
            CHECK(refused.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(refused.analysis);
            // Even the exact core cap leaves no record for the enclosing event analysis.
            checkWork(refused.work, direct.consumed());
            const auto stopped = production.consumed();
            CHECK(geo::analyseReferenceEvents(circle, 1, tolerance, production).status == LC_IntersectionStatus::LimitExceeded);
            checkWork(production.consumed(), stopped);
        }
    }
}
