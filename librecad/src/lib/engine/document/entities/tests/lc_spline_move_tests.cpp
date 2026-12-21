/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_Spline moves and staged edits: overflow preflight, aliasing and publication order.

#include "lc_spline_test_fixture.h"

TEST_CASE("Spline move preflights overflow and preserves aliased offsets",
          "[RS_Spline][move][staging]") {
  SECTION("overflow and invalid offset leave source and display unchanged") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1e308,1}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = {{0,0}, {1e308,1}};
    data.fitStartTangent = {1,2}; data.fitEndTangent = {2,3};
    data.fitTangentsConstrained = true; data.fitTolerance = .25;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto* child = spline.entityAt(0);
    const auto minimum = spline.getMin(), maximum = spline.getMax();
    CHECK_FALSE(spline.tryMove({1e308,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.entityAt(0) == child);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximum));
    CHECK_FALSE(spline.tryMove({NAN,0}));
    spline.move({1e308,0});
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.entityAt(0) == child);
  }
  SECTION("a finite translation cannot collapse a nonconstant net") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = data.controlPoints;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto* child = spline.entityAt(0);
    CHECK_FALSE(spline.tryMove({1e16,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.entityAt(0) == child);
    spline.move({1e16,0});
    CHECK(sameSplineDataBits(spline.getData(), before));
    // A genuinely constant input remains a valid move.
    data.controlPoints = {{0,0}, {0,0}};
    data.fitPoints = data.controlPoints;
    RS_Spline constant{nullptr, data};
    CHECK(constant.tryMove({1e16,0}));
    CHECK(constant.getData().controlPoints[0].x == 1e16);
  }
  SECTION("partial control or fit point collapse refuses atomically") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}, {8,0}};
    data.knotslist = {0,0,.5,1,1}; data.weights = {1,1,1};
    const RS_Vector shift{1e16, 0};
    REQUIRE(data.controlPoints[0].x + shift.x == data.controlPoints[1].x + shift.x);
    REQUIRE(data.controlPoints[1].x + shift.x != data.controlPoints[2].x + shift.x);
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    const auto before = spline.getData();
    const auto* child = spline.first();
    const auto minimum = spline.getMin(), maximum = spline.getMax();
    CHECK_FALSE(spline.tryMove(shift));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.first() == child);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximum));

    // Distinct fit samples can collapse even when every control pair survives.
    data.controlPoints = {{0,0}, {4,0}, {8,0}};
    data.fitPoints = {{0,0}, {1,0}, {8,0}};
    RS_Spline fit{nullptr, data};
    REQUIRE(fit.hasCurrentFitDefinition());
    const auto fitBefore = fit.getData();
    const auto* fitChild = fit.first();
    CHECK_FALSE(fit.tryMove(shift));
    CHECK(sameSplineDataBits(fit.getData(), fitBefore));
    CHECK(fit.hasCurrentFitDefinition());
    CHECK(fit.first() == fitChild);
  }
  SECTION("already repeated weighted controls remain movable") {
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {0,0}, {4,0}, {8,0}, {12,0}};
    data.knotslist = {0,0,0,.5,.5,1,1,1}; data.weights = {1,2,1,3,1};
    data.fitPoints = {{0,0}, {0,0}, {4,0}, {8,0}, {12,0}};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    REQUIRE(spline.hasCurrentFitDefinition());
    CHECK(spline.tryMove({1e16,0}));
    CHECK(spline.getData().controlPoints[0].x == 1e16);
    CHECK(spline.getData().controlPoints[1].x == 1e16);
    CHECK(spline.getData().controlPoints[2].x == 1e16 + 4);
    CHECK(spline.hasCurrentFitDefinition());
  }
  SECTION("finite coordinates that lose display refuse without mutation") {
    const double maximum = std::numeric_limits<double>::max();
    RS_SplineData data{2, false};
    for (int i = 0; i != 3; ++i) {
      data.controlPoints.emplace_back(maximum * (-0.3 + 0.5 * i / 2), (i % 2) * maximum * .01);
      data.weights.push_back(1.);
    }
    data.knotslist = {0,0,0,1,1,1};
    data.fitPoints = {data.controlPoints.front(), data.controlPoints.back()};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto minimum = spline.getMin(), maximumBounds = spline.getMax();
    const auto first = spline.first();
    const auto count = spline.count();
    const RS_Vector shift{-0.4 * maximum, 0};
    for (const auto &point : data.controlPoints) REQUIRE(std::isfinite(point.x + shift.x));
    CHECK_FALSE(spline.tryMove(shift));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.count() == count);
    CHECK(spline.first() == first);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximumBounds));
  }
  SECTION("borrowed display refuses without changing its owner or children") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.count() > 0);
    const auto before = spline.getData();
    const auto *child = spline.first();
    spline.setOwner(false);
    CHECK_FALSE(spline.tryMove({0,0}));
    CHECK_FALSE(spline.tryMove({1,2}));
    CHECK_FALSE(spline.isOwner());
    CHECK(spline.first() == child);
    CHECK(sameSplineDataBits(spline.getData(), before));
    spline.setOwner(true); // Restore ownership for cleanup.
  }
  SECTION("identity still refuses a corrupt displayed spline") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.count() > 0);
    spline.getData().knotslist.clear();
    const auto before = spline.getData();
    const auto* first = spline.first();
    CHECK_FALSE(spline.tryMove({0,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.first() == first);
  }
  SECTION("the displacement can alias the first stored control point") {
    RS_SplineData data{1, false};
    data.controlPoints = {{2,3}, {4,5}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = {{2,3}, {4,5}}; data.fitTolerance = .25;
    data.fitTangentsConstrained = true; data.fitStartTangent = {1,2}; data.fitEndTangent = {3,4};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.tryMove(spline.getData().controlPoints.front()));
    CHECK(spline.getData().controlPoints[0] == RS_Vector(4,6));
    CHECK(spline.getData().controlPoints[1] == RS_Vector(6,8));
    CHECK(spline.getData().fitPoints[0] == RS_Vector(4,6));
    CHECK(spline.getData().fitPoints[1] == RS_Vector(6,8));
    CHECK(spline.getData().fitStartTangent == data.fitStartTangent);
    CHECK(spline.getData().fitEndTangent == data.fitEndTangent);
    CHECK(spline.getData().fitTolerance == data.fitTolerance);
    CHECK(spline.hasCurrentFitDefinition());
  }
}

