/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** Copyright (C) 2026 LibreCAD.org
** Copyright (C) 2026 Dongxu Li
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
#include "rs_entitycontainer.h"
#include "rs_block.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "lc_selectedset.h"
#include "lc_selectedsetlistener.h"
#include "rs_settings.h"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

namespace {
void initializeSettings() {
    if (!RS_Settings::instance()) RS_Settings::init("LibreCAD","LibreCAD-tests");
}
struct AtomicContainer : RS_EntityContainer {
    using RS_EntityContainer::RS_EntityContainer;
    using RS_EntityContainer::replaceOwnedEntities;

    auto replaceRetiringDocuments(std::vector<std::unique_ptr<RS_Entity>> &&incoming) {
        return replaceOwnedEntities(std::move(incoming), RetiredDocumentPolicy::Retire);
    }

    auto replaceDeferringEntities(std::vector<std::unique_ptr<RS_Entity>> &&incoming) {
        return replaceOwnedEntities(std::move(incoming), RetiredDocumentPolicy::Reject, RetiredEntityPolicy::Defer);
    }
};
std::vector<std::unique_ptr<RS_Entity>> replacement() {
    std::vector<std::unique_ptr<RS_Entity>> result;
    result.push_back(std::make_unique<RS_Line>(nullptr,RS_LineData({100,200},{110,220})));
    return result;
}
struct Observer : LC_SelectedSetListener {
    AtomicContainer *target=nullptr;
    LC_SelectedSet *selection=nullptr;
    int calls=0;
    void selectionChanged() override {
        ++calls;
        CHECK(target->count()==1);
        CHECK(target->getMin()==RS_Vector(100,200));
        CHECK(target->getMax()==RS_Vector(110,220));
        CHECK(target->first()->getParent()==target);
        CHECK(selection->isEmpty());
    }
};
}

TEST_CASE("Owned replacement atomically publishes bounds and cleans selected descendants", "[container][native-prerequisite]") {
    initializeSettings();
    RS_Graphic graphic;
    AtomicContainer target(&graphic);
    auto group=std::make_unique<RS_EntityContainer>(&target);
    auto *oldLeaf=new RS_Line(group.get(),RS_LineData({1,2},{3,4}));
    group->addEntity(oldLeaf);group->forcedCalculateBorders();
    target.addEntity(group.release());target.forcedCalculateBorders();
    graphic.select(QList<RS_Entity*>{oldLeaf});REQUIRE_FALSE(graphic.getSelection()->isEmpty());
    // Prime the deep-iteration cached subcontainer with retired geometry.
    REQUIRE(target.firstEntity(RS2::ResolveAll)==oldLeaf);
    Observer observer;observer.target=&target;observer.selection=graphic.getSelection();
    graphic.getSelection()->addListener(&observer);
    auto input=replacement();const auto *incoming=input.front().get();
    auto notification=target.replaceOwnedEntities(std::move(input));
    CHECK(observer.calls==0);CHECK(graphic.getSelection()->isEmpty());
    CHECK(target.count()==1);CHECK(target.first()==incoming);CHECK(target.first()->getParent()==&target);
    CHECK(target.firstEntity(RS2::ResolveAll)==incoming);
    CHECK(target.getMin()==RS_Vector(100,200));CHECK(target.getMax()==RS_Vector(110,220));
    notification.notify();CHECK(observer.calls==1);
    notification.notify();CHECK(observer.calls==1); // Consumed notification.
}

