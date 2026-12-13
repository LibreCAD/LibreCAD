/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse, arc, circle and parabola source caches across scales and translations.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("ellipse, arc, and circle source caches validate across signed distances",
          "[lc-offsetcurve][worker-kernel][source-cache][conic][side]") {
    const double tau = 2.0 * M_PI;
    const std::array<LC_OffsetSourceGeometry, 8> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {4, 0}, .6, 0, tau, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{3, -2}, {3, 0}, .7, .2, 2.1, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{-3, 1}, {2, 1}, .8, 1.8, .1, true}},
        LC_OffsetSourceGeometry{RS_EllipseData{{1, -2}, {2, 0}, 1.4, .3, 2.3, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {2, 0}, .2, 0, 0, true}},
        LC_OffsetSourceGeometry{RS_ArcData{{-1, 2}, 2.5, .2, 2.4, true}},
        LC_OffsetSourceGeometry{RS_CircleData{{1, -1}, 2}}
    };
    std::size_t acceptedCaches = 0;
    std::size_t refusedCaches = 0;
    std::size_t expectedCases = 0;
    for (const auto& source : sources) {
        CAPTURE(static_cast<int>(source.kind()));
        REQUIRE(source.isWellFormed());
        const auto* sourceEllipse = std::get_if<RS_EllipseData>(&source.value);
        const bool highEccentricity = sourceEllipse && sourceEllipse->ratio == .2;
        const std::vector<double> distances = highEccentricity
            ? std::vector<double>{-.09, -.08, -.07, -.05, .05, .07, .08, .09}
            : std::vector<double>{-.4, -.1, .1, .4};
        expectedCases += distances.size();
        for (const double signedDistance : distances) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token,
                req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            if (highEccentricity) {
                const bool inward = signedDistance *
                    (sourceEllipse->reversed ? -1.0 : 1.0) > 0.0;
                const double magnitude = std::abs(signedDistance);
                if (!inward || magnitude < .08)
                    REQUIRE(generated.ordinary.size() == 1);
                if (magnitude == .08)
                    CHECK(generated.ordinary.size() == 1);
                if (inward && magnitude == .09) CHECK(generated.ordinary.size() > 1);
            } else {
                REQUIRE(generated.ordinary.size() == 1);
            }

            RS_SplineData cache;
            if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
                cache = *spline;
            } else {
                const auto* segment = std::get_if<req::Segment>(&generated.ordinary.front());
                REQUIRE(segment);
                cache.degree = 1;
                cache.controlPoints = {segment->start, segment->end};
                cache.knotslist = {0, 0, 1, 1};
                cache.weights = {1, 1};
            }

            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++acceptedCaches;
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++refusedCaches;
            }
            CHECK(validated.engineRuns == 1);
        }
    }
    CHECK(acceptedCaches + refusedCaches == expectedCases);
    CHECK(acceptedCaches >= 24);
    CHECK(refusedCaches > 0);
}

TEST_CASE("partial eccentric ellipse caches match an independent analytic offset locus",
          "[lc-offsetcurve][worker-kernel][source-cache][ellipse][oracle][partial]") {
    constexpr double axisAngle = 0.37;
    constexpr double majorRadius = 8.0;
    constexpr double ratio = 0.25;
    constexpr double angle1 = 0.35;
    constexpr double angle2 = 2.4;
    constexpr double tolerance = 1e-4;
    const RS_Vector center{1e4, -2e4};
    const RS_Vector major{majorRadius * std::cos(axisAngle),
                          majorRadius * std::sin(axisAngle)};
    const RS_Vector minor{-major.y * ratio, major.x * ratio};
    std::size_t checkedLoci = 0;
    for (const bool reversed : {false, true}) {
        const double from = reversed ? angle2 : angle1;
        const double to = reversed ? angle1 : angle2;
        const LC_OffsetSourceGeometry source{RS_EllipseData{
            center, major, ratio, from, to, reversed}};
        REQUIRE(source.isWellFormed());

        for (const double signedDistance : {-0.1, 0.1}) {
            CAPTURE(reversed, signedDistance);
            const LC_OffsetSourceDefinition definition{
                source, signedDistance, tolerance, false};
            const auto generatedReply = LC_OffsetWorkerKernel::run(
                {token, req::GenerateSource{definition, {}}});
            const auto& generated = native(generatedReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            const auto* cacheData = std::get_if<RS_SplineData>(&generated.ordinary.front());
            REQUIRE(cacheData);
            const RS_Spline cache{nullptr, *cacheData};
            double parameterStart = 0.0;
            double parameterEnd = 0.0;
            REQUIRE(cache.getParameterDomain(parameterStart, parameterEnd));

            double maximumDeviation = 0.0;
            for (int locusSample = 0; locusSample <= 48; ++locusSample) {
                const double fraction = double(locusSample) / 48.0;
                const double parameter = from + (to - from) * fraction;
                const RS_Vector sourcePoint = center + major * std::cos(parameter) +
                    minor * std::sin(parameter);
                RS_Vector tangent = -major * std::sin(parameter) +
                    minor * std::cos(parameter);
                if (reversed) tangent = -tangent;
                REQUIRE(tangent.magnitude() > 0.0);
                tangent = tangent.normalized();
                const RS_Vector expected = sourcePoint +
                    RS_Vector{-tangent.y, tangent.x} * signedDistance;

                double nearest = std::numeric_limits<double>::infinity();
                constexpr int cacheSamples = 8192;
                for (int cacheSample = 0; cacheSample <= cacheSamples; ++cacheSample) {
                    const double cacheParameter = parameterStart +
                        (parameterEnd - parameterStart) *
                        (double(cacheSample) / cacheSamples);
                    const RS_Vector candidate = cache.getPointAt(cacheParameter);
                    if (candidate.valid)
                        nearest = std::min(nearest, candidate.distanceTo(expected));
                }
                maximumDeviation = std::max(maximumDeviation, nearest);
            }
            CAPTURE(maximumDeviation);
            CHECK(maximumDeviation <= 4.0 * tolerance * majorRadius);
            ++checkedLoci;
        }
    }
    CHECK(checkedLoci == 4);
}

TEST_CASE("high-origin ellipse source generation matches its local-frame result",
          "[lc-offsetcurve][worker-kernel][source-cache][ellipse][precision][origin]") {
    constexpr double angle = 37.0 * M_PI / 180.0;
    const RS_Vector major{1e5 * std::cos(angle), 1e5 * std::sin(angle)};
    const RS_EllipseData centeredData{{0.0, 0.0}, major, 0.25, 0.0, 0.0, false};
    const RS_EllipseData translatedData{{1e12, -2e12}, major, 0.25, 0.0, 0.0, false};
    const double signedDistance = 2500.0;
    const double tolerance = 1e-4;
    const auto generate = [&](const RS_EllipseData& data) {
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance, tolerance, false};
        const auto reply = LC_OffsetWorkerKernel::run(
            {token, req::GenerateSource{definition, {}}});
        return native(reply, 7);
    };

    const auto centered = generate(centeredData);
    const auto translated = generate(translatedData);
    CAPTURE(centered.engineStatus, centered.refusal, centered.ordinaryStatus,
            centered.ordinary.size(), translated.engineStatus, translated.refusal,
            translated.ordinaryStatus, translated.ordinary.size());
    REQUIRE(centered.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(centered.ordinaryStatus == result::OrdinaryStatus::Complete);
    CHECK(translated.engineStatus == centered.engineStatus);
    CHECK(translated.ordinaryStatus == centered.ordinaryStatus);
    CHECK(translated.ordinary.size() == centered.ordinary.size());
    REQUIRE(translated.ordinary.size() == centered.ordinary.size());
    for (std::size_t branch = 0; branch < centered.ordinary.size(); ++branch) {
        const auto* centeredSpline = std::get_if<RS_SplineData>(&centered.ordinary[branch]);
        const auto* translatedSpline = std::get_if<RS_SplineData>(&translated.ordinary[branch]);
        REQUIRE(centeredSpline);
        REQUIRE(translatedSpline);
        REQUIRE(centeredSpline->controlPoints.size() == translatedSpline->controlPoints.size());
        CHECK(centeredSpline->degree == translatedSpline->degree);
        CHECK(centeredSpline->knotslist == translatedSpline->knotslist);
        CHECK(centeredSpline->weights == translatedSpline->weights);
        for (std::size_t control = 0; control < centeredSpline->controlPoints.size(); ++control) {
            const RS_Vector localized{translatedSpline->controlPoints[control].x - 1e12,
                                      translatedSpline->controlPoints[control].y + 2e12};
            CHECK(localized.distanceTo(centeredSpline->controlPoints[control]) <= 1e-3);
        }
    }

    const RS_Vector minorDirection{-major.y / 1e5, major.x / 1e5};
    const auto* cache = std::get_if<RS_SplineData>(&translated.ordinary.front());
    REQUIRE(cache);
    const req::Request trimInput{
        token, req::TrimCache{*cache,
            req::Segment{translatedData.center - minorDirection * 50000.0,
                         translatedData.center + minorDirection * 50000.0},
            trim::Pick{translatedData.center + major.normalized() * 102500.0}, {}}};
    const auto trimReply = LC_OffsetWorkerKernel::run(trimInput);
    const auto& trimmedCache = trimmed(trimReply, 2);
    CAPTURE(static_cast<int>(trimmedCache.refusal), trimmedCache.roots.size(),
            trimmedCache.fragments.size());
    REQUIRE(trimmedCache.refusal == trim::Refusal::None);
    REQUIRE(trimmedCache.roots.size() == 2);
    REQUIRE_FALSE(trimmedCache.fragments.empty());
    const auto encodedTrim = result::encode(trimReply, trimInput);
    REQUIRE(encodedTrim);
    const auto decodedTrim = result::decode(*encodedTrim, trimInput);
    REQUIRE(decodedTrim);
    const auto& decoded = std::get<trim::Result>(decodedTrim->result);
    CHECK(decoded.refusal == trim::Refusal::None);
    CHECK(decoded.roots.size() == trimmedCache.roots.size());
    CHECK(decoded.fragments.size() == trimmedCache.fragments.size());
}

TEST_CASE("bounded hyperbola caches match an independent analytic offset locus",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][oracle]") {
    const auto nearestCacheDistance = [](const RS_Spline& cache, const RS_Vector& point) {
        double parameterStart = 0.0;
        double parameterEnd = 0.0;
        if (!cache.getParameterDomain(parameterStart, parameterEnd))
            return std::numeric_limits<double>::infinity();
        const auto distanceSquared = [&](const double parameter) {
            const RS_Vector candidate = cache.getPointAt(parameter);
            return candidate.valid ? (candidate - point).squared()
                                   : std::numeric_limits<double>::infinity();
        };
        constexpr int sampleCount = 2048;
        double bestParameter = parameterStart;
        double bestDistance = distanceSquared(bestParameter);
        for (int i = 1; i <= sampleCount; ++i) {
            const double parameter = parameterStart +
                (parameterEnd - parameterStart) * double(i) / sampleCount;
            const double candidateDistance = distanceSquared(parameter);
            if (candidateDistance < bestDistance) {
                bestDistance = candidateDistance;
                bestParameter = parameter;
            }
        }
        const double step = (parameterEnd - parameterStart) / sampleCount;
        double lower = std::max(parameterStart, bestParameter - step);
        double upper = std::min(parameterEnd, bestParameter + step);
        constexpr double inversePhi = 0.6180339887498948482;
        double left = upper - inversePhi * (upper - lower);
        double right = lower + inversePhi * (upper - lower);
        double leftDistance = distanceSquared(left);
        double rightDistance = distanceSquared(right);
        for (int i = 0; i < 64; ++i) {
            if (leftDistance < rightDistance) {
                upper = right;
                right = left;
                rightDistance = leftDistance;
                left = upper - inversePhi * (upper - lower);
                leftDistance = distanceSquared(left);
            } else {
                lower = left;
                left = right;
                leftDistance = rightDistance;
                right = lower + inversePhi * (upper - lower);
                rightDistance = distanceSquared(right);
            }
        }
        return std::sqrt(std::min({bestDistance, leftDistance, rightDistance}));
    };

    constexpr double axisAngle = 0.37;
    constexpr double majorRadius = 8.0;
    constexpr double ratio = 0.5;
    constexpr double tolerance = 1e-4;
    const RS_Vector center{1e4, -2e4};
    std::size_t checkedLoci = 0;
    for (const bool oppositeBranch : {false, true}) {
        for (const bool reverseBounds : {false, true}) {
            const double angle1 = reverseBounds ? 0.9 : -0.7;
            const double angle2 = reverseBounds ? -0.7 : 0.9;
            const LC_HyperbolaData data{center,
                {majorRadius * std::cos(axisAngle), majorRadius * std::sin(axisAngle)},
                ratio, angle1, angle2, oppositeBranch};
            LC_Hyperbola exactSource{nullptr, data};
            REQUIRE(exactSource.isValid());
            const LC_OffsetSourceGeometry source{data};
            REQUIRE(source.isWellFormed());

            for (const double signedDistance : {-0.15, 0.15}) {
                CAPTURE(oppositeBranch, reverseBounds, signedDistance);
                const LC_OffsetSourceDefinition definition{
                    source, signedDistance, tolerance, false};
                const auto generatedReply = LC_OffsetWorkerKernel::run(
                    {token, req::GenerateSource{definition, {}}});
                const auto& generated = native(generatedReply, 7);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
                REQUIRE_FALSE(generated.ordinary.empty());

                std::vector<RS_Spline> caches;
                for (const auto& output : generated.ordinary) {
                    const auto* splineData = std::get_if<RS_SplineData>(&output);
                    REQUIRE(splineData);
                    caches.emplace_back(nullptr, *splineData);
                }

                double maximumDeviation = 0.0;
                for (int sample = 0; sample <= 48; ++sample) {
                    const double fraction = double(sample) / 48.0;
                    const double parameter = angle1 + (angle2 - angle1) * fraction;
                    const RS_Vector sourcePoint = exactSource.getPoint(parameter, oppositeBranch);
                    RS_Vector tangent = exactSource.getTangentDirectionParam(parameter);
                    REQUIRE(sourcePoint.valid);
                    REQUIRE(tangent.valid);
                    tangent = tangent.normalized();
                    const RS_Vector leftNormal{-tangent.y, tangent.x};
                    const RS_Vector expected = sourcePoint + leftNormal * signedDistance;
                    double nearest = std::numeric_limits<double>::infinity();
                    for (const auto& cache : caches)
                        nearest = std::min(nearest, nearestCacheDistance(cache, expected));
                    maximumDeviation = std::max(maximumDeviation, nearest);
                }
                CAPTURE(maximumDeviation, generated.ordinary.size());
                CHECK(maximumDeviation <= 4.0 * tolerance * majorRadius);
                ++checkedLoci;
            }
        }
    }
    CHECK(checkedLoci == 8);
}

