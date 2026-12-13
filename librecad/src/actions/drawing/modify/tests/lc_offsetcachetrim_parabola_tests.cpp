/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trim Two on parabola and cusp caches across transformed frames.

#include "lc_offsetcachetrim_action_fixture.h"

TEST_CASE("T Trim Two trims reconstructed parabolas across transformed frames "
          "with undo and redo",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][from-"
          "four-points][trim-two][offset-trim-profile-reconstructed-parabola]") {
  struct Frame {
    double scale;
    double angle;
    RS_Vector translation;
    bool reversed;
    bool denseEnd;
    unsigned profile;
    bool expectLimitRefusal;
    bool allowAmbiguousCandidate = false;
    bool oppositeEndClustered = false;
    bool interiorAsymmetric = false;
    bool interiorBalanced = false;
    bool towardCentre = false;
  };
  const std::array<Frame, 86> frames{{
      {1.0, 0.0, {}, false, false, 0, false},
      {1e-6, 0.0, {}, false, false, 0, false},
      {1e6, 0.0, {}, false, false, 0, false},
      {1e-2, 0.6435011088, {1e6, -2e6}, true, false, 0, false},
      {1.0, 0.0, {}, false, true, 0, false},
      {1e-3, 0.0, {}, false, true, 0, false},
      {1e-2, 0.0, {}, false, true, 0, false},
      {1e3, 0.0, {}, false, true, 0, false},
      {1e2, 0.0, {}, false, true, 0, false},
      {1e-5, 0.0, {}, false, true, 0, false},
      {1e-4, 0.0, {}, false, true, 0, false},
      {1e6, 0.0, {}, false, true, 0, false},
      {1e-6, 0.0, {}, false, true, 0, true},
      {1e-6, 0.0, {}, false, true, 1, true},
      {1e-3, 0.0, {}, false, true, 1, false},
      {1e-2, 0.0, {}, false, true, 1, false},
      {1.0, 0.0, {}, false, true, 1, false},
      {1e2, 0.0, {}, false, true, 1, false},
      {1e3, 0.0, {}, false, true, 1, false},
      {1e-5, 0.0, {}, false, true, 1, true},
      {2e-5, 0.0, {}, false, true, 1, false},
      {5e-5, 0.0, {}, false, true, 1, false},
      {1e-4, 0.0, {}, false, true, 1, false},
      {1e6, 0.0, {}, false, true, 1, false},
      {1e-6, 0.0, {}, false, true, 2, true},
      {1e-3, 0.0, {}, false, true, 2, false},
      {1e-2, 0.0, {}, false, true, 2, false},
      {1.0, 0.0, {}, false, true, 2, false},
      {1e2, 0.0, {}, false, true, 2, false},
      {1e3, 0.0, {}, false, true, 2, false},
      {1e-5, 0.0, {}, false, true, 2, false},
      {1e-4, 0.0, {}, false, true, 2, false},
      {1e6, 0.0, {}, false, true, 2, false},
      {1e-2, 0.6435011088, {1e5, -2e5}, true, true, 0, false, true},
      {1e-2, 0.6435011088, {1e5, -2e5}, true, true, 1, false, true},
      {1e-2, 0.6435011088, {1e5, -2e5}, true, true, 2, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 0, false, false, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 1, false, false, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, true, 2, false, false, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, false, 0, false, true, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, false, 0, false, true, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, false, 0, false, true, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, false, 0, false, true, false, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, false, 1, false, true, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, false, 1, false, true, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, false, 1, false, true, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, false, 1, false, true, false, false, true},
      {1e-3, 0.6435011087932844, {1e6, -2e6}, true, false, 2, false, true, false, false, true},
      {1e-2, 0.6435011087932844, {1e6, -2e6}, true, false, 2, false, true, false, false, true},
      {1e-1, 0.6435011087932844, {1e6, -2e6}, true, false, 2, false, true, false, false, true},
      {1.0, 0.6435011087932844, {1e6, -2e6}, true, false, 2, false, true, false, false, true},
      {1.0, 0.6435011087932844, {1e9, -2e9}, true, false, 2, false, true, false, false, true},
      {1.0, 0.6435011087932844, {1e9, -2e9}, true, false, 2, false, true, false, false, true, true},
  }};
  const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_RECONSTRUCTED_PARABOLA_PROFILE");
  bool profileValid = true;
  const int requestedProfile = pinProfile
      ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_RECONSTRUCTED_PARABOLA_PROFILE", &profileValid)
      : 0;
  REQUIRE(profileValid);
  REQUIRE((!pinProfile || (requestedProfile >= 0 &&
                           requestedProfile < static_cast<int>(frames.size()))));
  for (const Frame &frame : frames) {
    const auto profileIndex = static_cast<int>(&frame - frames.data());
    if (pinProfile && profileIndex != requestedProfile) continue;
    CAPTURE(profileIndex);
    CAPTURE(frame.scale, frame.angle, frame.translation.x,
            frame.translation.y, frame.reversed, frame.denseEnd,
            frame.profile, frame.expectLimitRefusal,
            frame.allowAmbiguousCandidate, frame.oppositeEndClustered,
            frame.interiorAsymmetric, frame.interiorBalanced,
            frame.towardCentre);
    const double scale = frame.scale;
    const double angle = frame.angle;
    const RS_Vector translation = frame.translation;
    const auto mapPoint = [&](RS_Vector point) {
      point *= scale;
      return RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                       std::sin(angle) * point.x + std::cos(angle) * point.y} +
             translation;
    };
    Drawing<true> f;
    const double zoom = 15.0 / scale;
    const double viewportX = 320.0 - translation.x * zoom;
    const double viewportY = 240.0 - translation.y * zoom;
    if (viewportX >= std::numeric_limits<int>::min() &&
        viewportX <= std::numeric_limits<int>::max() &&
        viewportY >= std::numeric_limits<int>::min() &&
        viewportY <= std::numeric_limits<int>::max()) {
      f.view.getViewPort()->setSize(640, 480);
      f.view.getViewPort()->setOffsetAndFactor(qRound(viewportX),
                                                qRound(viewportY), zoom);
    }
    RS_Ellipse seed(nullptr,
                    RS_EllipseData{{0, 0}, {scale, 0}, 1, 0, .1, false});
    const double offsetDistance = 0.5 * scale;
    auto initial = LC_OffsetCurve::create(seed, offsetDistance,
                                           frame.towardCentre);
    REQUIRE(initial);
    auto *previous = initial.entity.release();
    f.graphic.addEntity(previous);

    std::array<RS_Vector, 3> controls{{{-10, 5}, {0, -5}, {10, 5}}};
    if (frame.denseEnd) {
      const std::array<std::array<RS_Vector, 3>, 3> profiles{{
          {{{-2.0, 1.0}, {0.0, -1.0}, {2.0, 1.0}}},
          {{{-1.6, 0.8}, {0.3, -0.7}, {2.2, 1.5}}},
          {{{0.0, 0.0}, {1.0, 2.0}, {2.2, 0.4}}},
      }};
      controls = profiles[frame.profile];
    }
    const auto pointAt = [&](const double t) {
      const double oneMinusT = 1.0 - t;
      return mapPoint(controls[0] * (oneMinusT * oneMinusT) +
                      controls[1] * (2.0 * oneMinusT * t) +
                      controls[2] * (t * t));
    };
    const std::array<double, 4> sampleParameters = frame.interiorAsymmetric
        ? std::array<double, 4>{{0.05, 0.2, 0.65, 0.95}}
        : frame.interiorBalanced
        ? std::array<double, 4>{{0.1, 0.3, 0.7, 0.9}}
        : frame.denseEnd
        ? (frame.oppositeEndClustered
               ? std::array<double, 4>{{0.0, 0.98, 0.999, 1.0}}
               : std::array<double, 4>{{0.0, 0.95, 0.995, 1.0}})
        : std::array<double, 4>{{0.0, 0.3, 0.7, 1.0}};
    std::vector<RS_Vector> samples;
    for (const double parameter : sampleParameters)
      samples.push_back(pointAt(parameter));
    if (frame.reversed)
      std::reverse(samples.begin(), samples.end());
    std::array<RS_Vector, 3> expectedControls;
    std::transform(controls.begin(), controls.end(), expectedControls.begin(),
                   mapPoint);
    const auto candidates = LC_ParabolaData::From4Points(samples);
    REQUIRE_FALSE(candidates.empty());
    const std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
    auto candidate = std::find_if(
        candidates.begin(), candidates.end(), [&](const auto &value) {
          if (!value.isValid())
            return false;
          if (frame.denseEnd) {
            const double tolerance = std::max(
                1e-8 * scale,
                16.0 * std::numeric_limits<double>::epsilon() *
                    std::max(std::abs(translation.x),
                             std::abs(translation.y)));
            return std::all_of(
                independentParameters.begin(), independentParameters.end(),
                [&](const double t) {
                  const RS_Vector expected = pointAt(t);
                  return value.fromX(value.findX(expected)).distanceTo(expected) <=
                         tolerance;
                });
          }
          const double tolerance = std::max(
              1e-8 * scale,
              16.0 * std::numeric_limits<double>::epsilon() *
                  std::max(std::abs(translation.x), std::abs(translation.y)));
          const bool forward = std::equal(
              value.m_controlPoints.begin(), value.m_controlPoints.end(),
              expectedControls.begin(),
              [tolerance](const RS_Vector &actual, const RS_Vector &expected) {
                return actual.distanceTo(expected) <= tolerance;
              });
          const bool reversed = std::equal(
              value.m_controlPoints.begin(), value.m_controlPoints.end(),
              expectedControls.rbegin(),
              [tolerance](const RS_Vector &actual, const RS_Vector &expected) {
                return actual.distanceTo(expected) <= tolerance;
              });
          return forward || reversed;
        });
    if (frame.oppositeEndClustered)
      CHECK(candidate == candidates.end());
    if (candidate == candidates.end() && frame.allowAmbiguousCandidate) {
      const double tolerance = std::max(
          1e-8 * scale,
          16.0 * std::numeric_limits<double>::epsilon() *
              std::max(std::abs(translation.x), std::abs(translation.y)));
      candidate = std::find_if(
          candidates.begin(), candidates.end(), [&](const auto &value) {
            if (!value.isValid())
              return false;
            return std::all_of(samples.begin(), samples.end(),
                [&](const RS_Vector &sample) {
                  return value.fromX(value.findX(sample)).distanceTo(sample) <=
                         tolerance;
                });
          });
    }
    REQUIRE(candidate != candidates.end());

    auto *parabola = new LC_Parabola(&f.graphic, *candidate);
    f.graphic.addEntity(parabola);
    f.graphic.select(QList<RS_Entity *>{previous}, true);
    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
    update.use(parabola);
    lc::test::awaitUpdate(update);
    REQUIRE(update.lastReport().updated == 1);
    REQUIRE(previous->isDeleted());

    LC_OffsetCurve *native = nullptr;
    for (RS_Entity *entity : live(f.graphic)) {
      if (entity->rtti() != RS2::EntityOffsetCurve)
        continue;
      REQUIRE(native == nullptr);
      native = dynamic_cast<LC_OffsetCurve *>(entity);
    }
    REQUIRE(native);
    REQUIRE(native->sourceDefinition());
    REQUIRE(native->sourceDefinition()->source.kind() ==
            LC_OffsetSourceGeometry::Kind::Parabola);
    const auto *retainedSource =
        std::get_if<LC_ParabolaData>(&native->sourceDefinition()->source.value);
    REQUIRE(retainedSource);
    for (std::size_t i = 0; i < retainedSource->m_controlPoints.size(); ++i)
      CHECK(retainedSource->m_controlPoints[i].distanceTo(
                candidate->m_controlPoints[i]) == 0.0);

    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() >= 2);
    const double parameter = (breaks.front() + breaks[1]) * .5;
    const RS_Vector intersection = native->getPointAt(parameter);
    const double step = std::max(1e-7, (breaks[1] - breaks.front()) * 1e-5);
    RS_Vector tangent = native->getPointAt(parameter + step) -
                        native->getPointAt(parameter - step);
    REQUIRE(tangent.magnitude() >
            std::numeric_limits<double>::epsilon() * scale);
    tangent /= tangent.magnitude();
    const RS_Vector normal{-tangent.y, tangent.x};
    const double radius = .1 * scale;
    const RS_Vector circleCenter = intersection + tangent * radius;
    auto *cutter =
        new RS_Circle(&f.graphic, RS_CircleData{circleCenter, radius});
    f.graphic.addEntity(cutter);
    const RS_Vector nativePick =
        native->getPointAt(parameter + (breaks[1] - breaks.front()) * .1);
    const RS_Vector cutterPick = circleCenter + normal * radius;
    const auto nativeBefore = trimGeometry(*native);
    const auto cutterBefore = trimGeometry(*cutter);

    if (frame.expectLimitRefusal) {
      LC_DocumentModificationBatch refusedBatch;
      const auto refused = RS_Modification::trimStoredCache(
          f.graphic, *native, nativePick, *cutter, cutterPick, true,
          refusedBatch);
      CHECK_FALSE(refused.result);
      REQUIRE(refused.cacheRefusal);
      CHECK(*refused.cacheRefusal == LC_OffsetCacheTrim::Refusal::LimitExceeded);
      CHECK(refusedBatch.entitiesToAdd.empty());

      f.action->click(nativePick);
      REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
      f.action->hover(cutterPick);
      f.action->waitForTrim();
      CHECK(trimPreview(*f.action->m_preview).empty());
      const auto entityCount = f.graphic.count();
      const auto undoEpoch = f.graphic.undoStateEpoch();
      f.action->click(cutterPick);
      CHECK_FALSE(f.action->pending());
      CHECK(f.graphic.count() == entityCount);
      CHECK(f.graphic.undoStateEpoch() == undoEpoch);
      CHECK_FALSE(native->isDeleted());
      CHECK_FALSE(cutter->isDeleted());
      CHECK(trimGeometry(*native) == nativeBefore);
      CHECK(trimGeometry(*cutter) == cutterBefore);
      continue;
    }

    f.action->click(nativePick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    f.action->hover(cutterPick);
    f.action->waitForTrim();
    const auto preview = trimPreview(*f.action->m_preview);
    REQUIRE_FALSE(preview.empty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);

    f.action->click(cutterPick);
    REQUIRE(native->isDeleted());
    REQUIRE(cutter->isDeleted());
    std::vector<RS_Entity *> fragments;
    std::vector<std::string> committed;
    for (RS_Entity *entity : live(f.graphic)) {
      if (entity == parabola)
        continue;
      fragments.push_back(entity);
      if (entity->rtti() == RS2::EntitySpline ||
          entity->rtti() == RS2::EntityArc || entity->rtti() == RS2::EntityLine)
        committed.push_back(trimGeometry(*entity));
    }
    auto expected = preview;
    std::sort(committed.begin(), committed.end());
    std::sort(expected.begin(), expected.end());
    CHECK(committed == expected);
    CHECK(std::any_of(fragments.begin(), fragments.end(),
                      [](const RS_Entity *entity) {
                        return entity->rtti() == RS2::EntitySpline;
                      }));

    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);
    for (const RS_Entity *fragment : fragments)
      CHECK(fragment->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());
    for (const RS_Entity *fragment : fragments)
      CHECK_FALSE(fragment->isDeleted());

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{
        {RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
         RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
      libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    std::vector<const RS_Entity *> expectedGeometry;
    for (const RS_Entity *fragment : fragments)
      if (fragment->rtti() == RS2::EntitySpline ||
          fragment->rtti() == RS2::EntityArc)
        expectedGeometry.push_back(fragment);
    REQUIRE_FALSE(expectedGeometry.empty());
    const double geometryTolerance =
        std::max(1e-8 * scale, 64.0 * std::numeric_limits<double>::epsilon() *
                                   std::max(std::abs(translation.x),
                                            std::abs(translation.y)));
    const auto close = [geometryTolerance](const double a, const double b) {
      return std::abs(a - b) <= geometryTolerance;
    };
    const auto closeVector = [&](const RS_Vector &a, const RS_Vector &b) {
      return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    };
    const auto sameGeometry = [&](const RS_Entity &expectedEntity,
                                  const RS_Entity &actualEntity) {
      if (expectedEntity.rtti() != actualEntity.rtti())
        return false;
      if (const auto *expectedSpline =
              dynamic_cast<const RS_Spline *>(&expectedEntity)) {
        const auto *actualSpline =
            dynamic_cast<const RS_Spline *>(&actualEntity);
        if (!actualSpline)
          return false;
        const auto &expectedData = expectedSpline->getData();
        const auto &actualData = actualSpline->getData();
        if (expectedData.degree != actualData.degree ||
            expectedData.m_closedFlag != actualData.m_closedFlag ||
            expectedData.m_periodicFlag != actualData.m_periodicFlag ||
            expectedData.controlPoints.size() !=
                actualData.controlPoints.size() ||
            expectedData.knotslist.size() != actualData.knotslist.size() ||
            expectedData.weights.size() != actualData.weights.size())
          return false;
        for (std::size_t i = 0; i < expectedData.controlPoints.size(); ++i)
          if (!closeVector(expectedData.controlPoints[i],
                           actualData.controlPoints[i]))
            return false;
        for (std::size_t i = 0; i < expectedData.knotslist.size(); ++i)
          if (!close(expectedData.knotslist[i], actualData.knotslist[i]))
            return false;
        for (std::size_t i = 0; i < expectedData.weights.size(); ++i)
          if (!close(expectedData.weights[i], actualData.weights[i]))
            return false;
        return true;
      }
      if (const auto *expectedArc =
              dynamic_cast<const RS_Arc *>(&expectedEntity)) {
        const auto *actualArc = dynamic_cast<const RS_Arc *>(&actualEntity);
        if (!actualArc)
          return false;
        const auto &expectedData = expectedArc->getData();
        const auto &actualData = actualArc->getData();
        return closeVector(expectedData.center, actualData.center) &&
               close(expectedData.radius, actualData.radius) &&
               close(expectedData.angle1, actualData.angle1) &&
               close(expectedData.angle2, actualData.angle2) &&
               expectedData.reversed == actualData.reversed;
      }
      return false;
    };
    for (std::size_t lane = 0; lane < formats.size(); ++lane) {
      const bool dwg = formats[lane] == RS2::FormatDWG ||
                       formats[lane] == RS2::FormatDWG2018;
#ifndef DWGSUPPORT
      if (dwg)
        continue;
#endif
      const QString suffix =
          dwg ? QStringLiteral("dwg") : QStringLiteral("dxf");
      const QString fileName = directory.filePath(
          QStringLiteral("reconstructed-%1-%2.%3")
              .arg(QStringLiteral("frame-%1-%2-%3")
                       .arg(&frame - frames.data())
                       .arg(frame.denseEnd ? QStringLiteral("dense")
                                           : QStringLiteral("regular"))
                       .arg(frame.profile))
              .arg(lane)
              .arg(suffix));
      const std::filesystem::path path(fileName.toStdString());
      REQUIRE(lc::test::exportDrawing(f.graphic, path, formats[lane]));
#ifdef DWGSUPPORT
      if (dwg && !libreDwgReader.isEmpty()) {
        QProcess reader;
        reader.start(libreDwgReader,
                     {"-O", "minJSON", lc::test::toQString(path)});
        REQUIRE(reader.waitForStarted());
        REQUIRE(reader.waitForFinished(30000));
        INFO(reader.readAllStandardError().toStdString());
        REQUIRE(reader.exitStatus() == QProcess::NormalExit);
        REQUIRE(reader.exitCode() == 0);
        const QJsonDocument document =
            QJsonDocument::fromJson(reader.readAllStandardOutput());
        REQUIRE(document.isObject());
        CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
      }
#endif
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, path, formats[lane]));
      const auto reopenedEntities = live(reopened);
      CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(),
                         [](const RS_Entity *entity) {
                           return entity->rtti() == RS2::EntityOffsetCurve;
                         }));
      std::vector<const RS_Entity *> reopenedGeometry;
      for (const RS_Entity *entity : reopenedEntities)
        if (entity->rtti() == RS2::EntitySpline ||
            entity->rtti() == RS2::EntityArc)
          reopenedGeometry.push_back(entity);
      std::vector<bool> matched(reopenedGeometry.size(), false);
      for (const RS_Entity *expectedEntity : expectedGeometry) {
        bool found = false;
        for (std::size_t i = 0; i < reopenedGeometry.size(); ++i) {
          if (matched[i] ||
              !sameGeometry(*expectedEntity, *reopenedGeometry[i]))
            continue;
          matched[i] = true;
          found = true;
          break;
        }
        CHECK(found);
      }
    }
  }
}