TEST_CASE("A zero spline move retains the selected display without notification",
          "[RS_Spline][move][staging][identity]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    int calls = 0;
    void selectionChanged() override { ++calls; }
  };
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1}, {3,1}};
  data.fitPoints = data.controlPoints;
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data);
  graphic.addEntity(spline);
  REQUIRE(spline->count() > 0);
  REQUIRE(spline->hasCurrentFitDefinition());
  auto* first = spline->first();
  graphic.select(QList<RS_Entity *>{first}, true);
  REQUIRE_FALSE(graphic.getSelection()->isEmpty());
  Observer observer;
  graphic.getSelection()->addListener(&observer);
  const auto before = spline->getData();
  const auto minimum = spline->getMin(), maximum = spline->getMax();
  CHECK(spline->tryMove({0.0, -0.0, 0.0}));
  graphic.getSelection()->removeListener(&observer);
  CHECK(observer.calls == 0);
  CHECK(spline->first() == first);
  CHECK_FALSE(graphic.getSelection()->isEmpty());
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(spline->hasCurrentFitDefinition());
  CHECK(samePointBits(spline->getMin(), minimum));
  CHECK(samePointBits(spline->getMax(), maximum));
}

TEST_CASE("Spline move publishes complete geometry before selection callbacks",
          "[RS_Spline][move][staging][callback]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    RS_Spline *spline = nullptr;
    RS_Graphic *graphic = nullptr;
    bool mutate = false;
    bool complete = false;
    int calls = 0;
    void selectionChanged() override {
      ++calls;
      complete = spline->getData().controlPoints.front() == RS_Vector(2, 3) &&
                 spline->count() > 0 && graphic->getSelection()->isEmpty();
      if (mutate) spline->getData().fitPoints.back().x += 7.;
    }
  };
  for (const bool mutate : {false, true}) {
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_SplineData data{1, false};
    data.controlPoints = {{1,1}, {3,1}};
    data.fitPoints = data.controlPoints;
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    auto *spline = new RS_Spline(&graphic, data);
    graphic.addEntity(spline);
    REQUIRE(spline->count() > 0);
    REQUIRE(spline->hasCurrentFitDefinition());
    graphic.select(QList<RS_Entity *>{spline->first()}, true);
    REQUIRE_FALSE(graphic.getSelection()->isEmpty());
    Observer observer;
    observer.spline = spline; observer.graphic = &graphic; observer.mutate = mutate;
    graphic.getSelection()->addListener(&observer);
    const bool moved = spline->tryMove({1,2});
    graphic.getSelection()->removeListener(&observer);
    REQUIRE(moved);
    CHECK(observer.calls == 1);
    CHECK(observer.complete);
    CHECK(graphic.getSelection()->isEmpty());
    CHECK(spline->hasCurrentFitDefinition() == !mutate);
    CHECK(spline->getData().controlPoints.back() == RS_Vector(4,3));
    CHECK(spline->getData().fitPoints.back() == RS_Vector(mutate ? 11 : 4, 3));
  }
}