TEST_CASE("parabola source caches validate across orientation and curvature distances",
          "[lc-offsetcurve][worker-kernel][source-cache][parabola][side]") {
    const LC_ParabolaData bowl{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}};
    const LC_ParabolaData reversed{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}};
    const LC_ParabolaData rotated{{RS_Vector{3, 4}, RS_Vector{-7, 9}, RS_Vector{3, 14}}};
    const std::array<LC_OffsetSourceGeometry, 3> sources{
        LC_OffsetSourceGeometry{bowl},
        LC_OffsetSourceGeometry{reversed},
        LC_OffsetSourceGeometry{rotated}
    };
    std::size_t acceptedCaches = 0;
    std::size_t refusedCaches = 0;
    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        const auto& source = sources[sourceIndex];
        CAPTURE(sourceIndex);
        REQUIRE(source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.5, -.25, .25, .5, -2.0, 2.0,
                                            -2.5, 2.5, -3.0, 3.0}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token,
                req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            RS_SplineData cache;
            if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
                cache = *spline;
            } else {
                const auto* segment = std::get_if<req::Segment>(&generated.ordinary.front());
                REQUIRE(segment);
                cache.degree = 1;
                cache.controlPoints = {segment->start, segment->end};
                cache.knotslist = {0, 0, 1, 1};
                cache.weights = {1, 1};
            }

            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++acceptedCaches;
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++refusedCaches;
            }
            CHECK(validated.engineRuns == 1);
        }
    }
    CHECK(acceptedCaches + refusedCaches == sources.size() * 10);
    CHECK(acceptedCaches > 0);
    CHECK(refusedCaches > 0);
}