TEST_CASE("Owned replacement preserves silent selection nesting and empty/no-owner contracts", "[container][native-prerequisite]") {
    initializeSettings();
    RS_Graphic graphic;AtomicContainer target(&graphic);
    auto *old=new RS_Line(&target,RS_LineData({1,2},{3,4}));target.addEntity(old);graphic.select(QList<RS_Entity*>{old});
    Observer observer;observer.target=&target;observer.selection=graphic.getSelection();graphic.getSelection()->addListener(&observer);
    graphic.getSelection()->disableListeners();graphic.getSelection()->disableListeners();
    auto input=replacement();auto notification=target.replaceOwnedEntities(std::move(input));notification.notify();
    CHECK(observer.calls==0);graphic.getSelection()->enableListeners();CHECK(observer.calls==0);
    graphic.getSelection()->enableListeners();CHECK(observer.calls==1);
    graphic.getSelection()->removeListener(&observer);
    std::vector<std::unique_ptr<RS_Entity>> empty;
    auto emptyNotification=target.replaceOwnedEntities(std::move(empty));emptyNotification.notify();
    CHECK(target.isEmpty());CHECK_FALSE(target.hasValidBorders());
    AtomicContainer borrowed(nullptr,false);auto refused=replacement();const auto *pointer=refused.front().get();
    CHECK_THROWS_AS(borrowed.replaceOwnedEntities(std::move(refused)),std::invalid_argument);
    CHECK(refused.front().get()==pointer);CHECK(refused.front()->getParent()==nullptr);CHECK(borrowed.isEmpty());
    AtomicContainer parented;refused.front()->setParent(&parented);
    CHECK_THROWS_AS(target.replaceOwnedEntities(std::move(refused)),std::invalid_argument);
    CHECK(refused.front().get()==pointer);CHECK(target.isEmpty());
    refused.front()->setParent(nullptr);
}

TEST_CASE("Owned replacement does not retire selected borrowed descendants", "[container][native-prerequisite][borrowed]") {
    initializeSettings();
    RS_Graphic graphic;
    auto *survivor=new RS_Line(&graphic,RS_LineData({1,2},{3,4}));graphic.addEntity(survivor);
    AtomicContainer target(&graphic);
    auto *borrower=new RS_EntityContainer(&target,false);borrower->addEntity(survivor);target.addEntity(borrower);
    graphic.select(QList<RS_Entity*>{survivor});REQUIRE(survivor->getFlag(RS2::FlagSelected));
    auto input=replacement();auto notification=target.replaceOwnedEntities(std::move(input));notification.notify();
    CHECK(survivor->getFlag(RS2::FlagSelected));REQUIRE_FALSE(graphic.getSelection()->isEmpty());
    CHECK(graphic.getSelection()->first()==survivor);CHECK(survivor->getParent()==&graphic);
    CHECK(graphic.first()==survivor);
}

TEST_CASE("Replacement notification is postcommit even when listeners throw or reenter", "[container][native-prerequisite][notification]") {
    initializeSettings();
    struct ThrowingObserver : LC_SelectedSetListener {
        AtomicContainer *target=nullptr;bool published=false;int calls=0;
        void selectionChanged() override {
            ++calls;CHECK(published);CHECK(target->getMin()==RS_Vector(100,200));
            CHECK(target->first()->getParent()==target);throw std::runtime_error("postcommit notification");
        }
    };
    struct ReentrantObserver : LC_SelectedSetListener {
        AtomicContainer *target=nullptr;int calls=0;
        void selectionChanged() override {
            ++calls;CHECK(target->count()==1);CHECK(target->getMin()==RS_Vector(100,200));
            std::vector<std::unique_ptr<RS_Entity>> empty;
            auto notification=target->replaceOwnedEntities(std::move(empty));notification.notify();
            CHECK(target->isEmpty());CHECK_FALSE(target->hasValidBorders());
        }
    };
    RS_Graphic graphic;AtomicContainer target(&graphic);
    auto selectedOld=[&] {
        auto *old=new RS_Line(&target,RS_LineData({1,2},{3,4}));target.addEntity(old);
        graphic.select(QList<RS_Entity*>{old});
    };
    selectedOld();
    ThrowingObserver throwing;throwing.target=&target;graphic.getSelection()->addListener(&throwing);
    auto input=replacement();auto notification=target.replaceOwnedEntities(std::move(input));
    throwing.published=true;
    CHECK_THROWS_AS(notification.notify(),std::runtime_error);CHECK(throwing.calls==1);
    CHECK(target.getMin()==RS_Vector(100,200));CHECK(graphic.getSelection()->isEmpty());
    notification.notify();CHECK(throwing.calls==1);graphic.getSelection()->removeListener(&throwing);
    target.clear();selectedOld();
    ReentrantObserver reentrant;reentrant.target=&target;graphic.getSelection()->addListener(&reentrant);
    input=replacement();auto next=target.replaceOwnedEntities(std::move(input));next.notify();
    CHECK(reentrant.calls==1);CHECK(target.isEmpty());CHECK(graphic.getSelection()->isEmpty());
}