TEST_CASE("Spline move tolerates source deletion by a selection callback",
          "[RS_Spline][move][staging][callback][lifetime]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    RS_Spline *spline = nullptr;
    RS_Graphic *graphic = nullptr;
    bool removed = false;
    int calls = 0;
    void selectionChanged() override {
      ++calls;
      removed = graphic->removeEntity(spline);
      spline = nullptr;
    }
  };
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1}, {3,1}};
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data);
  graphic.addEntity(spline);
  REQUIRE(spline->count() > 0);
  graphic.select(QList<RS_Entity *>{spline->first()}, true);
  Observer observer;
  observer.spline = spline; observer.graphic = &graphic;
  graphic.getSelection()->addListener(&observer);
  const bool moved = spline->tryMove({1,2});
  graphic.getSelection()->removeListener(&observer);
  CHECK(moved);
  CHECK(observer.calls == 1);
  CHECK(observer.removed);
  CHECK(graphic.count() == 0);
  CHECK(graphic.getSelection()->isEmpty());
}

TEST_CASE("Staged spline move refusal preserves the source and sibling",
          "[RS_Spline][move][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1e308,1}};
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line); source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  auto rejected = tx::prepare(source, {tx::Step::move({1e308,0})});
  CHECK_FALSE(rejected); CHECK_FALSE(rejected.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
  struct Access final : RS_Modification { using RS_Modification::getTransformedClone; };
  const std::unique_ptr<RS_Entity> modified{Access::getTransformedClone(
      false, spline, {tx::Step::move({1e308,0})}, false)};
  CHECK_FALSE(modified);
  CHECK(sameSplineDataBits(spline->getData(), before));

  RS_SplineData shortData{1, false};
  shortData.controlPoints = {{0,0}, {1,0}, {8,0}};
  shortData.knotslist = {0,0,.5,1,1}; shortData.weights = {1,1,1};
  RS_EntityContainer shortGroup{nullptr};
  auto* shortLine = new RS_Line(&shortGroup, {0,1}, {1,1});
  auto* shortSpline = new RS_Spline(&shortGroup, shortData);
  shortGroup.addEntity(shortLine); shortGroup.addEntity(shortSpline);
  const auto shortBefore = shortSpline->getData();
  const auto lineBefore = shortLine->getStartpoint();
  auto collapsed = tx::prepare(shortGroup, {tx::Step::move({1e16,0})});
  CHECK_FALSE(collapsed); CHECK_FALSE(collapsed.entity);
  CHECK(sameSplineDataBits(shortSpline->getData(), shortBefore));
  CHECK(samePointBits(shortLine->getStartpoint(), lineBefore));
}

TEST_CASE("Spline publishes definition before retiring display children",
          "[RS_Spline][move][staging][retirement]") {
  struct ObserverLine final : RS_Line {
    RS_Spline *owner;
    bool &called;
    bool &complete;
    ObserverLine(RS_Spline *spline, bool &wasCalled, bool &wasComplete)
        : RS_Line(spline, RS_LineData{{1,1},{3,1}}), owner(spline), called(wasCalled), complete(wasComplete) {}
    ~ObserverLine() override {
      called = true;
      complete = owner->getData().controlPoints.front() == RS_Vector(2,3) &&
                 owner->getData().controlPoints.back() == RS_Vector(4,3) &&
                 owner->count() > 0 && owner->getMin() == RS_Vector(2,3) &&
                 owner->getMax() == RS_Vector(4,3) && owner->hasCurrentFitDefinition();
    }
  };
  REQUIRE(lc::test::ensureSettings());
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1},{3,1}}; data.fitPoints = data.controlPoints;
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data); graphic.addEntity(spline);
  spline->clear();
  bool called = false, complete = false;
  spline->addEntity(new ObserverLine(spline, called, complete));
  REQUIRE(spline->tryMove({1,2}));
  CHECK(called);
  CHECK(complete);
}