TEST_CASE(
    "endpoint-tangent parabola conditioning crosses worker cache validation",
    "[lc-offsetcurve][worker-kernel][source-cache][parabola][tangent]["
    "conditioning]") {
  const std::array<RS_Vector, 2> endpoints{{{0.0, 0.0}, {10.0, 0.0}}};
  constexpr std::array<double, 9> slopes{
      {1e-4, 1e-6, 1e-8, 1e-9, 1e-10, 1e-11, 1e-12, 1e-13, 1e-14}};
  std::size_t admittedCaches = 0;
  std::size_t explicitRefusals = 0;

  for (const double slope : slopes) {
    const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
        endpoints, {{{1.0, slope}, {1.0, -slope}}});
    REQUIRE(data.isValid());
    const LC_OffsetSourceGeometry source{data};
    REQUIRE(source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    REQUIRE(source.isWellFormed());

    for (const double sign : {-1.0, 1.0}) {
      CAPTURE(slope, sign);
      const LC_OffsetSourceDefinition definition{source, sign * 0.01, 1e-4,
                                                 false};
      const req::Request generationRequest{token,
                                           req::GenerateSource{definition, {}}};
      const auto generationReply =
          LC_OffsetWorkerKernel::run(generationRequest);
      const auto &generated = native(generationReply, 7);
      REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
      REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
      REQUIRE_FALSE(generated.ordinary.empty());

      RS_SplineData cache;
      if (const auto *spline =
              std::get_if<RS_SplineData>(&generated.ordinary.front())) {
        cache = *spline;
      } else {
        const auto *segment =
            std::get_if<req::Segment>(&generated.ordinary.front());
        REQUIRE(segment);
        cache.degree = 1;
        cache.controlPoints = {segment->start, segment->end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
      }

      const req::Request validationRequest{
          token, req::ValidateSourceCache{cache, definition, {}}};
      const auto validationReply =
          LC_OffsetWorkerKernel::run(validationRequest);
      const auto &validated = native(validationReply, 8);
      CHECK(validated.engineRuns == 1);
      if (generated.ordinary.size() == 1 &&
          validated.refusal == LC_OffsetCurveRefusal::None) {
        CHECK(validated.changed);
        ++admittedCaches;
      } else {
        CHECK(validated.refusal ==
              LC_OffsetCurveRefusal::NotCacheRepresentable);
        CHECK_FALSE(validated.changed);
        ++explicitRefusals;
      }
    }
  }

  CHECK(admittedCaches + explicitRefusals == slopes.size() * 2);
  CHECK(admittedCaches > 0);
}

TEST_CASE("steep asymmetric endpoint-tangent parabola offsets match analytic "
          "interior normals",
          "[lc-offsetcurve][worker-kernel][oracle][parabola][tangent][scale]") {
  const auto rotate = [](const RS_Vector &point) {
    constexpr double angle = 0.41;
    return RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                     std::sin(angle) * point.x + std::cos(angle) * point.y};
  };
  struct Frame {
    double scale;
    RS_Vector origin;
  };
  const std::array<Frame, 5> frames{{
      {1e-3, {1e3, -2e3}},
      {1.0, {1e6, -2e6}},
      {1e3, {1e9, -2e9}},
      {1.0, {1e12, -2e12}},
      {1e3, {1e12, -2e12}},
  }};
  const std::array<double, 5> parameters{{0.1, 0.25, 0.5, 0.75, 0.9}};
  struct TangentLayout {
    const char *name;
    std::array<RS_Vector, 2> tangents;
  };
  const std::array<TangentLayout, 11> tangentLayouts{
      {{"steep-asymmetric", {{{0.8, 0.6}, {0.6, -0.8}}}},
       {"mirrored-steep", {{{0.8, -0.6}, {0.6, 0.8}}}},
       {"unequal-steep",
        {{{0.2, 0.9797958971132712}, {0.9, -0.4358898943540673}}}},
       {"oblique-asymmetric",
        {{{0.6, 0.8}, {0.9, -0.4358898943540673}}}},
       {"shallow-bend-asymmetric", {{{1.0, 0.2}, {0.7, -0.35}}}},
       {"near-vertical-opposing", {{{0.2, 0.9797958971132712},
                                    {0.2, -0.9797958971132712}}}},
       {"opposite-bend-shallow", {{{1.0, -0.4}, {0.8, 0.25}}}},
       {"backtracking-start", {{{-0.2, 0.9797958971132712},
                                 {0.9, -0.4358898943540673}}}},
       {"strong-backtracking-start", {{{-0.6, 0.8},
                                       {0.9, -0.4358898943540673}}}},
       {"backtracking-end", {{{0.9, 0.4358898943540673},
                              {-0.2, -0.9797958971132712}}}},
       {"extreme-tangent-magnitude-ratio",
        {{{8e-151, 6e-151}, {6e149, -8e149}}}}}};
  std::size_t admittedCaches = 0;
  std::size_t refusedCaches = 0;
  std::size_t uncombinedOutputs = 0;
  const auto nearestSplineDistance = [](const RS_Spline &spline,
                                        const RS_Vector &point) {
    double first = 0.0;
    double last = 0.0;
    REQUIRE(spline.getParameterDomain(first, last));
    constexpr std::size_t samples = 1024;
    std::size_t nearestIndex = 0;
    double nearestSquared = RS_MAXDOUBLE;
    for (std::size_t i = 0; i <= samples; ++i) {
      const double parameter =
          first + (last - first) * (static_cast<double>(i) / samples);
      const double distanceSquared =
          spline.getPointAt(parameter).squaredTo(point);
      if (distanceSquared < nearestSquared) {
        nearestSquared = distanceSquared;
        nearestIndex = i;
      }
    }
    double low =
        first +
        (last - first) *
            (static_cast<double>(nearestIndex == 0 ? 0 : nearestIndex - 1) /
             samples);
    double high =
        first + (last - first) *
                    (static_cast<double>(std::min(samples, nearestIndex + 1)) /
                     samples);
    constexpr double ratio = 0.6180339887498948482;
    double left = high - ratio * (high - low);
    double right = low + ratio * (high - low);
    for (int iteration = 0; iteration < 48; ++iteration) {
      if (spline.getPointAt(left).squaredTo(point) <
          spline.getPointAt(right).squaredTo(point)) {
        high = right;
        right = left;
        left = high - ratio * (high - low);
      } else {
        low = left;
        left = right;
        right = low + ratio * (high - low);
      }
    }
    return std::sqrt(
        std::min({nearestSquared, spline.getPointAt(left).squaredTo(point),
                  spline.getPointAt(right).squaredTo(point)}));
  };

  for (const TangentLayout &layout : tangentLayouts) {
    CAPTURE(layout.name);
    std::vector<double> curvatureRatios{0.1, 0.5, 0.9};
    if (std::string{layout.name} == "backtracking-start" ||
        std::string{layout.name} == "strong-backtracking-start" ||
        std::string{layout.name} == "backtracking-end") {
      curvatureRatios.push_back(1.0);
      curvatureRatios.push_back(1.02);
    }
    for (const Frame &frame : frames) {
      const RS_Vector firstPoint = rotate({0.0, 0.0}) + frame.origin;
      const RS_Vector lastPoint =
          rotate({10.0 * frame.scale, 0.0}) + frame.origin;
      const RS_Vector firstTangent = rotate(layout.tangents[0]);
      const RS_Vector lastTangent = rotate(layout.tangents[1]);
      for (const bool reversedTraversal : {false, true}) {
        CAPTURE(frame.scale, frame.origin, reversedTraversal);
        const std::array<RS_Vector, 2> endpoints =
            reversedTraversal
                ? std::array<RS_Vector, 2>{{lastPoint, firstPoint}}
                : std::array<RS_Vector, 2>{{firstPoint, lastPoint}};
        const std::array<RS_Vector, 2> tangents =
            reversedTraversal
                ? std::array<RS_Vector, 2>{{lastTangent * -1.0,
                                            firstTangent * -1.0}}
                : std::array<RS_Vector, 2>{{firstTangent, lastTangent}};
        const LC_ParabolaData parabola =
            LC_ParabolaData::FromEndPointsTangents(endpoints, tangents);
        REQUIRE(parabola.isValid());
        const double vertexRadius =
            2.0 * parabola.m_focus.distanceTo(parabola.m_vertex);
        REQUIRE(std::isfinite(vertexRadius));
        REQUIRE(vertexRadius > 0.0);
        for (const double curvatureRatio : curvatureRatios) {
          for (const double signedDistance : {curvatureRatio * vertexRadius,
                                              -curvatureRatio * vertexRadius}) {
            CAPTURE(curvatureRatio, signedDistance);
            const LC_OffsetSourceDefinition signedDefinition{
                LC_OffsetSourceGeometry{parabola}, signedDistance, 1e-4, false};
            const auto generatedReply = LC_OffsetWorkerKernel::run(
                {token, req::GenerateSource{signedDefinition, {}}});
            const auto &generated = native(generatedReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus ==
                    result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            RS_SplineData cache;
            if (LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                    cache)) {
              const auto validationReply = LC_OffsetWorkerKernel::run(
                  {token,
                   req::ValidateSourceCache{cache, signedDefinition, {}}});
              const auto &validated = native(validationReply, 8);
              if (validated.refusal == LC_OffsetCurveRefusal::None) {
                CHECK(validated.changed);
                ++admittedCaches;
              } else {
                CHECK(validated.refusal ==
                      LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++refusedCaches;
              }
            } else {
              ++uncombinedOutputs;
            }

            std::vector<std::unique_ptr<RS_Spline>> output;
            for (const auto &ordinary : generated.ordinary) {
              const auto *data = std::get_if<RS_SplineData>(&ordinary);
              REQUIRE(data);
              RS_SplineData localData = *data;
              for (RS_Vector &point : localData.controlPoints)
                point -= frame.origin;
              output.push_back(std::make_unique<RS_Spline>(nullptr, localData));
            }
            REQUIRE_FALSE(output.empty());

            const auto &control = parabola.m_controlPoints;
            const double worldMagnitude = std::max(
                {std::abs(endpoints[0].x), std::abs(endpoints[0].y),
                 std::abs(endpoints[1].x), std::abs(endpoints[1].y), 1.0});
            const double allowedDeviation =
                std::max(1e-3 * frame.scale,
                         256.0 * std::numeric_limits<double>::epsilon() *
                             worldMagnitude);
            double maximumDeviation = 0.0;
            for (const double t : parameters) {
              const double inverse = 1.0 - t;
              const RS_Vector sourcePoint = control[0] * (inverse * inverse) +
                                            control[1] * (2.0 * inverse * t) +
                                            control[2] * (t * t);
              const RS_Vector sourceTangent =
                  (control[1] - control[0]) * (2.0 * inverse) +
                  (control[2] - control[1]) * (2.0 * t);
              REQUIRE(sourceTangent.magnitude() > 0.0);
              const RS_Vector unitTangent = sourceTangent.normalized();
              const RS_Vector exactOffset =
                  sourcePoint +
                  RS_Vector{-unitTangent.y, unitTangent.x} * signedDistance;
              double nearest = RS_MAXDOUBLE;
              for (const auto &spline : output)
                nearest = std::min(
                    nearest,
                    nearestSplineDistance(*spline, exactOffset - frame.origin));
              maximumDeviation = std::max(maximumDeviation, nearest);
            }
            CAPTURE(maximumDeviation, allowedDeviation, output.size());
            CHECK(maximumDeviation <= allowedDeviation);
          }
        }
      }
    }
  }
  CAPTURE(admittedCaches, refusedCaches, uncombinedOutputs);
  CHECK(admittedCaches + refusedCaches + uncombinedOutputs ==
        (tangentLayouts.size() * 3 + 6) * frames.size() * 2 * 2);
  CHECK(uncombinedOutputs == 0);
}

TEST_CASE(
    "worker protocol rejects degenerate endpoint-tangent parabola sources",
    "[lc-offsetcurve][worker-kernel][source-generation][parabola][tangent]["
    "refusal]") {
  const std::array<RS_Vector, 2> endpoints{{{0.0, 0.0}, {10.0, 0.0}}};
  const auto rotate = [](const RS_Vector &point) {
    constexpr double angle = 0.41;
    return RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                     std::sin(angle) * point.x + std::cos(angle) * point.y};
  };
  const RS_Vector highOrigin{1e9, -2e9};
  const std::array<LC_ParabolaData, 6> invalidSources{{
      LC_ParabolaData::FromEndPointsTangents(endpoints,
                                             {{{1.0, 0.0}, {1.0, 0.0}}}),
      LC_ParabolaData::FromEndPointsTangents(endpoints,
                                             {{{0.0, 0.0}, {1.0, 1.0}}}),
      LC_ParabolaData::FromEndPointsTangents(endpoints,
                                             {{{1.0, 1e-15}, {1.0, -1e-15}}}),
      LC_ParabolaData::FromEndPointsTangents(
          endpoints,
          {{{1.0, std::numeric_limits<double>::infinity()}, {1.0, -1.0}}}),
      LC_ParabolaData::FromEndPointsTangents(
          {{rotate({0.0, 0.0}) + highOrigin,
            rotate({10.0, 0.0}) + highOrigin}},
          {{rotate({1.0, 1e-9}), rotate({1.0, -1e-9})}}),
      LC_ParabolaData::FromEndPointsTangents(
          {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
            rotate({10.0, 0.0}) + RS_Vector{1e12, -2e12}}},
          {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}}),
  }};

  RS_SplineData cache{1, false};
  cache.controlPoints = {{0.0, 0.0}, {1.0, 0.0}};
  cache.knotslist = {0.0, 0.0, 1.0, 1.0};
  cache.weights = {1.0, 1.0};

  for (std::size_t index = 0; index < invalidSources.size(); ++index) {
    CAPTURE(index);
    const LC_OffsetSourceGeometry source{invalidSources[index]};
    CHECK_FALSE(invalidSources[index].isValid());
    CHECK_FALSE(source.isWellFormed());
    const LC_OffsetSourceDefinition definition{source, 0.01, 1e-4, false};

    const req::Request generationRequest{token,
                                         req::GenerateSource{definition, {}}};
    CHECK_FALSE(req::admitted(generationRequest));
    CHECK_FALSE(req::encode(generationRequest));

    const req::Request validationRequest{
        token, req::ValidateSourceCache{cache, definition, {}}};
    CHECK_FALSE(req::admitted(validationRequest));
    CHECK_FALSE(req::encode(validationRequest));
  }
}

TEST_CASE("parabola worker cache validation is stable across uniform scales",
          "[lc-offsetcurve][worker-kernel][source-cache][parabola][scale]") {
    std::size_t acceptedCaches = 0;
    std::size_t refusedCaches = 0;
    for (const double scale : {1e-8, 1e-3, 1e3, 1e12}) {
        CAPTURE(scale);
        const LC_ParabolaData parabola{{RS_Vector{0, 0}, RS_Vector{5 * scale, 10 * scale},
                                        RS_Vector{10 * scale, 0}}};
        const LC_OffsetSourceGeometry source{parabola};
        REQUIRE(source.isWellFormed());
        for (const double unitDistance : {-.5, .5, -2.0, 2.0, -2.5, 2.5, -3.0, 3.0}) {
            CAPTURE(unitDistance);
            const double signedDistance = unitDistance * scale;
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            auto sourceEntity = source.makeEntity();
            REQUIRE(sourceEntity);
            const auto effectiveOptions = LC_OffsetWorkerTolerance::directOptions(
                definition, *sourceEntity);
            REQUIRE(effectiveOptions);
            CHECK(effectiveOptions->tolerance.requestedGeometry < scale * 2e-3);

            RS_SplineData cache;
            if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
                cache = *spline;
            } else {
                const auto* segment = std::get_if<req::Segment>(&generated.ordinary.front());
                REQUIRE(segment);
                cache.degree = 1;
                cache.controlPoints = {segment->start, segment->end};
                cache.knotslist = {0, 0, 1, 1};
                cache.weights = {1, 1};
            }

            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++acceptedCaches;
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++refusedCaches;
            }
            CHECK(validated.engineRuns == 1);
        }
    }
    CHECK(acceptedCaches + refusedCaches == 32);
    CHECK(acceptedCaches > 0);
    CHECK(refusedCaches > 0);
}