TEST_CASE("Owned replacement safely retires nested document selection domains",
          "[entity-container][replace][retired-document]") {
    initializeSettings();
    struct RetiredObserver : LC_SelectedSetListener {
        AtomicContainer *target = nullptr; bool *published = nullptr;
        int changes = 0, destroyed = 0;
        void selectionChanged() override { ++changes; }
        void selectedSetDestroyed() override {
            ++destroyed; CHECK(*published); CHECK(target->count() == 1);
            CHECK(target->getMin() == RS_Vector(100, 200));
            CHECK(target->getMax() == RS_Vector(110, 220));
        }
    };
    struct SurvivingObserver : LC_SelectedSetListener {
        AtomicContainer *target = nullptr; LC_SelectedSet *selection = nullptr;
        RS_Entity *survivor = nullptr; bool *published = nullptr; int changes = 0;
        void selectionChanged() override {
            ++changes; CHECK(*published); CHECK(target->count() == 1);
            REQUIRE_FALSE(selection->isEmpty()); CHECK(selection->first() == survivor);
            CHECK(survivor->getFlag(RS2::FlagSelected));
        }
    };

    RS_Graphic graphic;
    auto *borrowed = new RS_Line(&graphic, RS_LineData({-2, -1}, {-1, -1}));
    graphic.addEntity(borrowed); graphic.select(QList<RS_Entity*>{borrowed});
    AtomicContainer target(&graphic);
    auto *block = new RS_Block(&target, RS_BlockData("retired", {0, 0}, false));
    auto *leaf = new RS_Line(block, RS_LineData({1, 2}, {3, 4})); block->addEntity(leaf);
    auto *nested = new RS_Block(block, RS_BlockData("nested", {0, 0}, false));
    auto *nestedLeaf = new RS_Line(nested, RS_LineData({5, 6}, {7, 8}));
    nested->addEntity(nestedLeaf); block->addEntity(nested); target.addEntity(block);
    block->select(QList<RS_Entity*>{leaf}); nested->select(QList<RS_Entity*>{nestedLeaf});
    // An outer selection can explicitly contain nested-document nodes.
    block->RS_Entity::setSelectionFlag(true); graphic.getSelection()->add(block);
    graphic.getSelection()->add(nestedLeaf); block->getSelection()->add(nestedLeaf);
    block->getSelection()->add(borrowed); // Borrowed entity survives retirement.

    bool published = false; RetiredObserver outerRetired, innerRetired;
    outerRetired.target = innerRetired.target = &target;
    outerRetired.published = innerRetired.published = &published;
    block->getSelection()->addListener(&outerRetired); nested->getSelection()->addListener(&innerRetired);
    SurvivingObserver surviving; surviving.target = &target; surviving.selection = graphic.getSelection();
    surviving.survivor = borrowed; surviving.published = &published;
    graphic.getSelection()->addListener(&surviving);

    auto refused = replacement(); const auto *incoming = refused.front().get();
    CHECK_THROWS_AS(target.replaceOwnedEntities(std::move(refused)), std::invalid_argument);
    REQUIRE(refused.size() == 1); CHECK(refused.front().get() == incoming);
    CHECK(target.first() == block); CHECK(outerRetired.destroyed == 0);
    auto notification = target.replaceRetiringDocuments(std::move(refused));
    CHECK(target.first() == incoming); CHECK(outerRetired.destroyed == 0); CHECK(innerRetired.destroyed == 0);
    CHECK(outerRetired.changes == 0); CHECK(innerRetired.changes == 0); CHECK(surviving.changes == 0);
    REQUIRE_FALSE(graphic.getSelection()->isEmpty()); CHECK(graphic.getSelection()->first() == borrowed);
    CHECK(borrowed->getFlag(RS2::FlagSelected)); CHECK_FALSE(block->getFlag(RS2::FlagSelected));
    CHECK_FALSE(leaf->getFlag(RS2::FlagSelected)); CHECK_FALSE(nestedLeaf->getFlag(RS2::FlagSelected));
    published = true; notification.notify();
    CHECK(outerRetired.destroyed == 1); CHECK(innerRetired.destroyed == 1);
    CHECK(outerRetired.changes == 0); CHECK(innerRetired.changes == 0);
    CHECK(surviving.changes == 1); CHECK(borrowed->getFlag(RS2::FlagSelected));
    notification.notify(); CHECK(surviving.changes == 1);
    graphic.getSelection()->removeListener(&surviving);
}