TEST_CASE("T Trim Two trims an endpoint-tangent parabola",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][tangent]["
          "trim-two][offset-trim-profile-parabola-tangent]") {
  REQUIRE(lc::test::ensureSettings());
  Drawing<true> f;
  const qint64 requestedPreviewTimeout =
      qEnvironmentVariableIntValue("LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS");
  const auto applyPreviewTimeout = [&] {
    if (requestedPreviewTimeout <= 0)
      return;
    const qint64 previewDeadline = std::clamp<qint64>(
        requestedPreviewTimeout, LC_OffsetWorkerClient::Deadlines::preview,
        LC_OffsetWorkerClient::Deadlines::commit);
    LC_OffsetTrimWorkerTestAccess::previewDeadline(
        LC_ActionModifyTrimTestAccess::worker(*f.action), previewDeadline);
    LC_ActionModifyTrimTestAccess::previewDeadline(*f.action, previewDeadline);
  };
  applyPreviewTimeout();
  const bool hasRequestedProfile =
      qEnvironmentVariableIsSet("LC_OFFSET_TRIM_PROFILE");
  const int profile = hasRequestedProfile
      ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_PROFILE")
      : GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
               19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,
               35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50,
               51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66,
               67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82,
               83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98,
               99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
               112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124,
               125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137,
               138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150,
               151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162,
               163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174,
               175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186,
               187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198,
               199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210,
               211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222);
  const bool obliqueCurvatureProfile = profile >= 51 && profile <= 68;
  const bool shallowBendCurvatureProfile = profile >= 69 && profile <= 86;
  const bool nearVerticalCurvatureProfile = profile >= 87 && profile <= 104;
  const bool oppositeBendCurvatureProfile = profile >= 105 && profile <= 122;
  const bool backtrackingCurvatureProfile = profile >= 123 && profile <= 140;
  const bool backtrackingCuspProfile = profile >= 141 && profile <= 152;
  const bool strongBacktrackingCurvatureProfile =
      profile >= 153 && profile <= 170;
  const bool strongBacktrackingCuspProfile = profile >= 171 && profile <= 182;
  const bool backtrackingEndCurvatureProfile = profile >= 183 && profile <= 200;
  const bool backtrackingEndCuspProfile = profile >= 201 && profile <= 212;
  const bool curvatureCuspProfile =
      backtrackingCuspProfile || strongBacktrackingCuspProfile ||
      backtrackingEndCuspProfile;
  const bool curvatureActionProfile =
      obliqueCurvatureProfile || shallowBendCurvatureProfile ||
      nearVerticalCurvatureProfile || oppositeBendCurvatureProfile ||
      backtrackingCurvatureProfile || backtrackingCuspProfile ||
      strongBacktrackingCurvatureProfile || strongBacktrackingCuspProfile ||
      backtrackingEndCurvatureProfile || backtrackingEndCuspProfile;
  const int curvatureProfileIndex =
      profile <= 59 ? profile - 51
      : profile <= 68 ? profile - 60
      : profile <= 77 ? profile - 69
      : profile <= 86 ? profile - 78
      : profile <= 95 ? profile - 87
      : profile <= 104 ? profile - 96
      : profile <= 113 ? profile - 105
      : profile <= 122 ? profile - 114
      : profile <= 131 ? profile - 123
      : profile <= 140 ? profile - 132
      : profile <= 146 ? profile - 141
      : profile <= 152 ? profile - 147
      : profile <= 170 ? profile - 153
      : profile <= 182 ? profile - 171
      : profile <= 200 ? profile - 183
                       : profile - 201;
  const int curvatureScaleIndex = backtrackingCuspProfile
                                      ? curvatureProfileIndex / 2
                                  : strongBacktrackingCuspProfile
                                      ? curvatureProfileIndex / 4
                                  : backtrackingEndCuspProfile
                                      ? curvatureProfileIndex / 4
                                  : strongBacktrackingCurvatureProfile
                                      ? curvatureProfileIndex / 6
                                  : backtrackingEndCurvatureProfile
                                      ? curvatureProfileIndex / 6
                                      : curvatureProfileIndex / 3;
  const int curvatureRatioIndex = backtrackingCuspProfile
                                      ? curvatureProfileIndex % 2
                                  : strongBacktrackingCuspProfile
                                      ? (curvatureProfileIndex % 4) / 2
                                  : backtrackingEndCuspProfile
                                      ? (curvatureProfileIndex % 4) / 2
                                  : strongBacktrackingCurvatureProfile
                                      ? (curvatureProfileIndex % 6) / 2
                                  : backtrackingEndCurvatureProfile
                                      ? (curvatureProfileIndex % 6) / 2
                                      : curvatureProfileIndex % 3;
  const bool reversedCurvatureProfile =
      (profile >= 60 && profile <= 68) || (profile >= 78 && profile <= 86) ||
      (profile >= 96 && profile <= 104) ||
      (profile >= 114 && profile <= 122) ||
      (profile >= 132 && profile <= 140) ||
      (profile >= 147 && profile <= 152) ||
      ((strongBacktrackingCurvatureProfile ||
        strongBacktrackingCuspProfile) &&
       (curvatureProfileIndex % 2) == 1) ||
      (backtrackingEndCurvatureProfile &&
       (curvatureProfileIndex % 2) == 1) ||
      (backtrackingEndCuspProfile &&
       (curvatureProfileIndex % 2) == 1);
  const bool highOrigin = profile == 2;
  const bool highOriginLargeScale =
      profile >= 213 && profile <= 222;
  const bool highOriginBacktracking = profile == 214;
  const bool scaleExtreme = profile == 1;
  const bool reversedTangentTraversal =
      profile == 4 || profile == 6 || profile == 8 || profile == 10 ||
      profile == 12 || profile == 14 || profile == 16 || profile == 18 ||
      profile == 20 || profile == 22 || (profile >= 39 && profile <= 50) ||
      reversedCurvatureProfile;
  const bool steepAsymmetricTangents =
      (profile >= 23 && profile <= 50) || highOriginLargeScale ||
      curvatureActionProfile;
  const bool asymmetricTangents = profile == 3 || reversedTangentTraversal ||
                                  steepAsymmetricTangents ||
                                  (profile >= 5 && profile <= 22);
  const bool oppositeBend = (profile >= 5 && profile <= 16) ||
                            oppositeBendCurvatureProfile;
  const bool multiRadiusTangentProfile =
      oppositeBend || backtrackingCurvatureProfile || backtrackingCuspProfile ||
      strongBacktrackingCurvatureProfile || strongBacktrackingCuspProfile ||
      backtrackingEndCurvatureProfile || backtrackingEndCuspProfile;
  const bool lineCutter = (profile >= 11 && profile <= 22) || profile == 26 ||
                          (profile >= 29 && profile <= 34) ||
                          (profile >= 45 && profile <= 50) ||
                          (curvatureActionProfile && curvatureRatioIndex == 1);
  const bool asymmetricSmallScale =
      profile == 7 || profile == 8 || profile == 13 || profile == 14 ||
      profile == 19 || profile == 20 || profile == 24 || profile == 31 ||
      profile == 33 || profile == 35 || profile == 37 || profile == 40 ||
      profile == 43 || profile == 46 || profile == 49 ||
      (curvatureActionProfile && curvatureScaleIndex == 0);
  const bool asymmetricLargeScale =
      profile == 9 || profile == 10 || profile == 15 || profile == 16 ||
      profile == 21 || profile == 22 || profile == 25 || profile == 32 ||
      profile == 34 || profile == 36 || profile == 38 || profile == 41 ||
      profile == 44 || profile == 47 || profile == 50 ||
      highOriginLargeScale ||
      (curvatureActionProfile && curvatureScaleIndex == 2);
  const int scaleProfile = scaleExtreme ? GENERATE(0, 1) : 0;
  const double profileScale = scaleExtreme ? (scaleProfile == 0 ? 1e-3 : 1e3)
                              : asymmetricSmallScale ? 1e-3
                              : asymmetricLargeScale ? 1e3
                                                     : 1.0;
  RS_Ellipse seed(
      nullptr,
      RS_EllipseData{{0, 0}, {1000.0 * profileScale, 0}, 1, 0, .1, false});
  const RS_Vector sourceTranslation =
      highOrigin ? RS_Vector{1e9, -2e9}
      : highOriginLargeScale ? RS_Vector{1e12, -2e12}
      : scaleExtreme
          ? (scaleProfile == 0 ? RS_Vector{1e3, -2e3} : RS_Vector{1e9, -2e9})
      : asymmetricSmallScale ? RS_Vector{1e3, -2e3}
      : asymmetricLargeScale ? RS_Vector{1e9, -2e9}
      : asymmetricTangents   ? RS_Vector{1e6, -2e6}
      : profile == 0 ? GENERATE(RS_Vector{0.0, 0.0}, RS_Vector{1e6, -2e6},
                                RS_Vector{1e8, -2e8})
                     : RS_Vector{0.0, 0.0};
  const bool hasRequestedTowardCentre =
      qEnvironmentVariableIsSet("LC_OFFSET_TRIM_TOWARD_CENTRE");
  const bool requestedTowardCentre =
      qEnvironmentVariableIntValue("LC_OFFSET_TRIM_TOWARD_CENTRE") != 0;
  const bool towardCentre = highOrigin || sourceTranslation.x != 0.0
      ? hasRequestedTowardCentre ? requestedTowardCentre : GENERATE(false, true)
      : false;
  auto initial = LC_OffsetCurve::create(seed, 0.5 * profileScale, towardCentre);
  REQUIRE(initial);
  auto *previous = initial.entity.release();
  f.graphic.addEntity(previous);

  const double tangentSlope =
      highOrigin ? GENERATE(1e-4, 1e-5, 1e-6, 1e-7, 1e-8, 5e-9, 2e-9, 1.5e-9,
                            1.25e-9, 1.125e-9, 1.10625e-9, 1.1046875e-9,
                            1.1044921875e-9, 1.1044677734375e-9)
      : scaleExtreme               ? (scaleProfile == 0 ? 1e-6 : 1e-8)
      : sourceTranslation.x == 0.0 ? GENERATE(0.2, 1e-8, 1e-10, 1e-12, 1e-14)
                                   : 1e-8;
  const bool includeHighOriginCircle = highOrigin && tangentSlope == 1e-8;
  const bool tangentCircleBoundary =
      steepAsymmetricTangents || (scaleExtreme && scaleProfile == 1) ||
      profile == 5 || profile == 6 || includeHighOriginCircle;
  const double sourceRotation = highOrigin ? 0.371234567890123
                                : sourceTranslation.x == 0.0
                                    ? GENERATE(0., 0.371234567890123)
                                    : 0.371234567890123;
  CAPTURE(profile, scaleProfile, asymmetricTangents, reversedTangentTraversal,
          oppositeBend, asymmetricSmallScale, asymmetricLargeScale,
          sourceTranslation, profileScale, towardCentre, tangentSlope,
          sourceRotation);
  const double endpointSpacing =
      scaleExtreme ? (scaleProfile == 0 ? 1e-3 : 1e5) : 10.0 * profileScale;
  const std::array<std::array<RS_Vector, 2>, 6> additionalHighOriginLayouts{{
      {{{0.2, 0.9797958971132712}, {0.9, -0.4358898943540673}}},
      {{{0.6, 0.8}, {0.9, -0.4358898943540673}}},
      {{{1.0, 0.2}, {0.7, -0.35}}},
      {{{1.0, -0.4}, {0.8, 0.25}}},
      {{{-0.2, 0.9797958971132712}, {0.9, -0.4358898943540673}}},
      {{{0.9, 0.4358898943540673}, {-0.2, -0.9797958971132712}}},
  }};
  std::array<RS_Vector, 2> endpointTangents =
      steepAsymmetricTangents
          ? highOriginBacktracking
                ? std::array<RS_Vector, 2>{{{-0.6, 0.8},
                                            {0.9, -0.4358898943540673}}}
          : profile == 215
              ? std::array<RS_Vector, 2>{{{0.8, -0.6}, {0.6, 0.8}}}
          : profile == 216
              ? std::array<RS_Vector, 2>{{{0.2, 0.9797958971132712},
                                          {0.2, -0.9797958971132712}}}
          : profile >= 217 && profile <= 222
              ? additionalHighOriginLayouts[static_cast<std::size_t>(profile - 217)]
          : profile <= 26 || highOriginLargeScale
                ? std::array<RS_Vector, 2>{{{0.8, 0.6}, {0.6, -0.8}}}
            : (profile >= 39 && profile <= 41) ||
                    (profile >= 45 && profile <= 47)
                ? std::array<RS_Vector, 2>{{{-0.6, -0.8}, {-0.8, 0.6}}}
            : profile >= 39
                ? std::array<RS_Vector, 2>{{{-0.9, 0.4358898943540673},
                                            {-0.2, -0.9797958971132712}}}
            : (profile == 27 || profile == 29 || profile == 31 ||
               profile == 32 || profile == 35 || profile == 36)
                ? std::array<RS_Vector, 2>{{{0.8, -0.6}, {0.6, 0.8}}}
                : std::array<RS_Vector, 2>{{{0.2, 0.9797958971132712},
                                            {0.9, -0.4358898943540673}}}
      : profile == 4 || profile == 18 || profile == 20 || profile == 22
          ? std::array<RS_Vector, 2>{{{-0.7, 0.35}, {-1.0, -0.2}}}
      : reversedTangentTraversal
          ? std::array<RS_Vector, 2>{{{-0.8, -0.25}, {-1.0, 0.4}}}
      : oppositeBend ? std::array<RS_Vector, 2>{{{1.0, -0.4}, {0.8, 0.25}}}
      : asymmetricTangents
          ? std::array<RS_Vector, 2>{{{1.0, 0.2}, {0.7, -0.35}}}
          : std::array<RS_Vector, 2>{
                {{1.0, tangentSlope}, {1.0, -tangentSlope}}};
  if (obliqueCurvatureProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.9, 0.4358898943540673}, {-0.6, -0.8}}}
        : std::array<RS_Vector, 2>{{{0.6, 0.8}, {0.9, -0.4358898943540673}}};
  } else if (shallowBendCurvatureProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.7, 0.35}, {-1.0, -0.2}}}
        : std::array<RS_Vector, 2>{{{1.0, 0.2}, {0.7, -0.35}}};
  } else if (nearVerticalCurvatureProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.2, 0.9797958971132712},
                                    {-0.2, -0.9797958971132712}}}
        : std::array<RS_Vector, 2>{{{0.2, 0.9797958971132712},
                                    {0.2, -0.9797958971132712}}};
  } else if (oppositeBendCurvatureProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.8, -0.25}, {-1.0, 0.4}}}
        : std::array<RS_Vector, 2>{{{1.0, -0.4}, {0.8, 0.25}}};
  } else if (backtrackingCurvatureProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.9, 0.4358898943540673},
                                    {0.2, -0.9797958971132712}}}
        : std::array<RS_Vector, 2>{{{-0.2, 0.9797958971132712},
                                    {0.9, -0.4358898943540673}}};
  } else if (backtrackingCuspProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.9, 0.4358898943540673},
                                    {0.2, -0.9797958971132712}}}
        : std::array<RS_Vector, 2>{{{-0.2, 0.9797958971132712},
                                    {0.9, -0.4358898943540673}}};
  } else if (strongBacktrackingCurvatureProfile ||
             strongBacktrackingCuspProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{-0.9, 0.4358898943540673},
                                    {0.6, -0.8}}}
        : std::array<RS_Vector, 2>{{{-0.6, 0.8},
                                    {0.9, -0.4358898943540673}}};
  } else if (backtrackingEndCurvatureProfile ||
             backtrackingEndCuspProfile) {
    endpointTangents = reversedCurvatureProfile
        ? std::array<RS_Vector, 2>{{{0.2, 0.9797958971132712},
                                    {-0.9, -0.4358898943540673}}}
        : std::array<RS_Vector, 2>{{{0.9, 0.4358898943540673},
                                    {-0.2, -0.9797958971132712}}};
  }
  LC_ParabolaData sourceData = LC_ParabolaData::FromEndPointsTangents(
      reversedTangentTraversal
          ? std::array<RS_Vector, 2>{{{endpointSpacing, 0.0}, {0.0, 0.0}}}
          : std::array<RS_Vector, 2>{{{0.0, 0.0}, {endpointSpacing, 0.0}}},
      endpointTangents);
  REQUIRE(sourceData.isValid());
  if (curvatureActionProfile) {
    constexpr std::array<double, 3> curvatureRatios{{0.1, 0.5, 0.9}};
    const double vertexRadius =
        2.0 * sourceData.m_focus.distanceTo(sourceData.m_vertex);
    REQUIRE(std::isfinite(vertexRadius));
    REQUIRE(vertexRadius > 0.0);
    auto* seedOffset = dynamic_cast<LC_OffsetCurve*>(previous);
    REQUIRE(seedOffset);
    const double curvatureRatio = curvatureCuspProfile
        ? (curvatureRatioIndex == 0 ? 1.0 : 1.02)
        : curvatureRatios[curvatureRatioIndex];
    const double offsetDistance = curvatureRatio * vertexRadius;
    const auto distanceEdit = seedOffset->setDistance(offsetDistance);
    REQUIRE(distanceEdit);
    CHECK(seedOffset->definition().distance == offsetDistance);
  }
  const double cosine = std::cos(sourceRotation);
  const double sine = std::sin(sourceRotation);
  for (auto &point : sourceData.m_controlPoints) {
    point = {cosine * point.x - sine * point.y + sourceTranslation.x,
             sine * point.x + cosine * point.y + sourceTranslation.y};
  }
  auto *parabola = new LC_Parabola(&f.graphic, sourceData);
  f.graphic.addEntity(parabola);
  f.graphic.select(QList<RS_Entity *>{previous}, true);

  UpdateSourceProbe update(&f.context);
  update.init(0);
  update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
  update.use(parabola);
  lc::test::awaitUpdate(update);
  REQUIRE(update.lastReport().updated == 1);
  REQUIRE(previous->isDeleted());

  LC_OffsetCurve *native = nullptr;
  for (RS_Entity *entity : live(f.graphic)) {
    if (entity->rtti() != RS2::EntityOffsetCurve)
      continue;
    REQUIRE(native == nullptr);
    native = dynamic_cast<LC_OffsetCurve *>(entity);
  }
  REQUIRE(native);
  REQUIRE(native->sourceDefinition());
  CHECK(native->sourceDefinition()->source.kind() ==
        LC_OffsetSourceGeometry::Kind::Parabola);
  const auto *retainedSource =
      std::get_if<LC_ParabolaData>(&native->sourceDefinition()->source.value);
  REQUIRE(retainedSource);
  for (std::size_t i = 0; i < sourceData.m_controlPoints.size(); ++i)
    CHECK(retainedSource->m_controlPoints[i].distanceTo(
              sourceData.m_controlPoints[i]) == 0.0);

  const auto breaks = native->getBreakParameters();
  REQUIRE(breaks.size() >= 2);
  const double parameter = (breaks.front() + breaks[1]) * .5;
  const RS_Vector intersection = native->getPointAt(parameter);
  const double step = std::max(1e-7, (breaks[1] - breaks.front()) * 1e-5);
  RS_Vector tangent = native->getPointAt(parameter + step) -
                      native->getPointAt(parameter - step);
  REQUIRE(tangent.magnitude() > RS_TOLERANCE);
  tangent /= tangent.magnitude();
  const RS_Vector normal{-tangent.y, tangent.x};
  const double radius = (multiRadiusTangentProfile || steepAsymmetricTangents) && !lineCutter
                            ? GENERATE(.05, .1, .25) * profileScale
                            : .1 * profileScale;
  const bool hasRequestedCutterFirst =
      qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CUTTER_FIRST");
  const bool requestedCutterFirst =
      qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CUTTER_FIRST") != 0;
  const bool cutterFirst = lineCutter
      ? hasRequestedCutterFirst ? requestedCutterFirst : GENERATE(false, true)
      : false;
  CAPTURE(cutterFirst);
  const RS_Vector circleCenter = intersection + tangent * radius;
  RS_Entity *cutter = nullptr;
  RS_Vector cutterPick;
  if (scaleExtreme || lineCutter) {
    cutter = new RS_Line(&f.graphic,
                         RS_LineData{intersection - normal * radius * 2.0,
                                     intersection + normal * radius * 2.0});
    cutterPick = intersection + normal * radius;
  } else {
    cutter = new RS_Circle(&f.graphic, RS_CircleData{circleCenter, radius});
    cutterPick = circleCenter + normal * radius;
  }
  f.graphic.addEntity(cutter);
  const RS_Vector nativePick =
      native->getPointAt(breaks.front() + (breaks[1] - breaks.front()) *
                                              (scaleExtreme ? .25 : .9));
  const auto nativeBefore = trimGeometry(*native);
  const auto cutterBefore = trimGeometry(*cutter);

  LC_OffsetCacheTrim::Work trimWork;
  const auto directTrim = LC_OffsetCacheTrim::prepare(
      native->getData(), *cutter, {nativePick}, {}, {}, &trimWork);
  CAPTURE(profile, curvatureScaleIndex, curvatureRatioIndex, intersection,
          nativePick, cutterPick, radius, directTrim.refusal,
          trimWork.hasIntersectionFailureDomain,
          trimWork.intersections.totalBoxPairs,
          trimWork.intersections.generatedLeaves);
  if (curvatureCuspProfile &&
      directTrim.refusal == LC_OffsetCacheTrim::Refusal::LimitExceeded) {
    CHECK(directTrim.fragments.empty());
    CHECK(directTrim.conicFragments.empty());
    CHECK(directTrim.fragmentCount == 0);
    CHECK_FALSE(directTrim.removed);
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);
    f.action->click(nativePick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    f.action->hover(cutterPick);
    REQUIRE(f.action->m_preview);
    CHECK(trimPreview(*f.action->m_preview).empty());
    f.action->click(cutterPick);
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);
    return;
  }
  REQUIRE(directTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
  CHECK(trimWork.intersections.deepestPairRefinement <=
        LC_OffsetCacheTrim::Limits{}.maxDepth);

  if (scaleExtreme) {
    const RS_Vector circlePick = circleCenter + normal * radius;
    const auto oracle = exactCircleBezierOracle(native->getData(), circleCenter,
                                                radius, circlePick);
    CAPTURE(scaleProfile, sourceTranslation, profileScale, towardCentre,
            oracle.distinctRoots, oracle.repeatedRoots,
            oracle.minimumSeparation, oracle.selectedArcSweep,
            oracle.selectedArcMargin);
    REQUIRE(oracle.valid);
    CHECK(oracle.distinctRoots == 2);
    CHECK(oracle.repeatedRoots == 0);
    CHECK(oracle.minimumSeparation > radius * 1e-6);
    CHECK(oracle.selectedArcSweep > 0);
    CHECK(oracle.selectedArcSweep < 2 * M_PI);
    CHECK(oracle.selectedArcMargin > 2 * oracle.maximumAngularError + 1e-12);
  }

  if (tangentCircleBoundary) {
    const RS_Vector circlePick = circleCenter + normal * radius;
    const RS_Vector tangentCircleCenter = intersection + normal * radius;
    RS_Circle tangentCircle{nullptr, {tangentCircleCenter, radius}};
    const auto tangentOracle =
        exactCircleBezierOracle(native->getData(), tangentCircleCenter, radius,
                                tangentCircleCenter + normal * radius);
    CAPTURE(tangentOracle.valid, tangentOracle.distinctRoots,
            tangentOracle.repeatedRoots, tangentOracle.minimumSeparation);
    const auto tangentTrim = LC_OffsetCacheTrim::prepareConic(
        native->getData(), tangentCircle,
        {tangentCircleCenter + normal * radius});
    CAPTURE(tangentTrim.refusal, tangentTrim.rootCount,
            tangentTrim.work.failureStage,
            tangentTrim.work.hasIntersectionFailureDomain,
            tangentTrim.work.intersections.totalBoxPairs,
            tangentTrim.work.intersections.generatedLeaves,
            tangentTrim.work.intersections.generatedItems,
            tangentTrim.work.intersections.orderingComparisons,
            tangentTrim.work.intersectionFailureDepth);
    const bool independentlySeparatedSecant =
        tangentOracle.valid && tangentOracle.distinctRoots == 2 &&
        tangentOracle.repeatedRoots == 0 &&
        tangentOracle.minimumSeparation > radius * 1e-6;
    if (independentlySeparatedSecant) {
      CHECK(tangentTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
      CHECK(tangentTrim.rootCount == 2);
      REQUIRE(tangentTrim.conicFragments.size() == 1);
      CHECK(tangentTrim.fragments.empty());
    } else {
      CHECK(tangentTrim.refusal != LC_OffsetCacheTrim::Refusal::None);
      CHECK(tangentTrim.fragments.empty());
      CHECK(tangentTrim.conicFragments.empty());
      CHECK(tangentTrim.fragmentCount == 0);
      CHECK_FALSE(tangentTrim.removed);
    }
    CHECK(trimGeometry(*native) == nativeBefore);

    if (includeHighOriginCircle && !towardCentre) {
      for (const double inwardFraction : {1e-2, 1e-3, 1e-4, 1e-5, 1e-6}) {
        const RS_Vector nearCenter =
            tangentCircleCenter - normal * (radius * inwardFraction);
        RS_Circle nearCircle{nullptr, {nearCenter, radius}};
        const RS_Vector nearPick = nearCenter + normal * radius;
        const auto oracle = exactCircleBezierOracle(
            native->getData(), nearCenter, radius, nearPick);
        CAPTURE(inwardFraction, oracle.valid, oracle.distinctRoots,
                oracle.repeatedRoots, oracle.minimumSeparation);
        REQUIRE(oracle.valid);
        CHECK(oracle.distinctRoots == 2);
        CHECK(oracle.repeatedRoots == 0);
        LC_OffsetCacheTrim::Work nearWork;
        const auto nearTrim = LC_OffsetCacheTrim::prepareConic(
            native->getData(), nearCircle, {nearPick}, {}, {}, {}, &nearWork);
        CAPTURE(nearTrim.refusal, nearTrim.rootCount, nearWork.failureStage,
                nearWork.intersections.deepestPairRefinement,
                nearWork.intersections.deepestRootRefinement,
                nearWork.intersections.totalBoxPairs,
                nearWork.intersections.generatedLeaves);
        CHECK(nearTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
        CHECK(nearTrim.rootCount == 2);
        REQUIRE(nearTrim.conicFragments.size() == 1);
        CHECK(trimGeometry(*native) == nativeBefore);
      }

      for (const double inwardFraction : {5e-7, 1e-7, 1e-8}) {
        const RS_Vector nearCenter =
            tangentCircleCenter - normal * (radius * inwardFraction);
        RS_Circle nearCircle{nullptr, {nearCenter, radius}};
        const RS_Vector nearPick = nearCenter + normal * radius;
        const auto oracle = exactCircleBezierOracle(
            native->getData(), nearCenter, radius, nearPick);
        CAPTURE(inwardFraction, oracle.valid, oracle.distinctRoots,
                oracle.repeatedRoots, oracle.minimumSeparation);
        const bool independentlySeparatedSecant =
            oracle.valid && oracle.distinctRoots == 2 &&
            oracle.repeatedRoots == 0 &&
            oracle.minimumSeparation > radius * 1e-6;
        LC_OffsetCacheTrim::Work nearWork;
        const auto nearTrim = LC_OffsetCacheTrim::prepareConic(
            native->getData(), nearCircle, {nearPick}, {}, {}, {}, &nearWork);
        CAPTURE(nearTrim.refusal, nearTrim.rootCount, nearWork.failureStage,
                nearWork.intersections.deepestPairRefinement,
                nearWork.intersections.deepestRootRefinement,
                nearWork.intersections.totalBoxPairs,
                nearWork.intersections.generatedLeaves);
        if (independentlySeparatedSecant) {
          CHECK(nearTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
          CHECK(nearTrim.rootCount == 2);
          REQUIRE(nearTrim.conicFragments.size() == 1);
        } else {
          CHECK(nearTrim.refusal != LC_OffsetCacheTrim::Refusal::None);
          CHECK(nearTrim.rootCount == 0);
          CHECK(nearTrim.fragments.empty());
          CHECK(nearTrim.conicFragments.empty());
          CHECK(nearTrim.fragmentCount == 0);
          CHECK_FALSE(nearTrim.removed);
        }
        CHECK(trimGeometry(*native) == nativeBefore);
      }
    }

    auto *circle =
        new RS_Circle(&f.graphic, RS_CircleData{circleCenter, radius});
    f.graphic.addEntity(circle);
    const auto cacheOnly =
        LC_OffsetCacheTrim::prepare(native->getData(), *circle, {nativePick});
    const auto conicOnly = LC_OffsetCacheTrim::prepareConic(
        native->getData(), *circle, {circlePick});
    const auto circleOracle = exactCircleBezierOracle(
        native->getData(), circleCenter, radius, circlePick);
    CAPTURE(cacheOnly.refusal, cacheOnly.rootCount, cacheOnly.fragments.size(),
            conicOnly.refusal, conicOnly.rootCount,
            conicOnly.conicFragments.size(), conicOnly.work.failureStage,
            conicOnly.work.hasIntersectionFailureDomain,
            conicOnly.work.intersections.totalBoxPairs,
            conicOnly.work.intersections.generatedLeaves,
            circleOracle.valid, circleOracle.distinctRoots,
            circleOracle.repeatedRoots, circleOracle.minimumSeparation);
    LC_OffsetCacheTrim::Work circleWork;
    const auto circleTrim = LC_OffsetCacheTrim::prepareConic(
        native->getData(), *circle, {circlePick},
        LC_OffsetCacheTrim::Pick{nativePick}, {}, {}, &circleWork);
    CAPTURE(circleTrim.refusal, circleTrim.rootCount,
            circleTrim.conicFragments.size(), circleWork.failureStage,
            circleWork.hasIntersectionFailureDomain,
            circleWork.intersections.totalBoxPairs,
            circleWork.intersections.generatedLeaves,
            circleWork.intersections.deepestPairRefinement);
    CHECK(circleTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(circleTrim.rootCount == 2);
    REQUIRE(circleTrim.conicFragments.size() == 1);
    CHECK_FALSE(circleWork.hasIntersectionFailureDomain);
    CHECK(cacheOnly.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(cacheOnly.rootCount == 2);
    CHECK_FALSE(cacheOnly.fragments.empty());
    const bool independentlySeparatedCircleSecant =
        circleOracle.valid && circleOracle.distinctRoots == 2 &&
        circleOracle.repeatedRoots == 0 &&
        circleOracle.minimumSeparation > radius * 1e-6;
    if (curvatureCuspProfile && !independentlySeparatedCircleSecant) {
      CHECK(conicOnly.refusal == LC_OffsetCacheTrim::Refusal::LimitExceeded);
      CHECK(conicOnly.fragments.empty());
      CHECK(conicOnly.conicFragments.empty());
      CHECK(conicOnly.fragmentCount == 0);
      CHECK_FALSE(conicOnly.removed);
    } else {
      CHECK(conicOnly.refusal == LC_OffsetCacheTrim::Refusal::None);
      CHECK(conicOnly.rootCount == 2);
      CHECK(conicOnly.work.failureStage == LC_OffsetCacheTrim::Stage::None);
      REQUIRE(conicOnly.conicFragments.size() == 1);
    }
    CHECK(trimGeometry(*native) == nativeBefore);

    LC_StoredCacheTrimOptions workerOptions;
    const auto limits =
        RS_Modification::storedCacheTrimRemainingLimits(workerOptions.kernel);
    REQUIRE(limits);
    const LC_OffsetWorkerRequest::Token token{
        1, 3, 17, qint64(f.graphic.undoStateEpoch())};
    const auto request = RS_Modification::storedCacheTrimRequest(
        *native, nativePick, *circle, circlePick, true, token, *limits);
    REQUIRE(request);
    const auto completion = joinedTrimWorker(*request);
    const auto &workerResult =
        std::get<LC_OffsetCacheTrim::Result>(completion->reply().result);
    CAPTURE(workerResult.refusal, workerResult.rootCount,
            workerResult.work.failureStage,
            workerResult.work.hasIntersectionFailureDomain,
            workerResult.work.intersections.totalBoxPairs,
            workerResult.work.intersections.generatedLeaves);
    CHECK(workerResult.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(workerResult.rootCount == 2);
    CHECK_FALSE(workerResult.work.hasIntersectionFailureDomain);

    LC_StoredCacheTrimCompletions received{*request, *completion};
    received.publicationUndoEpoch = f.graphic.undoStateEpoch();
    LC_DocumentModificationBatch preparedBatch;
    const auto preparedTrim = RS_Modification::trimStoredCachePrepared(
        f.graphic, *native, nativePick, *circle, circlePick, true,
        preparedBatch, received, workerOptions);
    REQUIRE(preparedTrim.result);
    CHECK_FALSE(preparedTrim.cacheRefusal);
    CHECK(preparedTrim.cacheWork.failureStage ==
          workerResult.work.failureStage);
    CHECK_FALSE(preparedTrim.cacheWork.hasIntersectionFailureDomain);
    REQUIRE(preparedBatch.entitiesToAdd.size() ==
            circleTrim.fragments.size() + circleTrim.conicFragments.size());
    CHECK(preparedBatch.entitiesToDelete.size() == 2);
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(circle->isDeleted());

    LC_DocumentModificationBatch circleBatch;
    const auto trimTwo = RS_Modification::trimStoredCache(
        f.graphic, *native, nativePick, *circle, circlePick, true, circleBatch);
    REQUIRE(trimTwo.result);
    CHECK_FALSE(trimTwo.cacheRefusal);
    CHECK_FALSE(trimTwo.cacheWork.hasIntersectionFailureDomain);
    REQUIRE(circleBatch.entitiesToAdd.size() ==
            preparedBatch.entitiesToAdd.size());
    CHECK(circleBatch.entitiesToDelete == preparedBatch.entitiesToDelete);
    for (qsizetype i = 0; i < circleBatch.entitiesToAdd.size(); ++i) {
      CHECK(circleBatch.entitiesToAdd[i]->rtti() ==
            preparedBatch.entitiesToAdd[i]->rtti());
      CHECK(trimGeometry(*circleBatch.entitiesToAdd[i]) ==
            trimGeometry(*preparedBatch.entitiesToAdd[i]));
    }

    f.action->click(nativePick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    CHECK(f.action->caughtAt(circlePick) == circle);
    f.action->hover(circlePick);
    const auto circlePreview = trimPreview(*f.action->m_preview);
    INFO("native Trim preview outcome: "
         << LC_ActionModifyTrimTestAccess::previewDiagnostic(*f.action).toStdString());
    REQUIRE(circlePreview.size() == preparedBatch.entitiesToAdd.size());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(circle->isDeleted());
    f.action->click(circlePick);
    CHECK(native->isDeleted());
    CHECK(circle->isDeleted());
    auto committedCircle = trimPreview(f.graphic);
    std::sort(committedCircle.begin(), committedCircle.end());
    auto expectedCircle = circlePreview;
    std::sort(expectedCircle.begin(), expectedCircle.end());
    CHECK(committedCircle == expectedCircle);
    std::vector<RS_Entity *> circleFragments;
    for (auto *entity : live(f.graphic))
      if (entity != native && entity != circle && entity != parabola &&
          entity != cutter)
        circleFragments.push_back(entity);
    REQUIRE(circleFragments.size() == circlePreview.size());
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(circle->isDeleted());
    for (const auto *fragment : circleFragments)
      CHECK(fragment->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(circle->isDeleted());
    for (const auto *fragment : circleFragments)
      CHECK_FALSE(fragment->isDeleted());

    QTemporaryDir circleDirectory;
    REQUIRE(circleDirectory.isValid());
    const std::array<RS2::FormatType, 5> circleFormats{
        {RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
         RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString circleLibreDwgReader = qEnvironmentVariable("DWGREAD");
        if (circleLibreDwgReader.isEmpty())
            circleLibreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        for (std::size_t lane = 0; lane < circleFormats.size(); ++lane) {
            const auto format = circleFormats[lane];
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
#ifndef DWGSUPPORT
            if (dwg) continue;
#endif
            const auto file = std::filesystem::path(circleDirectory.filePath(
                QStringLiteral("high-origin-circle-trim-%1").arg(lane) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !circleLibreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(circleLibreDwgReader,
                    {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document =
                    QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                const QByteArray json = document.toJson(QJsonDocument::Compact);
                for (const RS_Entity* expected : circleFragments) {
                    const char* dwgType = expected->rtti() == RS2::EntitySpline ? "SPLINE" :
                        expected->rtti() == RS2::EntityLine ? "LINE" :
                        expected->rtti() == RS2::EntityArc ? "ARC" :
                        expected->rtti() == RS2::EntityEllipse ? "ELLIPSE" : nullptr;
                    REQUIRE(dwgType);
                    const QByteArray marker = QByteArrayLiteral("\"") + QByteArray{dwgType} +
                                              QByteArrayLiteral("\"");
                    CHECK(json.contains(marker));
                }
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            std::vector<const RS_Entity*> reopenedGeometry;
            for (const RS_Entity* entity : live(reopened)) {
                CHECK(entity->rtti() != RS2::EntityOffsetCurve);
                if (std::any_of(circleFragments.begin(), circleFragments.end(),
                    [entity](const RS_Entity* expected) { return expected->rtti() == entity->rtti(); }))
                    reopenedGeometry.push_back(entity);
            }
            CAPTURE(format, lane);
            CHECK(sameTrimGeometrySet(circleFragments, reopenedGeometry));
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(circle->isDeleted());
        for (const auto* fragment : circleFragments) CHECK(fragment->isDeleted());
        f.action = std::make_unique<CacheTrim<true>>(&f.context);
        applyPreviewTimeout();

        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(circle->isDeleted());
        CHECK(circle->getCenter() == circleCenter);
        CHECK(circle->getRadius() == radius);
        REQUIRE(f.graphic.removeEntity(circle));
    }

    const RS_Vector firstPick = cutterFirst ? cutterPick : nativePick;
    const RS_Vector secondPick = cutterFirst ? nativePick : cutterPick;
    f.action->click(firstPick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    CHECK(f.action->caughtAt(secondPick) == (cutterFirst ? native : cutter));
    f.action->hover(secondPick);
    const auto preview = trimPreview(*f.action->m_preview);
    INFO("native Trim preview outcome: "
         << LC_ActionModifyTrimTestAccess::previewDiagnostic(*f.action).toStdString());
    REQUIRE_FALSE(preview.empty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);

    f.action->click(secondPick);
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());
    std::vector<RS_Entity*> fragments;
    std::vector<std::string> committed;
    std::vector<std::string> committedLines;
    for (RS_Entity* entity : live(f.graphic)) {
        if (entity == parabola)
            continue;
        fragments.push_back(entity);
        if (entity->rtti() == RS2::EntityLine)
            committedLines.push_back(trimGeometry(*entity));
        else if (entity->rtti() == RS2::EntitySpline || entity->rtti() == RS2::EntityArc)
            committed.push_back(trimGeometry(*entity));
    }
    auto expected = preview;
    std::sort(committed.begin(), committed.end());
    std::sort(expected.begin(), expected.end());
    CHECK(committed == expected);
    CHECK(committedLines.size() == ((scaleExtreme || lineCutter) ? 1u : 0u));
    CHECK_FALSE(fragments.empty());

    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*cutter) == cutterBefore);
    for (const RS_Entity* fragment : fragments)
        CHECK(fragment->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());
    for (const RS_Entity* fragment : fragments)
        CHECK_FALSE(fragment->isDeleted());

    if (highOrigin || scaleExtreme || asymmetricTangents) {
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14,
            RS2::FormatDXFRW2000, RS2::FormatDWG, RS2::FormatDXFRW2018,
            RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty())
            libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        std::vector<const RS_Entity*> expectedGeometry(fragments.begin(),
                                                       fragments.end());
        REQUIRE_FALSE(expectedGeometry.empty());

        const double geometryTolerance = highOriginLargeScale
            ? 128.0 * std::numeric_limits<double>::epsilon() * 2e12
            : scaleExtreme ? (scaleProfile == 0 ? 1e-7 : 1e-4)
            : asymmetricSmallScale ? 1e-7 : 1e-4;
        const auto closePoint = [=](const RS_Vector& a, const RS_Vector& b) {
            return a.valid && b.valid &&
                   a.distanceTo(b) <= geometryTolerance;
        };
        const auto sameEndpoints = [&](const RS_Entity& expected,
                                       const RS_Entity& actual) {
            const RS_Vector expectedStart = expected.getStartpoint();
            const RS_Vector expectedEnd = expected.getEndpoint();
            const RS_Vector actualStart = actual.getStartpoint();
            const RS_Vector actualEnd = actual.getEndpoint();
            return (closePoint(expectedStart, actualStart) &&
                    closePoint(expectedEnd, actualEnd)) ||
                   (closePoint(expectedStart, actualEnd) &&
                    closePoint(expectedEnd, actualStart));
        };
        const auto matchesGeometry = [&](const RS_Entity& expected,
                                         const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti())
                return false;
            if (const auto* expectedLine = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* actualLine = dynamic_cast<const RS_Line*>(&actual);
                return actualLine && sameEndpoints(*expectedLine, *actualLine);
            }
            if (const auto* expectedSpline = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* actualSpline = dynamic_cast<const RS_Spline*>(&actual);
                if (!actualSpline)
                    return false;
                double expectedStart = 0.0, expectedEnd = 0.0;
                double actualStart = 0.0, actualEnd = 0.0;
                if (!expectedSpline->getParameterDomain(expectedStart, expectedEnd) ||
                    !actualSpline->getParameterDomain(actualStart, actualEnd) ||
                    !(expectedEnd > expectedStart) || !(actualEnd > actualStart))
                    return false;
                bool matchesForward = true;
                bool matchesReverse = true;
                for (unsigned i = 0; i <= 32; ++i) {
                    const double fraction = static_cast<double>(i) / 32.0;
                    const RS_Vector expectedPoint = expectedSpline->getPointAt(
                        expectedStart + (expectedEnd - expectedStart) * fraction);
                    const RS_Vector actualForward = actualSpline->getPointAt(
                        actualStart + (actualEnd - actualStart) * fraction);
                    const RS_Vector actualReverse = actualSpline->getPointAt(
                        actualEnd - (actualEnd - actualStart) * fraction);
                    if (!expectedPoint.valid || !actualForward.valid ||
                        !actualReverse.valid)
                        return false;
                    matchesForward &= closePoint(expectedPoint, actualForward);
                    matchesReverse &= closePoint(expectedPoint, actualReverse);
                }
                return matchesForward || matchesReverse;
            }
            if (const auto* expectedArc = dynamic_cast<const RS_Arc*>(&expected)) {
                const auto* actualArc = dynamic_cast<const RS_Arc*>(&actual);
                return actualArc &&
                    closePoint(expectedArc->getCenter(), actualArc->getCenter()) &&
                    std::abs(expectedArc->getRadius() - actualArc->getRadius()) <=
                        geometryTolerance &&
                    std::abs(expectedArc->getLength() - actualArc->getLength()) <=
                        geometryTolerance &&
                    sameEndpoints(*expectedArc, *actualArc);
            }
            if (const auto* expectedEllipse = dynamic_cast<const RS_Ellipse*>(&expected)) {
                const auto* actualEllipse = dynamic_cast<const RS_Ellipse*>(&actual);
                return actualEllipse &&
                    closePoint(expectedEllipse->getCenter(), actualEllipse->getCenter()) &&
                    closePoint(expectedEllipse->getMajorP(), actualEllipse->getMajorP()) &&
                    std::abs(expectedEllipse->getRatio() - actualEllipse->getRatio()) <=
                        geometryTolerance &&
                    std::abs(expectedEllipse->getLength() - actualEllipse->getLength()) <=
                        geometryTolerance &&
                    sameEndpoints(*expectedEllipse, *actualEllipse);
            }
            return false;
        };

        for (std::size_t lane = 0; lane < formats.size(); ++lane) {
            const bool dwg = formats[lane] == RS2::FormatDWG ||
                             formats[lane] == RS2::FormatDWG2018;
#ifndef DWGSUPPORT
            if (dwg)
                continue;
#endif
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("endpoint-parabola-trim-%1")
                    .arg(lane) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[lane]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader,
                    {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document =
                    QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                const QByteArray json = document.toJson(QJsonDocument::Compact);
                for (const RS_Entity* expected : expectedGeometry) {
                    const char* dwgType = expected->rtti() == RS2::EntitySpline ? "SPLINE" :
                        expected->rtti() == RS2::EntityLine ? "LINE" :
                        expected->rtti() == RS2::EntityArc ? "ARC" :
                        expected->rtti() == RS2::EntityEllipse ? "ELLIPSE" : nullptr;
                    REQUIRE(dwgType);
                    const QByteArray marker = QByteArrayLiteral("\"") + dwgType +
                                              QByteArrayLiteral("\"");
                    CHECK(json.contains(marker));
                }
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[lane]));
            std::vector<const RS_Entity*> reopenedGeometry;
            for (const RS_Entity* entity : live(reopened)) {
                CHECK(entity->rtti() != RS2::EntityOffsetCurve);
                if (entity->rtti() == RS2::EntitySpline ||
                    entity->rtti() == RS2::EntityLine ||
                    entity->rtti() == RS2::EntityArc ||
                    entity->rtti() == RS2::EntityEllipse)
                    reopenedGeometry.push_back(entity);
            }
            CAPTURE(formats[lane]);
            std::vector<bool> matched(reopenedGeometry.size(), false);
            for (const RS_Entity* expected : expectedGeometry) {
                bool found = false;
                for (std::size_t i = 0; i < reopenedGeometry.size(); ++i) {
                    if (matched[i] ||
                        !matchesGeometry(*expected, *reopenedGeometry[i]))
                        continue;
                    matched[i] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }
    }
}

TEST_CASE("T Trim Two trims exact-stall and multi-branch cusp caches",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][cusp][trim-two]") {
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    std::size_t fileIndex = 0;
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= 2e-9 * std::max({1.0, std::abs(a), std::abs(b)});
    };
    const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
        return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    };
    const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
        if (expected.rtti() != actual.rtti()) return false;
        if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Line*>(&actual);
            return b && closeVector(a->getData().startpoint, b->getData().startpoint) &&
                closeVector(a->getData().endpoint, b->getData().endpoint);
        }
        if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Spline*>(&actual);
            if (!b) return false;
            const auto& x = a->getData();
            const auto& y = b->getData();
            if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
            for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
            for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                if (!close(x.knotslist[i], y.knotslist[i])) return false;
            for (std::size_t i = 0; i < x.weights.size(); ++i)
                if (!close(x.weights[i], y.weights[i])) return false;
            return true;
        }
        return false;
    };
    for (const double distance : {0.5, 0.51})
    for (const bool circularCutter : {false, true})
    for (const bool parabolaFirst : {false, true}) {
        CAPTURE(distance, circularCutter, parabolaFirst);
        Drawing<true> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, distance, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const LC_ParabolaData sourceData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}};
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(native->sourceDefinition()->signedDistance == distance);

        const auto direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, distance),
            LC_CurveOffset::makeDirectOptions(*parabola, distance, 1e-4),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(direct.branches.size() == (distance == .5 ? 1u : 3u));

        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        constexpr double cutterHalfLength = .01;
        const double spanWidth = breaks[1] - breaks[0];
        REQUIRE(spanWidth > 0);
        const double parameter = breaks[0] + spanWidth * .5;
        const double step = std::max(1e-8, spanWidth * 1e-4);
        RS_Vector tangent = native->getPointAt(parameter + step) - native->getPointAt(parameter - step);
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        const RS_Vector intersection = native->getPointAt(parameter);
        const RS_Vector cutterStart = intersection - normal * cutterHalfLength;
        const RS_Vector cutterEnd = intersection + normal * cutterHalfLength;
        const RS_Vector nativePick = native->getPointAt(parameter + spanWidth * .1);
        RS_Entity* cutter = circularCutter
            ? static_cast<RS_Entity*>(new RS_Circle(&f.graphic, RS_CircleData{intersection, cutterHalfLength}))
            : static_cast<RS_Entity*>(new RS_Line(&f.graphic, RS_LineData{cutterStart, cutterEnd}));
        f.graphic.addEntity(cutter);
        const auto cutterPick = circularCutter
            ? intersection + RS_Vector{cutterHalfLength, 0}
            : intersection + (cutterEnd - cutterStart) * .25;
        const auto kernelTrim = LC_OffsetCacheTrim::prepare(native->getData(), *cutter,
            LC_OffsetCacheTrim::Pick{nativePick});
        REQUIRE(kernelTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
        if (circularCutter) CHECK(kernelTrim.rootCount == 2);
        const auto nativeBefore = trimGeometry(*native);
        const auto cutterBefore = trimGeometry(*cutter);
        f.action->click(parabolaFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        f.action->hover(parabolaFirst ? cutterPick : nativePick);
        f.action->waitForTrim();
        const auto preview = trimPreview(*f.action->m_preview);
        REQUIRE_FALSE(preview.empty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);

        f.action->click(parabolaFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        std::vector<std::string> committed;
        for (auto* entity : live(f.graphic)) {
            if (entity == parabola) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
            if (entity->rtti() == RS2::EntitySpline || entity->rtti() == RS2::EntityArc ||
                entity->rtti() == RS2::EntityEllipse)
                committed.push_back(trimGeometry(*entity));
        }
        auto expectedPreview = preview;
        std::sort(committed.begin(), committed.end());
        std::sort(expectedPreview.begin(), expectedPreview.end());
        CHECK(committed == expectedPreview);
        CHECK(fragments.size() >= direct.branches.size());
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));

        std::vector<const RS_Entity*> expected;
        for (const auto* entity : fragments)
            if (entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline)
                expected.push_back(entity);
        REQUIRE_FALSE(expected.empty());
        for (const auto format : formats) {
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("symmetric-cusp-trim-%1-%2").arg(circularCutter).arg(fileIndex++) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            const auto reopenedEntities = live(reopened);
            CHECK(std::count_if(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }) == 0);
            std::vector<const RS_Entity*> actual;
            for (const auto* entity : reopenedEntities)
                if (entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline)
                    actual.push_back(entity);
            CAPTURE(distance, parabolaFirst, format);
            REQUIRE(actual.size() == expected.size());
            std::vector<bool> consumed(actual.size(), false);
            for (const auto* sourceEntity : expected) {
                bool found = false;
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (consumed[i] || !sameGeometry(*sourceEntity, *actual[i])) continue;
                    consumed[i] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two preserves transformed beyond-cusp parabola branches",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][cusp][transform]"
          "[offset-trim-profile-beyond-cusp]") {
    constexpr double angle = .37;
    const double cosine = std::cos(angle), sine = std::sin(angle);
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= 2e-9 * std::max({1.0, std::abs(a), std::abs(b)});
    };
    const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
        return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    };
    const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
        if (expected.rtti() != actual.rtti()) return false;
        if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Line*>(&actual);
            if (!b) return false;
            const auto& x = a->getData();
            const auto& y = b->getData();
            return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
        }
        if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Spline*>(&actual);
            if (!b) return false;
            const auto& x = a->getData();
            const auto& y = b->getData();
            if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
            for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
            for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                if (!close(x.knotslist[i], y.knotslist[i])) return false;
            for (std::size_t i = 0; i < x.weights.size(); ++i)
                if (!close(x.weights[i], y.weights[i])) return false;
            return true;
        }
        return false;
    };
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_BEYOND_CUSP_PROFILE");
    bool profileValid = true;
    const int requestedProfile = pinProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_BEYOND_CUSP_PROFILE", &profileValid)
        : 0;
    REQUIRE(profileValid);
    REQUIRE((!pinProfile || (requestedProfile >= 0 && requestedProfile < 144)));
    int profileIndex = 0;
    std::size_t fileIndex = 0;
    for (const unsigned profileKind : {0u, 1u})
    for (const bool reflected : {false, true})
    for (const bool affineFrame : {false, true})
    for (const double scale : {.1, 1.0, 10.0})
    for (const unsigned cutterKind : {0u, 1u, 2u})
    for (const bool parabolaFirst : {false, true}) {
        const int currentProfile = profileIndex++;
        if (pinProfile && currentProfile != requestedProfile) continue;
        CAPTURE(currentProfile);
        CAPTURE(profileKind, reflected, affineFrame, scale, cutterKind, parabolaFirst);
        const RS_Vector translation{2 * scale, -scale};
        const auto mapPoint = [&](RS_Vector point) {
            if (reflected) point.x = -point.x;
            if (affineFrame) point = {2 * point.x + .35 * point.y, .6 * point.y};
            point *= scale;
            return RS_Vector{cosine * point.x - sine * point.y,
                             sine * point.x + cosine * point.y} + translation;
        };
        const LC_ParabolaData sourceData = profileKind == 0
            ? LC_ParabolaData{{mapPoint({-1, 1}), mapPoint({0, -1}), mapPoint({1, 1})}}
            : LC_ParabolaData{{mapPoint({-1, 0}), mapPoint({0, 1}), mapPoint({2, 0})}};
        const RS_Vector controlTangent = sourceData.m_controlPoints[2] - sourceData.m_controlPoints[0];
        const RS_Vector acceleration = (sourceData.m_controlPoints[0] - sourceData.m_controlPoints[1] * 2.0 +
                                        sourceData.m_controlPoints[2]) * 2.0;
        const double tangentSpeed = controlTangent.magnitude();
        const double curvatureCross = controlTangent.x * acceleration.y - controlTangent.y * acceleration.x;
        REQUIRE(tangentSpeed > RS_TOLERANCE);
        REQUIRE(std::abs(curvatureCross) > RS_TOLERANCE);
        const double cuspRadius = tangentSpeed * tangentSpeed * tangentSpeed / std::abs(curvatureCross);
        const double distance = (profileKind == 0 ? 1.02 : -1.02) * cuspRadius * (reflected ? -1 : 1);
        Drawing<true> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1000, 0}, 1, 0, 1, false});
        auto initial = LC_OffsetCurve::create(seed, std::abs(distance), distance < 0);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        const auto direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(distance < 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                            std::abs(distance)),
            LC_CurveOffset::makeDirectOptions(*parabola, std::abs(distance)),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(direct.branches.size() >= 2);
        if (!affineFrame)
            REQUIRE(direct.branches.size() == (profileKind == 0 ? 3u : 2u));

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->signedDistance == distance);

        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double spanWidth = breaks[1] - breaks[0];
        REQUIRE(spanWidth > 0);
        const double parameter = breaks[0] + spanWidth * .5;
        const double step = std::max(1e-8, spanWidth * 1e-4);
        RS_Vector tangent = native->getPointAt(parameter + step) - native->getPointAt(parameter - step);
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        const RS_Vector intersection = native->getPointAt(parameter);
        const double cutterRadius = .01 * scale;
        const RS_Vector cutterStart = intersection - normal * cutterRadius;
        const RS_Vector cutterEnd = intersection + normal * cutterRadius;
        const auto nativePick = native->getPointAt(parameter + spanWidth * .1);
        const double tangentAngle = std::atan2(tangent.y, tangent.x);
        const double arcStart = RS_Math::correctAngle(tangentAngle - M_PI_4);
        const double arcEnd = RS_Math::correctAngle(arcStart + 1.5 * M_PI);
        RS_Entity* cutter = cutterKind == 1
            ? static_cast<RS_Entity*>(new RS_Circle(&f.graphic, RS_CircleData{intersection, cutterRadius}))
            : cutterKind == 2
                ? static_cast<RS_Entity*>(new RS_Arc(&f.graphic,
                    RS_ArcData{intersection, cutterRadius, arcStart, arcEnd, false}))
                : static_cast<RS_Entity*>(new RS_Line(&f.graphic, RS_LineData{cutterStart, cutterEnd}));
        f.graphic.addEntity(cutter);
        const double cutterPickAngle = cutterKind == 2 ? tangentAngle + M_PI_2 : 0.0;
        const auto cutterPick = cutterKind == 0
            ? intersection + (cutterEnd - cutterStart) * .25
            : intersection + RS_Vector{cutterRadius * std::cos(cutterPickAngle),
                                       cutterRadius * std::sin(cutterPickAngle)};
        const auto prepared = LC_OffsetCacheTrim::prepare(native->getData(), *cutter,
            LC_OffsetCacheTrim::Pick{nativePick});
        REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
        if (cutterKind != 0) CHECK(prepared.rootCount == 2);

        const auto nativeBefore = trimGeometry(*native);
        const auto cutterBefore = trimGeometry(*cutter);
        f.action->click(parabolaFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        f.action->hover(parabolaFirst ? cutterPick : nativePick);
        f.action->waitForTrim();
        REQUIRE_FALSE(trimPreview(*f.action->m_preview).empty());
        f.action->click(parabolaFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) if (entity != parabola) fragments.push_back(entity);
        CHECK(fragments.size() >= direct.branches.size());

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());

        std::vector<const RS_Entity*> expected;
        for (const auto* fragment : fragments)
            if (fragment->rtti() == RS2::EntityLine || fragment->rtti() == RS2::EntitySpline)
                expected.push_back(fragment);
        REQUIRE_FALSE(expected.empty());
        for (const auto format : formats) {
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("transformed-cusp-trim-%1-%2-%3-%4-%5-%6-%7")
                    .arg(profileKind).arg(reflected).arg(affineFrame).arg(scale)
                    .arg(cutterKind).arg(parabolaFirst).arg(fileIndex++) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            const auto reopenedEntities = live(reopened);
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<const RS_Entity*> actual;
            for (const auto* entity : reopenedEntities)
                if (entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline)
                    actual.push_back(entity);
            CAPTURE(profileKind, reflected, affineFrame, scale, cutterKind, parabolaFirst, format);
            REQUIRE(actual.size() == expected.size());
            std::vector<bool> consumed(actual.size(), false);
            for (const auto* sourceEntity : expected) {
                bool found = false;
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (consumed[i] || !sameGeometry(*sourceEntity, *actual[i])) continue;
                    consumed[i] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }
    }
    CHECK(profileIndex == 144);
}