TEST_CASE("typed worker tolerance defaults relatively and scales with the source",
          "[lc-offsetcurve][parabola][scale][tolerance][worker-kernel]") {
    double previousNormalized = 0.0;
    for (const double scale : {1e-8, 1e-3, 1e3, 1e12}) {
        CAPTURE(scale);
        const LC_OffsetSourceGeometry source{LC_ParabolaData{{
            RS_Vector{0, 0}, RS_Vector{5 * scale, 10 * scale}, RS_Vector{10 * scale, 0}}}};
        REQUIRE(source.isWellFormed());
        auto sourceEntity = source.makeEntity();
        REQUIRE(sourceEntity);

        const LC_OffsetSourceDefinition defaultDefinition{source, 0.5 * scale, 0.0, false};
        const LC_OffsetSourceDefinition explicitDefinition{
            source, 0.5 * scale, LC_CurveOffset::relativeOffsetTolerance(*sourceEntity), false};
        const auto defaultOptions = LC_OffsetWorkerTolerance::directOptions(
            defaultDefinition, *sourceEntity);
        const auto explicitOptions = LC_OffsetWorkerTolerance::directOptions(
            explicitDefinition, *sourceEntity);
        REQUIRE(defaultOptions);
        REQUIRE(explicitOptions);
        CHECK(defaultOptions->tolerance.requestedGeometry ==
              explicitOptions->tolerance.requestedGeometry);
        const double normalizedTolerance = defaultOptions->tolerance.requestedGeometry / scale;
        if (previousNormalized > 0.0) {
            CHECK(std::abs(normalizedTolerance / previousNormalized - 1.0) < 1e-12);
        }
        previousNormalized = normalizedTolerance;

        const auto generated = LC_OffsetWorkerKernel::run({token,
            req::GenerateSource{defaultDefinition, {}}});
        CHECK(native(generated, 7).engineStatus == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("parabola worker reports the absolute lower distance bound explicitly",
          "[lc-offsetcurve][parabola][scale][refusal][worker-kernel]") {
    constexpr double scale = 1e-12;
    const LC_OffsetSourceGeometry source{LC_ParabolaData{{
        RS_Vector{0, 0}, RS_Vector{5 * scale, 10 * scale}, RS_Vector{10 * scale, 0}}}};
    REQUIRE(source.isWellFormed());
    const LC_OffsetSourceDefinition definition{source, 0.5 * scale, 1e-4, false};
    const auto reply = LC_OffsetWorkerKernel::run({token,
        req::GenerateSource{definition, {}}});
    const auto& generated = native(reply, 7);
    CHECK(generated.refusal == LC_OffsetCurveRefusal::TooSmall);
    CHECK(generated.engineRuns == 0);
    CHECK(generated.ordinaryStatus == result::OrdinaryStatus::None);
    CHECK(generated.ordinary.empty());
    CHECK_FALSE(generated.changed);
}

TEST_CASE("parabola worker cache validation preserves local detail at large coordinates",
          "[lc-offsetcurve][worker-kernel][source-cache][parabola][precision]") {
    const RS_Vector translation{1e9, -1e9};
    const LC_OffsetSourceGeometry centered{LC_ParabolaData{{
        RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}}};
    const LC_OffsetSourceGeometry translated{LC_ParabolaData{{
        RS_Vector{0, 0} + translation, RS_Vector{5, 10} + translation,
        RS_Vector{10, 0} + translation}}};
    REQUIRE(centered.isWellFormed());
    REQUIRE(translated.isWellFormed());

    for (const double signedDistance : {-.5, .5, -2.5, 2.5, -3.0, 3.0}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition centeredDefinition{
            centered, signedDistance, 1e-4, false};
        const LC_OffsetSourceDefinition translatedDefinition{
            translated, signedDistance, 1e-4, false};
        const auto centeredReply = LC_OffsetWorkerKernel::run({token,
            req::GenerateSource{centeredDefinition, {}}});
        const auto translatedReply = LC_OffsetWorkerKernel::run({token,
            req::GenerateSource{translatedDefinition, {}}});
        const auto& centeredOutput = native(centeredReply, 7);
        const auto& translatedOutput = native(translatedReply, 7);
        REQUIRE(centeredOutput.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(translatedOutput.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(centeredOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(translatedOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(centeredOutput.ordinary.empty());
        REQUIRE_FALSE(translatedOutput.ordinary.empty());
        REQUIRE(centeredOutput.ordinary.size() == translatedOutput.ordinary.size());

        const auto firstCache = [](const result::Native& output) {
            if (const auto* spline = std::get_if<RS_SplineData>(&output.ordinary.front()))
                return *spline;
            const auto& segment = std::get<req::Segment>(output.ordinary.front());
            RS_SplineData cache{1, false};
            cache.controlPoints = {segment.start, segment.end};
            cache.knotslist = {0, 0, 1, 1};
            cache.weights = {1, 1};
            return cache;
        };
        const RS_SplineData centeredCache = firstCache(centeredOutput);
        const RS_SplineData translatedCache = firstCache(translatedOutput);
        const RS_Spline centeredSpline{nullptr, centeredCache};
        const RS_Spline translatedSpline{nullptr, translatedCache};
        double maximumLocalDeviation = 0.0;
        for (int sample = 0; sample <= 128; ++sample) {
            const double parameter = static_cast<double>(sample) / 128.0;
            const RS_Vector local = centeredSpline.getPointAt(parameter);
            const RS_Vector world = translatedSpline.getPointAt(parameter);
            REQUIRE(local.valid);
            REQUIRE(world.valid);
            maximumLocalDeviation = std::max(maximumLocalDeviation,
                std::hypot((world.x - translation.x) - local.x,
                           (world.y - translation.y) - local.y));
        }
        CHECK(maximumLocalDeviation < 1e-3);

        for (const auto& [definition, cache] : {
                 std::pair{centeredDefinition, centeredCache},
                 std::pair{translatedDefinition, translatedCache}}) {
            const auto validation = LC_OffsetWorkerKernel::run({token,
                req::ValidateSourceCache{cache, definition, {}}});
            const auto& validated = native(validation, 8);
            if (centeredOutput.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
            }
        }
    }
}

TEST_CASE("bounded hyperbola cache promotion preserves bounds and branch across offset sides",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola]") {
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}
    };
    std::size_t acceptedCaches = 0;
    std::size_t refusedCaches = 0;
    for (const auto& data : variants) {
        CAPTURE(data.angle1, data.angle2, data.reversed);
        for (const double signedDistance :
             {-.1, .1, -.3, .3, -.5, .5, -1.0, 1.0, -1.05, 1.05,
              -1.08, 1.08, -1.09, 1.09, -1.1, 1.1}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++acceptedCaches;
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++refusedCaches;
            }
            CHECK(validated.engineRuns == 1);
        }
    }
    CHECK(acceptedCaches + refusedCaches == variants.size() * 16);
    CHECK(refusedCaches > 0);
}

TEST_CASE("thin bounded hyperbola cusp-boundary variants generate and validate "
          "worker caches",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][cusp]["
          "variants]") {
  std::size_t admittedCaches = 0;
  std::size_t refusedCaches = 0;
  const std::array<RS_Vector, 3> origins{
      {{23.0, -17.0}, {1e9, -2e9}, {1e12, -2e12}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> halfWidths{{0.4, 0.8}};
  for (const RS_Vector &origin : origins) {
    for (const double ratio : ratios) {
      const bool veryHighOrigin =
          std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
      const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const bool reverseBounds : {false, true}) {
          for (const double halfWidth : halfWidths) {
            const LC_HyperbolaData data{origin,
                                        RS_Vector{semiMajor * std::cos(0.37),
                                                  semiMajor * std::sin(0.37)},
                                        ratio,
                                        reverseBounds ? halfWidth : -halfWidth,
                                        reverseBounds ? -halfWidth : halfWidth,
                                        oppositeBranch};
            for (const double fraction : {0.5, 1.0, 1.5}) {
              for (const double sign : {-1.0, 1.0}) {
                const double distance = sign * fraction * vertexRadius;
                CAPTURE(origin.x, origin.y, ratio, oppositeBranch,
                        reverseBounds, halfWidth, fraction, sign, distance);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{data}, distance, 1e-4, false};
                const auto generatedReply = LC_OffsetWorkerKernel::run(
                    {token, req::GenerateSource{definition, {}}});
                const auto &generated = native(generatedReply, 7);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus ==
                        result::OrdinaryStatus::Complete);
                REQUIRE_FALSE(generated.ordinary.empty());

                RS_SplineData cache;
                if (!LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                         cache)) {
                  ++refusedCaches;
                  continue;
                }
                const auto validationReply = LC_OffsetWorkerKernel::run(
                    {token, req::ValidateSourceCache{cache, definition, {}}});
                const auto &validated = native(validationReply, 8);
                if (validated.refusal == LC_OffsetCurveRefusal::None &&
                    validated.changed) {
                  CHECK(validated.changed);
                  ++admittedCaches;
                } else {
                  CHECK(validated.refusal ==
                        LC_OffsetCurveRefusal::NotCacheRepresentable);
                  CHECK_FALSE(validated.changed);
                  ++refusedCaches;
                }
                CHECK(validated.engineRuns == 1);
              }
            }
          }
        }
      }
    }
  }
  const std::size_t expectedRows =
      origins.size() * ratios.size() * 2 * 2 * halfWidths.size() * 3 * 2;
  CHECK(admittedCaches + refusedCaches == expectedRows);
  CHECK(admittedCaches == expectedRows);
  CHECK(refusedCaches == 0);
}

TEST_CASE("asymmetric bounded hyperbola cusp variants generate and validate "
          "worker caches",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][cusp]["
          "asymmetric]") {
  std::size_t admittedCaches = 0;
  std::size_t refusedCaches = 0;
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<std::pair<double, double>, 4> intervals{
      {{-0.4, 0.8}, {-0.8, 0.4}, {0.0, 0.8}, {-0.8, 0.0}}};
  for (const RS_Vector &origin : origins) {
    for (const double ratio : ratios) {
      const bool veryHighOrigin =
          std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
      const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const auto &[intervalStart, intervalEnd] : intervals) {
          for (const bool reverseBounds : {false, true}) {
            const LC_HyperbolaData data{
                origin,
                RS_Vector{semiMajor * std::cos(0.37),
                          semiMajor * std::sin(0.37)},
                ratio,
                reverseBounds ? intervalEnd : intervalStart,
                reverseBounds ? intervalStart : intervalEnd,
                oppositeBranch};
            for (const double fraction : {0.5, 1.0, 1.5}) {
              for (const double sign : {-1.0, 1.0}) {
                const double distance = sign * fraction * vertexRadius;
                CAPTURE(origin.x, origin.y, ratio, intervalStart, intervalEnd,
                        oppositeBranch, reverseBounds, fraction, sign);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{data}, distance, 1e-4, false};
                const auto generatedReply = LC_OffsetWorkerKernel::run(
                    {token, req::GenerateSource{definition, {}}});
                const auto &generated = native(generatedReply, 7);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus ==
                        result::OrdinaryStatus::Complete);
                REQUIRE_FALSE(generated.ordinary.empty());

                RS_SplineData cache;
                if (!LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                         cache)) {
                  ++refusedCaches;
                  continue;
                }
                const auto validationReply = LC_OffsetWorkerKernel::run(
                    {token, req::ValidateSourceCache{cache, definition, {}}});
                const auto &validated = native(validationReply, 8);
                if (validated.refusal == LC_OffsetCurveRefusal::None &&
                    validated.changed) {
                  ++admittedCaches;
                } else {
                  CHECK(validated.refusal ==
                        LC_OffsetCurveRefusal::NotCacheRepresentable);
                  CHECK_FALSE(validated.changed);
                  ++refusedCaches;
                }
                CHECK(validated.engineRuns == 1);
              }
            }
          }
        }
      }
    }
  }
  constexpr std::size_t expectedRows = 4 * 5 * 2 * 4 * 2 * 3 * 2;
  CHECK(admittedCaches + refusedCaches == expectedRows);
  CHECK(admittedCaches > 0);
}

TEST_CASE("bounded hyperbola worker cache validation scales across curvature "
          "neighborhoods",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][scale]") {
  const std::array<LC_HyperbolaData, 8> variants{
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false},
      LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
  constexpr std::array<double, 4> scales{1e-3, 1.0, 1e3, 1e12};
  constexpr std::array<double, 16> normalizedDistances{
      -.1,   .1,   -.3,   .3,   -.5,   .5,   -1.0, 1.0,
      -1.05, 1.05, -1.08, 1.08, -1.09, 1.09, -1.1, 1.1};
  std::size_t acceptedCaches = 0;
  std::size_t refusedCaches = 0;
  std::array<std::array<double, normalizedDistances.size()>, variants.size()>
      unitScaleTolerances{};

  for (const double scale : scales) {
    CAPTURE(scale);
    for (std::size_t variantIndex = 0; variantIndex < variants.size();
         ++variantIndex) {
      const auto &base = variants[variantIndex];
      const LC_HyperbolaData data{
          {base.center.x * scale, base.center.y * scale, base.center.z},
          {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
          base.ratio,
          base.angle1,
          base.angle2,
          base.reversed};
      const LC_OffsetSourceGeometry source{data};
      REQUIRE(source.isWellFormed());
      auto sourceEntity = source.makeEntity();
      REQUIRE(sourceEntity);

      for (std::size_t distanceIndex = 0;
           distanceIndex < normalizedDistances.size(); ++distanceIndex) {
        const double normalizedDistance = normalizedDistances[distanceIndex];
        CAPTURE(data.angle1, data.angle2, data.reversed, normalizedDistance);
        const double signedDistance = normalizedDistance * scale;
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4,
                                                   false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, *sourceEntity);
        REQUIRE(options);
        const double normalizedTolerance =
            options->tolerance.requestedGeometry / scale;
        if (scale == 1.0) {
          unitScaleTolerances[variantIndex][distanceIndex] =
              normalizedTolerance;
        } else if (scale > 1.0) {
          const double reference =
              unitScaleTolerances[variantIndex][distanceIndex];
          REQUIRE(reference > 0.0);
          CHECK(std::abs(normalizedTolerance / reference - 1.0) < 1e-10);
        }

        const auto generatedReply = LC_OffsetWorkerKernel::run(
            {token, req::GenerateSource{definition, {}}});
        const auto &generated = native(generatedReply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());
        REQUIRE(
            std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
        const auto &cache = std::get<RS_SplineData>(generated.ordinary.front());
        const auto cacheFingerprint = RS_Spline::geometryFingerprint(cache);

        const auto validationReply = LC_OffsetWorkerKernel::run(
            {token, req::ValidateSourceCache{cache, definition, {}}});
        const auto &validated = native(validationReply, 8);
        if (generated.ordinary.size() == 1) {
          CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
          CHECK(validated.changed);
          ++acceptedCaches;
        } else {
          CHECK(validated.refusal ==
                LC_OffsetCurveRefusal::NotCacheRepresentable);
          CHECK_FALSE(validated.changed);
          ++refusedCaches;
        }
        CHECK(RS_Spline::geometryFingerprint(cache) == cacheFingerprint);
        CHECK(validated.engineRuns == 1);
      }
    }
  }
  CHECK(acceptedCaches + refusedCaches ==
        scales.size() * variants.size() * normalizedDistances.size());
  CHECK(acceptedCaches > 0);
  CHECK(refusedCaches > 0);
}