TEST_CASE("Retired document callbacks cannot leave dangling selection notifications",
          "[entity-container][replace][retired-document]") {
    initializeSettings();
    struct DestroyGraphic : LC_SelectedSetListener {
        std::unique_ptr<RS_Graphic> *graphic = nullptr; bool *published = nullptr;
        int destroyed = 0, changes = 0;
        void selectionChanged() override { ++changes; }
        void selectedSetDestroyed() override { ++destroyed; CHECK(*published); graphic->reset(); }
    };
    struct OuterObserver : LC_SelectedSetListener {
        int changes = 0, destroyed = 0;
        void selectionChanged() override { ++changes; }
        void selectedSetDestroyed() override { ++destroyed; }
    };
    auto graphic = std::make_unique<RS_Graphic>(); AtomicContainer target(graphic.get());
    auto *block = new RS_Block(&target, RS_BlockData("retired", {0, 0}, false));
    auto *leaf = new RS_Line(block, RS_LineData({1, 2}, {3, 4})); block->addEntity(leaf); target.addEntity(block);
    block->select(QList<RS_Entity*>{leaf}); graphic->getSelection()->add(leaf);
    bool published = false; DestroyGraphic destroyGraphic; destroyGraphic.graphic = &graphic; destroyGraphic.published = &published;
    block->getSelection()->addListener(&destroyGraphic); OuterObserver outer; graphic->getSelection()->addListener(&outer);
    auto input = replacement();
    auto notification = target.replaceRetiringDocuments(std::move(input));
    CHECK(destroyGraphic.destroyed == 0); CHECK(outer.changes == 0);
    published = true; notification.notify();
    CHECK_FALSE(graphic); CHECK(destroyGraphic.destroyed == 1); CHECK(destroyGraphic.changes == 0);
    CHECK(outer.changes == 0); CHECK(outer.destroyed == 1); target.setParent(nullptr);
}

TEST_CASE("Unnotified replacement still releases retired document trees",
          "[entity-container][replace][retired-document]") {
    initializeSettings();
    struct DestroyedObserver : LC_SelectedSetListener {
        int destroyed = 0;
        void selectionChanged() override { FAIL("retired selection must not notify changes"); }
        void selectedSetDestroyed() override { ++destroyed; }
    } observer;
    RS_Graphic graphic; AtomicContainer target(&graphic);
    auto *block = new RS_Block(&target, RS_BlockData("retired", {0, 0}, false));
    auto *leaf = new RS_Line(block, RS_LineData({1, 2}, {3, 4}));
    block->addEntity(leaf); target.addEntity(block); block->select(QList<RS_Entity*>{leaf});
    block->getSelection()->addListener(&observer);
    {
        auto input = replacement();
        auto notification = target.replaceRetiringDocuments(std::move(input));
        CHECK(observer.destroyed == 0);
    }
    CHECK(observer.destroyed == 1);
    CHECK(target.getMin() == RS_Vector(100, 200));
}

TEST_CASE("Owned replacement identifies document domains without virtual queries",
          "[entity-container][replace][document-classification]") {
    initializeSettings();
    struct ProbedLine : RS_Line {
        int *queries;
        bool pretendDocument = false;
        ProbedLine(RS_EntityContainer *parent, int &count)
            : RS_Line(parent, RS_LineData({1, 2}, {3, 4})), queries(&count) {}
        bool isDocument() const override { ++*queries; return pretendDocument; }
    };
    struct ProbedGraphic : RS_Graphic {
        mutable int queries = 0;
        bool isDocument() const override { ++queries; return true; }
    };
    struct ProbedBlock : RS_Block {
        mutable int queries = 0;
        explicit ProbedBlock(RS_EntityContainer *parent)
            : RS_Block(parent, RS_BlockData("retired", {0, 0}, false)) {}
        bool isDocument() const override { ++queries; return false; }
    };

    ProbedGraphic graphic;
    AtomicContainer target(&graphic);
    int lineQueries = 0;
    auto *line = new ProbedLine(&target, lineQueries);
    target.addEntity(line);
    graphic.select(QList<RS_Entity*>{line});
    REQUIRE_FALSE(graphic.getSelection()->isEmpty());
    lineQueries = 0;
    graphic.queries = 0;
    auto input = replacement();
    auto notification = target.replaceOwnedEntities(std::move(input));
    CHECK(lineQueries == 0);
    CHECK(graphic.queries == 0);
    CHECK(graphic.getSelection()->isEmpty());
    notification.notify();

    target.clear();
    auto *block = new ProbedBlock(&target);
    target.addEntity(block);
    block->queries = 0;
    graphic.queries = 0;
    input = replacement();
    CHECK_THROWS_AS(target.replaceOwnedEntities(std::move(input)), std::invalid_argument);
    CHECK(block->queries == 0);
    CHECK(graphic.queries == 0);
    CHECK(target.first() == block);
    CHECK(input.size() == 1);

    target.clear();
    auto *pretender = new ProbedLine(&target, lineQueries);
    target.addEntity(pretender);
    pretender->pretendDocument = true;
    lineQueries = 0;
    auto last = target.replaceOwnedEntities(std::move(input));
    CHECK(lineQueries == 0);
    CHECK(target.count() == 1);
    last.notify();
}