TEST_CASE("Retired spline display can remove the published source",
          "[RS_Spline][move][staging][retirement][lifetime]") {
  struct RemovingLine final : RS_Line {
    RS_Graphic *document;
    RS_Spline *owner;
    bool &removed;
    RemovingLine(RS_Graphic *graphic, RS_Spline *spline, bool &wasRemoved)
        : RS_Line(spline, RS_LineData{{1,1},{3,1}}), document(graphic), owner(spline), removed(wasRemoved) {}
    ~RemovingLine() override { removed = document->removeEntity(owner); }
  };
  struct Observer final : LC_SelectedSetListener {
    RS_Graphic *document = nullptr;
    int calls = 0;
    bool complete = false;
    void selectionChanged() override {
      ++calls;
      complete = document->count() == 0 && document->getSelection()->isEmpty();
    }
  };
  REQUIRE(lc::test::ensureSettings());
  RS_Graphic graphic; graphic.initForNewDocument();
  RS_SplineData data{1, false}; data.controlPoints={{1,1},{3,1}};
  data.knotslist={0,0,1,1}; data.weights={1,1};
  auto *spline=new RS_Spline(&graphic,data); graphic.addEntity(spline); spline->clear();
  bool removed=false;
  auto *old=new RemovingLine(&graphic,spline,removed); spline->addEntity(old);
  graphic.select(QList<RS_Entity*>{old}, true);
  Observer observer; observer.document=&graphic; graphic.getSelection()->addListener(&observer);
  const bool moved=spline->tryMove({1,2});
  graphic.getSelection()->removeListener(&observer);
  CHECK(moved); CHECK(removed); CHECK(graphic.count()==0);
  CHECK(observer.calls==1); CHECK(observer.complete);
}

TEST_CASE("Staged spline edits publish fields before display retirement",
          "[RS_Spline][staging][retirement][edits]") {
  struct ObservedLine final : RS_Line {
    RS_Spline &owner; bool &called; bool &complete; bool fit;
    ObservedLine(RS_Spline &spline, bool &wasCalled, bool &wasComplete, bool fitEdit,
                 const RS_Vector& start={1,1}, const RS_Vector& end={3,1})
        : RS_Line(&spline, RS_LineData{start,end}), owner(spline),
          called(wasCalled), complete(wasComplete), fit(fitEdit) {}
    ~ObservedLine() override {
      called=true;
      complete=owner.count()>0 && (fit
          ? owner.getData().fitPoints.size()==2 && owner.getData().fitPoints.front()==RS_Vector(2,3) &&
            owner.hasCurrentFitDefinition()
          : owner.getData().knotslist.front()==-0.25 && owner.getData().fitPoints.empty());
    }
  };
  REQUIRE(lc::test::ensureSettings());
  bool called=false, complete=false;
  SECTION("fit points") {
    RS_SplineData data{1,false}; data.controlPoints={{1,1},{3,1}};
    data.knotslist={0,0,1,1}; data.weights={1,1};
    RS_Spline spline(nullptr,data); spline.clear();
    spline.addEntity(new ObservedLine(spline,called,complete,true));
    REQUIRE(spline.trySetFitPoints({{2,3},{5,4}}));
    CHECK(called); CHECK(complete);
  }
  SECTION("wrapped knots") {
    RS_Spline spline(nullptr,makeCanonicalWrappedData());
    REQUIRE(spline.validate()); REQUIRE(spline.count()>0);
    const auto start=spline.first()->getStartpoint();
    const auto end=spline.last()->getEndpoint();
    spline.clear();
    spline.addEntity(new ObservedLine(spline,called,complete,false,start,end));
    spline.setKnot(0,-0.25);
    CHECK(called); CHECK(complete);
  }
}