TEST_CASE("bounded hyperbola cache validation preserves translated local detail",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][precision]") {
    const RS_Vector translation{1e9, -1e9};
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
    const auto firstCache = [](const result::Native& output) {
        if (const auto* spline = std::get_if<RS_SplineData>(&output.ordinary.front()))
            return *spline;
        const auto& segment = std::get<req::Segment>(output.ordinary.front());
        RS_SplineData cache{1, false};
        cache.controlPoints = {segment.start, segment.end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
        return cache;
    };

    for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
        const auto& base = variants[variantIndex];
        const LC_OffsetSourceGeometry centered{base};
        const LC_OffsetSourceGeometry translated{
            LC_HyperbolaData{{base.center.x + translation.x, base.center.y + translation.y, base.center.z},
                             base.majorP,
                             base.ratio,
                             base.angle1,
                             base.angle2,
                             base.reversed}};
        REQUIRE(centered.isWellFormed());
        REQUIRE(translated.isWellFormed());

        for (const double signedDistance : {-1.05, 1.05, -1.08, 1.08, -1.09, 1.09}) {
            CAPTURE(variantIndex, signedDistance);
            const LC_OffsetSourceDefinition centeredDefinition{centered, signedDistance, 1e-4, false};
            const LC_OffsetSourceDefinition translatedDefinition{translated, signedDistance, 1e-4, false};
            const auto centeredReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{centeredDefinition, {}}});
            const auto translatedReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{translatedDefinition, {}}});
            const auto& centeredOutput = native(centeredReply, 7);
            const auto& translatedOutput = native(translatedReply, 7);
            REQUIRE(centeredOutput.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(translatedOutput.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(centeredOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(translatedOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(centeredOutput.ordinary.empty());
            REQUIRE_FALSE(translatedOutput.ordinary.empty());
            REQUIRE(centeredOutput.ordinary.size() == translatedOutput.ordinary.size());

            const RS_SplineData centeredCache = firstCache(centeredOutput);
            const RS_SplineData translatedCache = firstCache(translatedOutput);
            const RS_Spline centeredSpline{nullptr, centeredCache};
            const RS_Spline translatedSpline{nullptr, translatedCache};
            const auto centeredEntity = centered.makeEntity();
            const auto translatedEntity = translated.makeEntity();
            REQUIRE(centeredEntity);
            REQUIRE(translatedEntity);
            const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(centeredDefinition, *centeredEntity);
            const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(translatedDefinition, *translatedEntity);
            REQUIRE(centeredOptions);
            REQUIRE(translatedOptions);
            const double roundingAllowance =
                64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
            const double deviationLimit =
                4.0 * std::max(centeredOptions->tolerance.requestedGeometry, translatedOptions->tolerance.requestedGeometry) +
                roundingAllowance;
            double maximumLocalDeviation = 0.0;
            for (int sample = 0; sample <= 128; ++sample) {
                const double parameter = static_cast<double>(sample) / 128.0;
                const RS_Vector local = centeredSpline.getPointAt(parameter);
                const RS_Vector world = translatedSpline.getPointAt(parameter);
                REQUIRE(local.valid);
                REQUIRE(world.valid);
                maximumLocalDeviation =
                    std::max(maximumLocalDeviation, std::hypot((world.x - translation.x) - local.x, (world.y - translation.y) - local.y));
            }
            CHECK(maximumLocalDeviation <= deviationLimit);

            for (const auto& [definition, cache, expectedOutput] : {std::tuple{centeredDefinition, centeredCache, &centeredOutput},
                                                                    std::tuple{translatedDefinition, translatedCache, &translatedOutput}}) {
                const auto validation = LC_OffsetWorkerKernel::run({token, req::ValidateSourceCache{cache, definition, {}}});
                const auto& validated = native(validation, 8);
                if (expectedOutput->ordinary.size() == 1) {
                    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                    CHECK(validated.changed);
                }
                else {
                    CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                    CHECK_FALSE(validated.changed);
                }
                CHECK(validated.engineRuns == 1);
            }
        }
    }
}

TEST_CASE("bounded hyperbola worker preserves detail across combined scale and translation",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][precision][combined]") {
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
    constexpr std::array<double, 4> scales{1e-3, 1.0, 1e3, 1e12};
    constexpr std::array<double, 6> normalizedDistances{-1.05, 1.05, -1.08, 1.08, -1.09, 1.09};
    const auto firstCache = [](const result::Native& output) {
        if (const auto* spline = std::get_if<RS_SplineData>(&output.ordinary.front()))
            return *spline;
        const auto& segment = std::get<req::Segment>(output.ordinary.front());
        RS_SplineData cache{1, false};
        cache.controlPoints = {segment.start, segment.end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
        return cache;
    };

    std::size_t acceptedCaches = 0;
    std::size_t refusedCaches = 0;
    for (const double scale : scales) {
        CAPTURE(scale);
        const RS_Vector translation{1e9 * scale, -1e9 * scale};
        std::size_t acceptedAtScale = 0;
        std::size_t refusedAtScale = 0;
        for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
            const auto& base = variants[variantIndex];
            const LC_HyperbolaData centeredData{{base.center.x * scale, base.center.y * scale, base.center.z},
                                                {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                                base.ratio,
                                                base.angle1,
                                                base.angle2,
                                                base.reversed};
            const LC_HyperbolaData translatedData{
                {centeredData.center.x + translation.x, centeredData.center.y + translation.y, centeredData.center.z},
                centeredData.majorP,
                centeredData.ratio,
                centeredData.angle1,
                centeredData.angle2,
                centeredData.reversed};
            const LC_OffsetSourceGeometry centered{centeredData};
            const LC_OffsetSourceGeometry translated{translatedData};
            REQUIRE(centered.isWellFormed());
            REQUIRE(translated.isWellFormed());
            const auto centeredEntity = centered.makeEntity();
            const auto translatedEntity = translated.makeEntity();
            REQUIRE(centeredEntity);
            REQUIRE(translatedEntity);

            for (const double normalizedDistance : normalizedDistances) {
                CAPTURE(variantIndex, normalizedDistance);
                const double signedDistance = normalizedDistance * scale;
                const LC_OffsetSourceDefinition centeredDefinition{centered, signedDistance, 1e-4, false};
                const LC_OffsetSourceDefinition translatedDefinition{translated, signedDistance, 1e-4, false};
                const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(centeredDefinition, *centeredEntity);
                const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(translatedDefinition, *translatedEntity);
                REQUIRE(centeredOptions);
                REQUIRE(translatedOptions);
                const double toleranceRoundingAllowance = 64.0 * std::numeric_limits<double>::epsilon() *
                    std::max(std::abs(translation.x), std::abs(translation.y)) * centeredDefinition.relativeTolerance;
                CHECK(std::abs(centeredOptions->tolerance.requestedGeometry - translatedOptions->tolerance.requestedGeometry) <=
                      toleranceRoundingAllowance);

                const auto centeredReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{centeredDefinition, {}}});
                const auto translatedReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{translatedDefinition, {}}});
                const auto& centeredOutput = native(centeredReply, 7);
                const auto& translatedOutput = native(translatedReply, 7);
                REQUIRE(centeredOutput.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(translatedOutput.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(centeredOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
                REQUIRE(translatedOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
                REQUIRE_FALSE(centeredOutput.ordinary.empty());
                REQUIRE_FALSE(translatedOutput.ordinary.empty());
                REQUIRE(centeredOutput.ordinary.size() == translatedOutput.ordinary.size());

                const RS_SplineData centeredCache = firstCache(centeredOutput);
                const RS_SplineData translatedCache = firstCache(translatedOutput);
                const RS_Spline centeredSpline{nullptr, centeredCache};
                const RS_Spline translatedSpline{nullptr, translatedCache};
                const double roundingAllowance =
                    64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
                const double deviationLimit =
                    4.0 * std::max(centeredOptions->tolerance.requestedGeometry, translatedOptions->tolerance.requestedGeometry) +
                    roundingAllowance;
                double maximumLocalDeviation = 0.0;
                for (int sample = 0; sample <= 128; ++sample) {
                    const double parameter = static_cast<double>(sample) / 128.0;
                    const RS_Vector local = centeredSpline.getPointAt(parameter);
                    const RS_Vector world = translatedSpline.getPointAt(parameter);
                    REQUIRE(local.valid);
                    REQUIRE(world.valid);
                    maximumLocalDeviation = std::max(maximumLocalDeviation,
                                                     std::hypot((world.x - translation.x) - local.x, (world.y - translation.y) - local.y));
                }
                CHECK(maximumLocalDeviation <= deviationLimit);

                for (const auto& [definition, cache, expectedOutput] :
                     {std::tuple{centeredDefinition, centeredCache, &centeredOutput},
                      std::tuple{translatedDefinition, translatedCache, &translatedOutput}}) {
                    const auto cacheFingerprint = RS_Spline::geometryFingerprint(cache);
                    const auto validation = LC_OffsetWorkerKernel::run({token, req::ValidateSourceCache{cache, definition, {}}});
                    const auto& validated = native(validation, 8);
                    if (expectedOutput->ordinary.size() == 1) {
                        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                        CHECK(validated.changed);
                        ++acceptedAtScale;
                        ++acceptedCaches;
                    }
                    else {
                        CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                        CHECK_FALSE(validated.changed);
                        CHECK(RS_Spline::geometryFingerprint(cache) == cacheFingerprint);
                        ++refusedAtScale;
                        ++refusedCaches;
                    }
                    CHECK(validated.engineRuns == 1);
                }
            }
        }
        CHECK(acceptedAtScale > 0);
        CHECK(refusedAtScale > 0);
    }
    CHECK(acceptedCaches + refusedCaches == scales.size() * variants.size() * normalizedDistances.size() * 2);
}

TEST_CASE("worker generates and caches high-ratio rational spline offsets when tangents stay regular",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant][rational][conditioned]") {
    const std::array<std::vector<double>, 2> weightProfiles{{
        {1e-6, 3.162277660168379e-5, 1e-3, 0.03162277660168379, 1.0,
         31.622776601683793, 1e3, 31622.776601683792, 1e6},
        {1e6, 31622.776601683792, 1e3, 31.622776601683793, 1.0,
         0.03162277660168379, 1e-3, 3.162277660168379e-5, 1e-6}
    }};
    for (const auto& weights : weightProfiles) {
        RS_SplineData source{2, false};
        source.controlPoints = {{0, 0}, {10, 5}, {20, 12}, {30, 20},
                                {40, 28}, {50, 35}, {60, 40}, {70, 42},
                                {80, 40}};
        source.knotslist = {0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 7, 7};
        source.weights = weights;
        RS_Spline checkedSource{nullptr, source};
        REQUIRE(checkedSource.validate());
        for (const double signedDistance : {-.005, .005}) {
            CAPTURE(weights.front(), weights.back(), signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{source}, signedDistance, 1e-4, false};
            const req::Request generationRequest{token,
                req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            CAPTURE(generated.engineStatus.has_value(),
                    generated.engineStatus
                        ? static_cast<int>(*generated.engineStatus)
                        : -1);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            const auto generationWire = result::encode(generationReply, generationRequest);
            REQUIRE(generationWire);
            CHECK(result::decode(*generationWire, generationRequest));

            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
            const auto validationWire = result::encode(validationReply, validationRequest);
            REQUIRE(validationWire);
            CHECK(result::decode(*validationWire, validationRequest));
        }
    }
}

TEST_CASE("bounded hyperbola worker classifies relative translation boundaries",
          "[lc-offsetcurve][worker-kernel][source-cache][hyperbola][precision][translation-boundary]") {
    const std::array<LC_HyperbolaData, 8> variants{
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, 1.5, -1.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -.4, .4, true},    LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, 1.5, true},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, .2, 1.2, false},   LC_HyperbolaData{{0, 0}, {3, 0}, .6, -1.2, -.2, false},
        LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, false}, LC_HyperbolaData{{0, 0}, {3, 0}, .6, -3.0, 3.0, true}};
    constexpr std::array<double, 3> scales{1e-3, 1.0, 1e12};
    constexpr std::array<double, 3> translationRatios{1e6, 1e9, 1e12};
    constexpr std::array<double, 6> normalizedDistances{-1.05, 1.05, -1.08, 1.08, -1.09, 1.09};
    const auto firstCache = [](const result::Native& output) {
        if (const auto* spline = std::get_if<RS_SplineData>(&output.ordinary.front()))
            return *spline;
        const auto& segment = std::get<req::Segment>(output.ordinary.front());
        RS_SplineData cache{1, false};
        cache.controlPoints = {segment.start, segment.end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
        return cache;
    };

    std::size_t completedTranslated = 0;
    std::size_t refusedTranslated = 0;
    for (const double scale : scales) {
        CAPTURE(scale);
        for (const double translationRatio : translationRatios) {
            CAPTURE(translationRatio);
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
                const auto& base = variants[variantIndex];
                const LC_HyperbolaData centeredData{{base.center.x * scale, base.center.y * scale, base.center.z},
                                                    {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                                    base.ratio,
                                                    base.angle1,
                                                    base.angle2,
                                                    base.reversed};
                const LC_HyperbolaData translatedData{
                    {centeredData.center.x + translation.x, centeredData.center.y + translation.y, centeredData.center.z},
                    centeredData.majorP,
                    centeredData.ratio,
                    centeredData.angle1,
                    centeredData.angle2,
                    centeredData.reversed};
                const LC_OffsetSourceGeometry centered{centeredData};
                const LC_OffsetSourceGeometry translated{translatedData};
                REQUIRE(centered.isWellFormed());
                REQUIRE(translated.isWellFormed());
                for (const double normalizedDistance : normalizedDistances) {
                    CAPTURE(variantIndex, normalizedDistance);
                    const double signedDistance = normalizedDistance * scale;
                    const LC_OffsetSourceDefinition centeredDefinition{centered, signedDistance, 1e-4, false};
                    const LC_OffsetSourceDefinition translatedDefinition{translated, signedDistance, 1e-4, false};
                    const auto centeredReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{centeredDefinition, {}}});
                    const auto translatedReply = LC_OffsetWorkerKernel::run({token, req::GenerateSource{translatedDefinition, {}}});
                    const auto& centeredOutput = native(centeredReply, 7);
                    const auto& translatedOutput = native(translatedReply, 7);
                    REQUIRE(centeredOutput.engineStatus == LC_CurveOffsetStatus::Ok);
                    REQUIRE(centeredOutput.ordinaryStatus == result::OrdinaryStatus::Complete);
                    REQUIRE_FALSE(centeredOutput.ordinary.empty());

                    if (translatedOutput.engineStatus != LC_CurveOffsetStatus::Ok ||
                        translatedOutput.ordinaryStatus != result::OrdinaryStatus::Complete || translatedOutput.ordinary.empty()) {
                        CHECK(translatedOutput.ordinary.empty());
                        CHECK_FALSE(translatedOutput.changed);
                        ++refusedTranslated;
                        continue;
                    }

                    ++completedTranslated;
                    CHECK(centeredOutput.ordinary.size() == translatedOutput.ordinary.size());
                    const RS_SplineData centeredCache = firstCache(centeredOutput);
                    const RS_SplineData translatedCache = firstCache(translatedOutput);
                    const RS_Spline centeredSpline{nullptr, centeredCache};
                    const RS_Spline translatedSpline{nullptr, translatedCache};
                    const double roundingAllowance =
                        64.0 * std::numeric_limits<double>::epsilon() * std::max(std::abs(translation.x), std::abs(translation.y));
                    const auto centeredEntity = centered.makeEntity();
                    const auto translatedEntity = translated.makeEntity();
                    REQUIRE(centeredEntity);
                    REQUIRE(translatedEntity);
                    const LC_OffsetSourceDefinition centeredWithDistance{centered, signedDistance, 1e-4, false};
                    const LC_OffsetSourceDefinition translatedWithDistance{translated, signedDistance, 1e-4, false};
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(centeredWithDistance, *centeredEntity);
                    const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(translatedWithDistance, *translatedEntity);
                    REQUIRE(centeredOptions);
                    REQUIRE(translatedOptions);
                    const double deviationLimit =
                        4.0 * std::max(centeredOptions->tolerance.requestedGeometry, translatedOptions->tolerance.requestedGeometry) +
                        roundingAllowance;
                    double maximumLocalDeviation = 0.0;
                    for (int sample = 0; sample <= 128; ++sample) {
                        const double parameter = static_cast<double>(sample) / 128.0;
                        const RS_Vector local = centeredSpline.getPointAt(parameter);
                        const RS_Vector world = translatedSpline.getPointAt(parameter);
                        REQUIRE(local.valid);
                        REQUIRE(world.valid);
                        maximumLocalDeviation = std::max(
                            maximumLocalDeviation, std::hypot((world.x - translation.x) - local.x, (world.y - translation.y) - local.y));
                    }
                    CHECK(maximumLocalDeviation <= deviationLimit);

                    for (const auto& [definition, cache, expectedOutput] :
                         {std::tuple{centeredDefinition, centeredCache, &centeredOutput},
                          std::tuple{translatedDefinition, translatedCache, &translatedOutput}}) {
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validation = LC_OffsetWorkerKernel::run({token, req::ValidateSourceCache{cache, definition, {}}});
                        const auto& validated = native(validation, 8);
                        if (expectedOutput->ordinary.size() == 1) {
                            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                            CHECK(validated.changed);
                        }
                        else {
                            CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(validated.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                        CHECK(validated.engineRuns == 1);
                    }
                }
            }
        }
    }
    CHECK(completedTranslated > 0);
    CHECK(completedTranslated + refusedTranslated ==
          scales.size() * translationRatios.size() * variants.size() * normalizedDistances.size());
}