TEST_CASE("Deferred child retirement preserves document-domain refusal",
          "[entity-container][replace][deferred-retirement]") {
    struct ObservedLine final : RS_Line {
        bool &destroyed;
        ObservedLine(RS_EntityContainer *parent, bool &state)
            : RS_Line(parent, RS_LineData{{1,2},{3,4}}), destroyed(state) {}
        ~ObservedLine() override { destroyed=true; }
    };
    initializeSettings();
    RS_Graphic graphic; AtomicContainer target(&graphic);
    bool destroyed=false;
    target.addEntity(new ObservedLine(&target,destroyed));
    auto input=replacement();
    auto notification=target.replaceDeferringEntities(std::move(input));
    CHECK_FALSE(destroyed);
    CHECK(target.getMin()==RS_Vector(100,200));
    notification.notify(); CHECK(destroyed);
    target.clear();
    auto *block=new RS_Block(&target,RS_BlockData("retired",{0,0},false)); target.addEntity(block);
    input=replacement();
    CHECK_THROWS_AS(target.replaceDeferringEntities(std::move(input)), std::invalid_argument);
    CHECK(target.first()==block); CHECK(input.size()==1);
}

TEST_CASE("Entity lookup gives the same index whichever entity was found last", "[container][lookup]") {
    initializeSettings();
    RS_EntityContainer list;
    std::vector<RS_Entity*> lines;
    for (int i = 0; i < 64; ++i) {
        lines.push_back(new RS_Line(&list, RS_LineData({double(i), 0}, {double(i), 1})));
        list.addEntity(lines.back());
    }
    RS_Line stray(nullptr, RS_LineData({0, 0}, {1, 1}));
    for (int i = 0; i < 64; ++i) CHECK(list.findEntityIndex(lines[i]) == i);       // in drawing order
    for (int i = 63; i >= 0; --i) CHECK(list.findEntityIndex(lines[i]) == i);      // against it
    CHECK(list.findEntityIndex(lines[40]) == 40);
    CHECK(list.findEntityIndex(lines[40]) == 40);                                  // the same one again
    CHECK(list.findEntityIndex(&stray) == -1);
    CHECK(list.findEntityIndex(lines[3]) == 3);                                    // after a miss
    CHECK(list.findEntityIndex(nullptr) == -1);
    // the list shrinks below the place the last lookup ended
    CHECK(list.findEntityIndex(lines[63]) == 63);
    for (int i = 32; i < 64; ++i) list.removeEntity(lines[i]);
    CHECK(list.findEntityIndex(lines[10]) == 10);
    CHECK(list.findEntityIndex(lines[0]) == 0);
}

TEST_CASE("Borrowed entity lists track append and removal and find the first occurrence", "[container][lookup]") {
    initializeSettings();
    RS_Line a(nullptr, RS_LineData({0, 0}, {1, 0})), b(nullptr, RS_LineData({0, 1}, {1, 1}));
    RS_EntityContainer list(nullptr, false);
    list.push_back(&a);
    list.push_back(&b);
    const auto before = list.entityListRevision();
    list.push_back(&a);
    const auto appended = list.entityListRevision();
    CHECK(appended != before);
    CHECK(list.findEntityIndex(&b) == 1);
    CHECK(list.findEntityIndex(&a) == 0);
    list.pop_back();
    CHECK(list.entityListRevision() != appended);
}