TEST_CASE("T Trim Two trims exact and beyond-cusp asymmetric branches",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][cusp][asymmetric][trim-two]") {
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    std::size_t fileIndex = 0;
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= 2e-9 * std::max({1.0, std::abs(a), std::abs(b)});
    };
    const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
        return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    };
    const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
        if (expected.rtti() != actual.rtti()) return false;
        if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Line*>(&actual);
            return b && closeVector(a->getData().startpoint, b->getData().startpoint) &&
                closeVector(a->getData().endpoint, b->getData().endpoint);
        }
        if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
            const auto* b = dynamic_cast<const RS_Spline*>(&actual);
            if (!b) return false;
            const auto& x = a->getData();
            const auto& y = b->getData();
            if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
            for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
            for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                if (!close(x.knotslist[i], y.knotslist[i])) return false;
            for (std::size_t i = 0; i < x.weights.size(); ++i)
                if (!close(x.weights[i], y.weights[i])) return false;
            return true;
        }
        return false;
    };
    for (const double ratio : {1.0, 1.02})
    for (const bool circularCutter : {false, true})
    for (const bool parabolaFirst : {false, true}) {
        CAPTURE(ratio, circularCutter, parabolaFirst);
        const double distance = -2.25 * ratio;
        Drawing<true> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {10, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, std::abs(distance), true);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const LC_ParabolaData sourceData{{RS_Vector{-1, 0}, RS_Vector{0, 1}, RS_Vector{2, 0}}};
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->signedDistance == distance);
        const auto direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, std::abs(distance)),
            LC_CurveOffset::makeDirectOptions(*parabola, std::abs(distance), 1e-4),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(direct.branches.size() == 2);

        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double spanWidth = breaks[1] - breaks[0];
        REQUIRE(spanWidth > 0);
        const double parameter = breaks[0] + spanWidth * .5;
        const double step = std::max(1e-8, spanWidth * 1e-4);
        RS_Vector tangent = native->getPointAt(parameter + step) - native->getPointAt(parameter - step);
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        const auto intersection = native->getPointAt(parameter);
        constexpr double cutterHalfLength = .01;
        const RS_Vector cutterStart = intersection - normal * cutterHalfLength;
        const RS_Vector cutterEnd = intersection + normal * cutterHalfLength;
        const auto nativePick = native->getPointAt(parameter + spanWidth * .1);
        RS_Entity* cutter = circularCutter
            ? static_cast<RS_Entity*>(new RS_Circle(&f.graphic, RS_CircleData{intersection, cutterHalfLength}))
            : static_cast<RS_Entity*>(new RS_Line(&f.graphic, RS_LineData{cutterStart, cutterEnd}));
        f.graphic.addEntity(cutter);
        const auto cutterPick = circularCutter
            ? intersection + RS_Vector{cutterHalfLength, 0}
            : intersection + (cutterEnd - cutterStart) * .25;
        const auto kernelTrim = LC_OffsetCacheTrim::prepare(native->getData(), *cutter,
            LC_OffsetCacheTrim::Pick{nativePick});
        REQUIRE(kernelTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
        CHECK_FALSE(kernelTrim.fragments.empty());
        if (circularCutter) CHECK(kernelTrim.rootCount == 2);
        const auto& cacheData = native->getData();
        std::size_t spanCount = 0;
        std::size_t cuspSpan = cacheData.controlPoints.size();
        for (std::size_t begin = 0; begin < cacheData.knotslist.size();) {
            std::size_t end = begin + 1;
            while (end < cacheData.knotslist.size() && cacheData.knotslist[end] == cacheData.knotslist[begin]) ++end;
            if (end < cacheData.knotslist.size()) {
                if (end - begin == cacheData.degree + 1) cuspSpan = spanCount;
                ++spanCount;
            }
            begin = end;
        }
        REQUIRE(cuspSpan < spanCount);
        std::vector<bool> untouchedBranchSpans(spanCount - cuspSpan, false);
        for (const auto& fragment : kernelTrim.fragments)
            for (const auto& section : fragment.sourceSections) {
                if (section.rawSpan < cuspSpan) continue;
                REQUIRE(section.from == 0);
                REQUIRE(section.to == 1);
                untouchedBranchSpans[section.rawSpan - cuspSpan] = true;
            }
        CHECK(std::all_of(untouchedBranchSpans.begin(), untouchedBranchSpans.end(),
                          [](const bool kept) { return kept; }));

        const auto nativeBefore = trimGeometry(*native);
        const auto cutterBefore = trimGeometry(*cutter);
        f.action->click(parabolaFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        f.action->hover(parabolaFirst ? cutterPick : nativePick);
        f.action->waitForTrim();
        const auto preview = trimPreview(*f.action->m_preview);
        REQUIRE_FALSE(preview.empty());
        f.action->click(parabolaFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        std::vector<std::string> committed;
        for (auto* entity : live(f.graphic)) {
            if (entity == parabola) continue;
            fragments.push_back(entity);
            if (entity->rtti() == RS2::EntitySpline || entity->rtti() == RS2::EntityArc ||
                entity->rtti() == RS2::EntityEllipse)
                committed.push_back(trimGeometry(*entity));
        }
        auto expectedPreview = preview;
        std::sort(committed.begin(), committed.end());
        std::sort(expectedPreview.begin(), expectedPreview.end());
        CHECK(committed == expectedPreview);
        CHECK(fragments.size() >= direct.branches.size());

        std::vector<const RS_Entity*> expected;
        for (const auto* entity : fragments)
            if (entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline)
                expected.push_back(entity);
        REQUIRE_FALSE(expected.empty());
        for (const auto format : formats) {
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("asymmetric-cusp-trim-%1-%2").arg(circularCutter).arg(fileIndex++) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            std::vector<const RS_Entity*> actual;
            const auto reopenedEntities = live(reopened);
            CHECK(std::count_if(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }) == 0);
            for (const auto* entity : reopenedEntities)
                if (entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline)
                    actual.push_back(entity);
            CAPTURE(format, parabolaFirst);
            REQUIRE(actual.size() == expected.size());
            std::vector<bool> consumed(actual.size(), false);
            for (const auto* sourceEntity : expected) {
                bool found = false;
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (consumed[i] || !sameGeometry(*sourceEntity, *actual[i])) continue;
                    consumed[i] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}