TEST_CASE("legacy thin elliptic arcs offset correctly at a large origin",
          "[lc-offsetcurve][worker-kernel][ellipse][precision][translation]") {
    const RS_EllipseData data{{10000.0, -10000.0},
                              {70.71067811865475505, 70.71067811865474084},
                              0.001, 0.2, 0.0, true};
    RS_Ellipse source{nullptr, data};
    constexpr double distance = 0.0001;
    const auto options = LC_CurveOffset::makeOffsetOptions(source, distance);
    const auto request = LC_CurveOffset::makeDirectionRequest(data.center, distance);
    LC_CurveOffsetCuspIsolationDiagnostics cuspDiagnostics;
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, request, options, LC_CurveOffset::makeDirectSourceBudget(), &cuspDiagnostics);
    CAPTURE(static_cast<int>(result.status),
            static_cast<int>(result.intersectionDiagnostics.stage),
            static_cast<int>(result.intersectionDiagnostics.failureSite),
            static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure),
            result.intersectionDiagnostics.failureDepth,
            result.intersectionDiagnostics.cycleAssemblyEndpointGap,
            result.signedDistance, result.exactSamples, result.branches.size(),
            static_cast<int>(cuspDiagnostics.status), cuspDiagnostics.complete,
            cuspDiagnostics.candidateParameters, cuspDiagnostics.candidateBoxes,
            cuspDiagnostics.stallIntervals,
            cuspDiagnostics.spansVisited, cuspDiagnostics.isolationBoxesVisited,
            cuspDiagnostics.failureSpan, cuspDiagnostics.failureT0, cuspDiagnostics.failureT1,
            static_cast<int>(cuspDiagnostics.failureStage),
            cuspDiagnostics.failingRunBoxes, cuspDiagnostics.failingRunExtent,
            cuspDiagnostics.unclassifiedBoundaries.size());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    REQUIRE_FALSE(cuspDiagnostics.candidateParameters.empty());
    CHECK(std::any_of(cuspDiagnostics.candidateParameters.begin(),
                      cuspDiagnostics.candidateParameters.end(), [&](const double parameter) {
        return parameter == data.angle1 || parameter == data.angle2;
    }));
    CHECK(std::all_of(result.branches.begin(), result.branches.end(), [](const LC_OffsetBranch& branch) {
        return std::all_of(branch.cubicPieces.begin(), branch.cubicPieces.end(), [](const LC_OffsetCubicPiece& piece) {
            return std::all_of(piece.bezier.begin(), piece.bezier.end(), [](const RS_Vector& point) {
                return point.valid && std::isfinite(point.x) && std::isfinite(point.y);
            });
        });
    }));
}

TEST_CASE("ellipse worker preserves detail across combined scale and translation",
          "[lc-offsetcurve][worker-kernel][source-cache][ellipse][precision][combined]") {
    constexpr double tau = 2.0 * M_PI;
    const std::array<RS_EllipseData, 25> variants{
        RS_EllipseData{{2, -3}, {4, 0}, .6, .2, 2.1, false},
        RS_EllipseData{{-1, 2}, {3, 1}, .8, 1.8, .1, true},
        RS_EllipseData{{3, 1}, {2, -1}, 1.4, .3, 2.3, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, 0, tau, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, 0, tau, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI - .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI - .2, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, .4, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, .4, true},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {2, 0}, .2, tau - .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI - .2, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI - .2, true},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {std::sqrt(3.0), 1}, .2, .2, M_PI + .2, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, .4, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, .4, true},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, M_PI + .2, false},
        RS_EllipseData{{0, 0}, {1, std::sqrt(3.0)}, .2, tau - .2, M_PI + .2, true}};
    constexpr std::array<double, 3> scales{1e-3, 1.0, 1e12};
    constexpr std::array<double, 3> translationRatios{1e6, 1e9, 1e12};
    constexpr std::array<double, 4> ordinaryNormalizedDistances{-.4, -.1, .1, .4};
    constexpr std::array<double, 8> thinNormalizedDistances{-.09, -.08, -.07, -.05, .05, .07, .08, .09};
    constexpr std::array<double, 6> partialThinNormalizedDistances{-.09, -.08, -.07, .07, .08, .09};
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData cache{1, false};
        cache.controlPoints = {segment.start, segment.end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
        return cache;
    };

    std::size_t completedPairs = 0;
    std::size_t generationOrToleranceRefusals = 0;
    std::size_t acceptedCaches = 0;
    for (const double scale : scales) {
        CAPTURE(scale);
        for (const double translationRatio : translationRatios) {
          CAPTURE(translationRatio);
          const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
          for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
            CAPTURE(variantIndex);
            const auto& base = variants[variantIndex];
            const RS_EllipseData centeredData{{base.center.x * scale, base.center.y * scale, base.center.z},
                                              {base.majorP.x * scale, base.majorP.y * scale, base.majorP.z},
                                              base.ratio, base.angle1, base.angle2, base.reversed};
            const RS_EllipseData translatedData{{centeredData.center.x + translation.x,
                                                 centeredData.center.y + translation.y, centeredData.center.z},
                                                centeredData.majorP, centeredData.ratio, centeredData.angle1,
                                                centeredData.angle2, centeredData.reversed};
            const LC_OffsetSourceGeometry centered{centeredData};
            const LC_OffsetSourceGeometry translated{translatedData};
            REQUIRE(centered.isWellFormed());
            REQUIRE(translated.isWellFormed());
            const auto centeredEntity = centered.makeEntity();
            const auto translatedEntity = translated.makeEntity();
            REQUIRE(centeredEntity);
            REQUIRE(translatedEntity);
            const bool thin = base.ratio == .2;
            const bool thinFull = thin && base.angle1 == 0.0 &&
                (base.angle2 == tau || base.angle2 == 0.0);
            std::vector<double> distances;
            if (thinFull) {
                distances.assign(thinNormalizedDistances.begin(), thinNormalizedDistances.end());
            } else if (thin) {
                distances.assign(partialThinNormalizedDistances.begin(), partialThinNormalizedDistances.end());
            } else {
                distances.assign(ordinaryNormalizedDistances.begin(), ordinaryNormalizedDistances.end());
            }

            for (const double normalizedDistance : distances) {
                CAPTURE(normalizedDistance);
                const double signedDistance = normalizedDistance * scale;
                const LC_OffsetSourceDefinition centeredDefinition{centered, signedDistance, 1e-4, false};
                const LC_OffsetSourceDefinition translatedDefinition{translated, signedDistance, 1e-4, false};
                const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(centeredDefinition, *centeredEntity);
                const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(translatedDefinition, *translatedEntity);

                const auto centeredReply = LC_OffsetWorkerKernel::run(
                    {token, req::GenerateSource{centeredDefinition, {}}});
                const auto& centeredOutput = native(centeredReply, 7);
                const auto translatedReply = LC_OffsetWorkerKernel::run(
                    {token, req::GenerateSource{translatedDefinition, {}}});
                const auto& translatedOutput = native(translatedReply, 7);
                const auto generated = [](const result::Native& output) {
                    return output.engineStatus == LC_CurveOffsetStatus::Ok &&
                           output.ordinaryStatus == result::OrdinaryStatus::Complete &&
                           !output.ordinary.empty();
                };
                const bool centeredGenerated = generated(centeredOutput);
                const bool translatedGenerated = generated(translatedOutput);
                const auto validateOutput = [&](const LC_OffsetSourceDefinition& definition,
                                                const auto& options,
                                                const result::Native& output) {
                    if (!generated(output)) return;
                    const auto cache = asSpline(output.ordinary.front());
                    const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                    const auto validation = LC_OffsetWorkerKernel::run(
                        {token, req::ValidateSourceCache{cache, definition, {}}});
                    const auto& validated = native(validation, 8);
                    if (output.ordinary.size() == 1) {
                        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                        CHECK(validated.changed);
                        ++acceptedCaches;
                    } else {
                        CHECK(validated.refusal != LC_OffsetCurveRefusal::None);
                        CHECK_FALSE(validated.changed);
                        CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                    }
                    CHECK(validated.engineRuns == 1);
                };
                validateOutput(centeredDefinition, centeredOptions, centeredOutput);
                validateOutput(translatedDefinition, translatedOptions, translatedOutput);
                if (!centeredGenerated || !translatedGenerated) {
                    if (!centeredGenerated) {
                        CHECK(centeredOutput.ordinary.empty());
                        CHECK_FALSE(centeredOutput.changed);
                    }
                    if (!translatedGenerated) {
                        CHECK(translatedOutput.ordinary.empty());
                        CHECK_FALSE(translatedOutput.changed);
                    }
                    ++generationOrToleranceRefusals;
                    continue;
                }

                if (!centeredOptions ||
                    centeredOutput.ordinary.size() != translatedOutput.ordinary.size()) {
                    ++generationOrToleranceRefusals;
                    continue;
                }
                ++completedPairs;

                if (centeredOutput.ordinary.size() == translatedOutput.ordinary.size()) {
                    const double roundingAllowance = 64.0 * std::numeric_limits<double>::epsilon() *
                        std::max(std::abs(translation.x), std::abs(translation.y));
                    const double translatedTolerance = translatedOptions
                        ? translatedOptions->tolerance.requestedGeometry
                        : centeredOptions->tolerance.requestedGeometry;
                    const double deviationLimit = 4.0 * std::max(centeredOptions->tolerance.requestedGeometry,
                                                                  translatedTolerance) + roundingAllowance;
                    std::vector<RS_Spline> centeredSplines;
                    std::vector<RS_Spline> translatedSplines;
                    centeredSplines.reserve(centeredOutput.ordinary.size());
                    translatedSplines.reserve(translatedOutput.ordinary.size());
                    for (std::size_t branch = 0; branch < centeredOutput.ordinary.size(); ++branch) {
                        centeredSplines.emplace_back(nullptr, asSpline(centeredOutput.ordinary[branch]));
                        translatedSplines.emplace_back(nullptr, asSpline(translatedOutput.ordinary[branch]));
                    }
                    const auto deviation = [&](const RS_Spline& localSpline, const RS_Spline& worldSpline,
                                               const bool reverse) {
                        double maximum = 0.0;
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double parameter = static_cast<double>(sample) / 128.0;
                            const RS_Vector local = localSpline.getPointAt(parameter);
                            const RS_Vector world = worldSpline.getPointAt(reverse ? 1.0 - parameter : parameter);
                            REQUIRE(local.valid);
                            REQUIRE(world.valid);
                            maximum = std::max(maximum, std::hypot((world.x - translation.x) - local.x,
                                                                   (world.y - translation.y) - local.y));
                        }
                        return maximum;
                    };
                    std::vector<bool> matched(translatedSplines.size(), false);
                    double maximumMatchedDeviation = 0.0;
                    for (const RS_Spline& localSpline : centeredSplines) {
                        double bestDeviation = std::numeric_limits<double>::infinity();
                        std::size_t bestIndex = translatedSplines.size();
                        for (std::size_t candidate = 0; candidate < translatedSplines.size(); ++candidate) {
                            if (matched[candidate]) continue;
                            const double forward = deviation(localSpline, translatedSplines[candidate], false);
                            const double reverse = deviation(localSpline, translatedSplines[candidate], true);
                            const double candidateDeviation = std::min(forward, reverse);
                            if (candidateDeviation < bestDeviation) {
                                bestDeviation = candidateDeviation;
                                bestIndex = candidate;
                            }
                        }
                        REQUIRE(bestIndex < translatedSplines.size());
                        matched[bestIndex] = true;
                        maximumMatchedDeviation = std::max(maximumMatchedDeviation, bestDeviation);
                    }
                    CHECK(maximumMatchedDeviation <= deviationLimit);
                }
            }
          }
        }
    }
    CHECK(completedPairs + generationOrToleranceRefusals == scales.size() *
          translationRatios.size() *
          (3 * ordinaryNormalizedDistances.size() + 6 * thinNormalizedDistances.size() +
           16 * partialThinNormalizedDistances.size()));
    CHECK(completedPairs > 0);
    CHECK(acceptedCaches > 0);
}

TEST_CASE("spline worker preserves cache detail across scale and translation",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant][precision][combined]") {
    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    rational.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    rational.weights = {1, .6, 1.8, .8, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    cubic.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    cubic.weights = {1, .7, 1.4, .9, 1.6, 1};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, 0}};
    fitPoints.fitTolerance = 1e-6;
    const std::array<LC_OffsetSourceGeometry, 3> variants{
        LC_OffsetSourceGeometry{rational}, LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{fitPoints}};
    constexpr std::array<double, 2> scales{1.0, 1e3};
    constexpr std::array<double, 2> translationRatios{1e6, 1e9};
    constexpr std::array<double, 4> normalizedDistances{-.4, -.1, .1, .4};
    const auto transformPoint = [](RS_Vector& point, const double scale,
                                   const RS_Vector& translation) {
        point.x = point.x * scale + translation.x;
        point.y = point.y * scale + translation.y;
        point.z *= scale;
    };
    const auto transform = [&](LC_OffsetSourceGeometry source, const double scale,
                               const RS_Vector& translation) {
        std::visit([&](auto& data) {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, RS_SplineData>) {
                for (auto& point : data.controlPoints) transformPoint(point, scale, translation);
                for (auto& point : data.fitPoints) transformPoint(point, scale, translation);
            } else if constexpr (std::is_same_v<T, LC_SplinePointsData>) {
                for (auto& point : data.controlPoints) transformPoint(point, scale, translation);
                for (auto& point : data.splinePoints) transformPoint(point, scale, translation);
            }
        }, source.value);
        return source;
    };
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData cache{1, false};
        cache.controlPoints = {segment.start, segment.end};
        cache.knotslist = {0, 0, 1, 1};
        cache.weights = {1, 1};
        return cache;
    };

    std::size_t completedPairs = 0;
    std::size_t symmetricRefusals = 0;
    std::size_t acceptedCaches = 0;
    for (std::size_t variantIndex = 0; variantIndex < variants.size(); ++variantIndex) {
        const auto& base = variants[variantIndex];
        CAPTURE(variantIndex);
        for (const double scale : scales) {
            CAPTURE(scale);
            for (const double translationRatio : translationRatios) {
                CAPTURE(translationRatio);
                const RS_Vector translation{translationRatio * scale,
                                            -translationRatio * scale};
                const auto centered = transform(base, scale, RS_Vector{0, 0});
                const auto translated = transform(base, scale, translation);
                REQUIRE(centered.isWellFormed());
                REQUIRE(translated.isWellFormed());
                CHECK(centered.kind() == base.kind());
                CHECK(translated.kind() == base.kind());
                if (const auto* source = std::get_if<RS_SplineData>(&base.value)) {
                    const auto* local = std::get_if<RS_SplineData>(&centered.value);
                    const auto* world = std::get_if<RS_SplineData>(&translated.value);
                    REQUIRE(local); REQUIRE(world);
                    CHECK(local->degree == source->degree);
                    CHECK(world->degree == source->degree);
                    CHECK(local->knotslist == source->knotslist);
                    CHECK(world->knotslist == source->knotslist);
                    CHECK(local->weights == source->weights);
                    CHECK(world->weights == source->weights);
                } else {
                    const auto& baseFit = std::get<LC_SplinePointsData>(base.value);
                    const auto& local = std::get<LC_SplinePointsData>(centered.value);
                    const auto& world = std::get<LC_SplinePointsData>(translated.value);
                    CHECK(local.useControlPoints == baseFit.useControlPoints);
                    CHECK(world.useControlPoints == baseFit.useControlPoints);
                    CHECK(local.fitTangentsConstrained == baseFit.fitTangentsConstrained);
                    CHECK(world.fitTangentsConstrained == baseFit.fitTangentsConstrained);
                    CHECK(local.fitTolerance == baseFit.fitTolerance);
                    CHECK(world.fitTolerance == baseFit.fitTolerance);
                }

                const auto centeredEntity = centered.makeEntity();
                const auto translatedEntity = translated.makeEntity();
                REQUIRE(centeredEntity); REQUIRE(translatedEntity);
                for (const double normalizedDistance : normalizedDistances) {
                    CAPTURE(normalizedDistance);
                    const double signedDistance = normalizedDistance * scale;
                    const LC_OffsetSourceDefinition centeredDefinition{
                        centered, signedDistance, 1e-4, false};
                    const LC_OffsetSourceDefinition translatedDefinition{
                        translated, signedDistance, 1e-4, false};
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(
                        centeredDefinition, *centeredEntity);
                    const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(
                        translatedDefinition, *translatedEntity);
                    REQUIRE(centeredOptions); REQUIRE(translatedOptions);

                    const auto centeredReply = LC_OffsetWorkerKernel::run(
                        {token, req::GenerateSource{centeredDefinition, {}}});
                    const auto& centeredOutput = native(centeredReply, 7);
                    const auto translatedReply = LC_OffsetWorkerKernel::run(
                        {token, req::GenerateSource{translatedDefinition, {}}});
                    const auto& translatedOutput = native(translatedReply, 7);
                    CHECK(centeredOutput.engineStatus == translatedOutput.engineStatus);
                    CHECK(centeredOutput.ordinaryStatus == translatedOutput.ordinaryStatus);
                    CHECK(centeredOutput.ordinary.size() == translatedOutput.ordinary.size());

                    const auto generated = [](const result::Native& output) {
                        return output.engineStatus == LC_CurveOffsetStatus::Ok &&
                            output.ordinaryStatus == result::OrdinaryStatus::Complete &&
                            !output.ordinary.empty();
                    };
                    const bool centeredGenerated = generated(centeredOutput);
                    const bool translatedGenerated = generated(translatedOutput);
                    CHECK(centeredGenerated == translatedGenerated);
                    if (!centeredGenerated || !translatedGenerated) {
                        CHECK(centeredOutput.ordinary.empty());
                        CHECK(translatedOutput.ordinary.empty());
                        CHECK_FALSE(centeredOutput.changed);
                        CHECK_FALSE(translatedOutput.changed);
                        ++symmetricRefusals;
                        continue;
                    }
                    ++completedPairs;

                    std::vector<RS_Spline> centeredSplines;
                    std::vector<RS_Spline> translatedSplines;
                    for (const auto& item : centeredOutput.ordinary)
                        centeredSplines.emplace_back(nullptr, asSpline(item));
                    for (const auto& item : translatedOutput.ordinary)
                        translatedSplines.emplace_back(nullptr, asSpline(item));
                    std::vector<bool> matched(translatedSplines.size(), false);
                    const double roundingAllowance = 64.0 * std::numeric_limits<double>::epsilon() *
                        std::max(std::abs(translation.x), std::abs(translation.y));
                    const double deviationLimit = 4.0 * std::max(
                        centeredOptions->tolerance.requestedGeometry,
                        translatedOptions->tolerance.requestedGeometry) + roundingAllowance;
                    const auto deviation = [&](const RS_Spline& local, const RS_Spline& world,
                                               const bool reverse) {
                        double maximum = 0.0;
                        for (int sample = 0; sample <= 128; ++sample) {
                            const double parameter = static_cast<double>(sample) / 128.0;
                            const RS_Vector p = local.getPointAt(parameter);
                            const RS_Vector q = world.getPointAt(reverse ? 1.0 - parameter : parameter);
                            REQUIRE(p.valid); REQUIRE(q.valid);
                            maximum = std::max(maximum,
                                std::hypot((q.x - translation.x) - p.x,
                                           (q.y - translation.y) - p.y));
                        }
                        return maximum;
                    };
                    for (const auto& local : centeredSplines) {
                        double best = std::numeric_limits<double>::infinity();
                        std::size_t bestIndex = translatedSplines.size();
                        for (std::size_t candidate = 0; candidate < translatedSplines.size(); ++candidate) {
                            if (matched[candidate]) continue;
                            const double candidateDeviation = std::min(
                                deviation(local, translatedSplines[candidate], false),
                                deviation(local, translatedSplines[candidate], true));
                            if (candidateDeviation < best) {
                                best = candidateDeviation;
                                bestIndex = candidate;
                            }
                        }
                        REQUIRE(bestIndex < translatedSplines.size());
                        matched[bestIndex] = true;
                        CHECK(best <= deviationLimit);
                    }

                    for (const auto& item : centeredOutput.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validation = LC_OffsetWorkerKernel::run(
                            {token, req::ValidateSourceCache{cache, centeredDefinition, {}}});
                        const auto& checked = native(validation, 8);
                        if (centeredOutput.ordinary.size() == 1) {
                            CHECK(checked.refusal == LC_OffsetCurveRefusal::None);
                            CHECK(checked.changed);
                            ++acceptedCaches;
                        } else {
                            CHECK(checked.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(checked.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }
                    for (const auto& item : translatedOutput.ordinary) {
                        auto cache = asSpline(item);
                        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                        const auto validation = LC_OffsetWorkerKernel::run(
                            {token, req::ValidateSourceCache{cache, translatedDefinition, {}}});
                        const auto& checked = native(validation, 8);
                        if (translatedOutput.ordinary.size() == 1) {
                            CHECK(checked.refusal == LC_OffsetCurveRefusal::None);
                            CHECK(checked.changed);
                            ++acceptedCaches;
                        } else {
                            CHECK(checked.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                            CHECK_FALSE(checked.changed);
                            CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                        }
                    }
                }
            }
        }
    }
    CHECK(completedPairs + symmetricRefusals == variants.size() * scales.size() *
          translationRatios.size() * normalizedDistances.size());
    CHECK(completedPairs > 0);
    CHECK(acceptedCaches > 0);
}

TEST_CASE("polyline cache promotion preserves mixed segment orientation and offset side",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline]") {
    const std::array<LC_OffsetPolylineData, 2> variants{
        LC_OffsetPolylineData{{0, 0}, {2, 2}, false, {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}},
        LC_OffsetPolylineData{{2, 2}, {0, 0}, false, {RS_LineData{{2, 2}, {2, 0}}, RS_ArcData{{1, 0}, 1, 0, M_PI, true}}}};
    for (const auto& data : variants) {
        CAPTURE(data.startpoint.x, data.startpoint.y, data.endpoint.x, data.endpoint.y);
        const LC_OffsetSourceGeometry source{data};
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.25, .25}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        }
    }
}

TEST_CASE("convex linear polyline outward offsets retain exact round joins in either orientation",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline][convex][round-join]") {
    const std::array<RS_Vector, 5> ccw{{{0, 0}, {4, 0}, {5, 2}, {3, 4}, {-1, 2}}};
    for (const bool clockwise : {false, true}) {
        std::vector<RS_Vector> vertices(ccw.begin(), ccw.end());
        if (clockwise) std::reverse(vertices.begin(), vertices.end());
        LC_OffsetPolylineData data;
        data.startpoint = vertices.front();
        data.endpoint = vertices.front();
        data.closed = true;
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            data.segments.emplace_back(RS_LineData{vertices[i], vertices[(i + 1) % vertices.size()]});
        }
        const LC_OffsetSourceGeometry source{data};
        REQUIRE(source.isWellFormed());
        const double signedDistance = clockwise ? .2 : -.2;
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
        const req::Request request{token, req::GenerateSource{definition, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& generated = native(reply, 7);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE(generated.ordinary.size() == 1);
        const auto* cacheData = std::get_if<RS_SplineData>(&generated.ordinary.front());
        REQUIRE(cacheData);
        RS_Spline cache{nullptr, *cacheData};

        for (int sample = 0; sample <= 256; ++sample) {
            const RS_Vector point = cache.getPointAt(static_cast<double>(sample) / 256.0);
            REQUIRE(point.valid);
            double distance = std::numeric_limits<double>::infinity();
            for (std::size_t edge = 0; edge < vertices.size(); ++edge) {
                const RS_Vector start = vertices[edge];
                const RS_Vector direction = vertices[(edge + 1) % vertices.size()] - start;
                const double lengthSquared = direction.squared();
                const double projection = std::clamp(
                    ((point.x - start.x) * direction.x + (point.y - start.y) * direction.y) /
                        lengthSquared,
                    0.0, 1.0);
                const RS_Vector nearest = start + direction * projection;
                distance = std::min(distance, point.distanceTo(nearest));
            }
            CHECK(std::abs(distance - .2) < 1e-4);
        }

        const req::Request validation{token, req::ValidateSourceCache{*cacheData, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validation);
        const auto& validated = native(validationReply, 8);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
    }
}

TEST_CASE("open polyline worker generation and cache admission follow output topology",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline][open][side]") {
    const double pi = std::acos(-1.0);
    const std::array<LC_OffsetPolylineData, 4> variants{
        LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, pi, 0, false}, RS_LineData{{2, 0}, {2, 2}}}},
        LC_OffsetPolylineData{{2, 2}, {0, 0}, false,
            {RS_LineData{{2, 2}, {2, 0}}, RS_ArcData{{1, 0}, 1, 0, pi, true}}},
        LC_OffsetPolylineData{{0, 0}, {4, 2}, false,
            {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
             RS_LineData{{2, 2}, {4, 2}}}},
        LC_OffsetPolylineData{{1, 0}, {-1, 0}, false,
            {RS_ArcData{{0, 0}, 1, 0, pi / 2, false},
             RS_ArcData{{0, 0}, 1, pi / 2, pi, false}}}
    };

    for (std::size_t variant = 0; variant < variants.size(); ++variant) {
        const LC_OffsetSourceGeometry source{variants[variant]};
        CAPTURE(variant);
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.25, .25}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token,
                req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            const auto generatedWire = result::encode(generationReply, generationRequest);
            REQUIRE(generatedWire);
            const auto generatedRoundTrip = result::decode(*generatedWire, generationRequest);
            REQUIRE(generatedRoundTrip);

            RS_SplineData candidate;
            const bool singleSpline = generated.ordinary.size() == 1 &&
                std::holds_alternative<RS_SplineData>(generated.ordinary.front());
            if (singleSpline) {
                candidate = std::get<RS_SplineData>(generated.ordinary.front());
            } else if (const auto* segment =
                           std::get_if<req::Segment>(&generated.ordinary.front())) {
                candidate.degree = 1;
                candidate.controlPoints = {segment->start, segment->end};
                candidate.knotslist = {0, 0, 1, 1};
                candidate.weights = {1, 1};
            }

            const req::Request validationRequest{token,
                req::ValidateSourceCache{candidate, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.engineRuns == 1);
            if (singleSpline && validated.refusal == LC_OffsetCurveRefusal::None) {
                CHECK(validated.changed);
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                CHECK_FALSE(validated.curve);
            }
            const auto validationWire = result::encode(validationReply, validationRequest);
            REQUIRE(validationWire);
            CHECK(result::decode(*validationWire, validationRequest));
        }
    }
}

TEST_CASE("closed polyline cache promotion or refusal covers line and arc chains on both sides",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline]") {
    const double quarterTurn = M_PI / 2.0;
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, 0.2);
    mixedBulgePolyline.addVertex({8, 0}, -0.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgeSource = LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgeSource);
    REQUIRE(mixedBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto& mixedBulgeData = std::get<LC_OffsetPolylineData>(mixedBulgeSource->value);
    REQUIRE(mixedBulgeData.closed);
    REQUIRE(mixedBulgeData.segments.size() == 4);
    const std::array<LC_OffsetPolylineData, 3> variants{
        LC_OffsetPolylineData{
            {0, 0},
            {0, 0},
            true,
            {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}}, RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}},
        LC_OffsetPolylineData{{2, 0},
                              {2, 0},
                              true,
                              {RS_ArcData{{0, 0}, 2, 0, quarterTurn, false}, RS_ArcData{{0, 0}, 2, quarterTurn, M_PI, false},
                               RS_ArcData{{0, 0}, 2, M_PI, 3 * quarterTurn, false},
                               RS_ArcData{{0, 0}, 2, 3 * quarterTurn, 2 * M_PI, false}}},
        mixedBulgeData};
    for (const auto& data : variants) {
        const LC_OffsetSourceGeometry source{data};
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.25, .25}) {
            CAPTURE(signedDistance, data.segments.size());
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            RS_SplineData cache;
            if (const auto* spline = std::get_if<RS_SplineData>(&generated.ordinary.front())) {
                cache = *spline;
            } else {
                const auto& segment = std::get<req::Segment>(generated.ordinary.front());
                cache.degree = 1;
                cache.controlPoints = {segment.start, segment.end};
                cache.knotslist = {0, 0, 1, 1};
                cache.weights = {1, 1};
            }
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            if (generated.ordinary.size() == 1 &&
                std::holds_alternative<RS_SplineData>(generated.ordinary.front())) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
            } else {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
          }
        }
    }
}
