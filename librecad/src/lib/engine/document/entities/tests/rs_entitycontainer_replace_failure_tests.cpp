/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** Copyright (C) 2026 LibreCAD.org
** Copyright (C) 2026 Dongxu Li
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
// Dedicated executable only. Never link allocator overrides into Catch/app.
#include "rs_entitycontainer.h"
#include "rs_block.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_line.h"
#include "rs_spline.h"
#include "lc_selectedset.h"
#include "rs_settings.h"
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>
#include <new>

static thread_local bool armed=false, committed=false;
static thread_local std::size_t failAt=0, allocations=0, commitAllocations=0;
void *operator new(std::size_t size) {
    if (armed) {
        ++allocations;
        if (committed) ++commitAllocations;
        if (allocations==failAt) throw std::bad_alloc();
    }
    if (auto *memory=std::malloc(size?size:1)) return memory;
    throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p,std::size_t) noexcept { std::free(p); }
void operator delete[](void *p,std::size_t) noexcept { std::free(p); }
struct AtomicContainer : RS_EntityContainer {
    using RS_EntityContainer::RS_EntityContainer;
    using RS_EntityContainer::replaceOwnedEntities;
    auto replaceRetiringDocument(std::vector<std::unique_ptr<RS_Entity>>&& input) {
        return replaceOwnedEntities(std::move(input), RetiredDocumentPolicy::Retire);
    }
};
struct RetiredLine : RS_Line {
    using RS_Line::RS_Line;
    ~RetiredLine() override { if (armed) committed=true; }
};
static bool blockDestroyed = false;
struct RetiredBlock : RS_Block {
    using RS_Block::RS_Block;
    ~RetiredBlock() override { blockDestroyed = true; }
};
static thread_local const RS_Entity* watchedInsertChild = nullptr;
struct InsertCommitLine : RS_Line {
    using RS_Line::RS_Line;
    RS_Entity* clone() const override { return new InsertCommitLine(*this); }
    ~InsertCommitLine() override {
        if (armed && this == watchedInsertChild) committed = true;
    }
};

int testInsertSourceEditFailures() {
    std::size_t precommitFailures = 0, postcommitFailures = 0;
    for (std::size_t injection = 1; injection < 4096; ++injection) {
        RS_Graphic graphic; graphic.initForNewDocument();
        auto *block = new RS_Block(&graphic, RS_BlockData("insert-failure", {0, 0}, false));
        auto *glyph = new RS_Block(block, RS_BlockData("glyph", {0, 0}, false));
        glyph->addEntity(new InsertCommitLine(glyph, RS_LineData({1, 2}, {3, 4})));
        block->addEntity(glyph);
        RS_SplineData data{1, false}; data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {1, .05}, {2, 0}}; data.fitTolerance = .125;
        auto *sourceSpline = new RS_Spline(block, data); block->addEntity(sourceSpline);
        graphic.addBlock(block); block->select(QList<RS_Entity*>{sourceSpline});
        RS_Insert insert(&graphic, RS_InsertData("insert-failure", {0, 0}, {1, 1}, 0, 1, 1, {0, 0}));
        if (insert.count() != 2) return 60;
        auto *oldGlyph = dynamic_cast<RS_Block*>(insert.entityAt(0));
        auto *oldSpline = insert.entityAt(1);
        if (!oldGlyph || oldGlyph->count() != 1 || !oldSpline) return 61;
        auto *oldLine = oldGlyph->entityAt(0);
        if (!dynamic_cast<InsertCommitLine*>(oldLine)) return 62;
        oldGlyph->select(QList<RS_Entity*>{oldLine});
        graphic.getSelection()->add(oldLine);
        const auto before = insert.getData(); const auto low = insert.getMin(), high = insert.getMax();
        const auto sourceFingerprint = RS_Spline::geometryFingerprint(sourceSpline->getData());
        watchedInsertChild = oldLine; failAt = injection; allocations = commitAllocations = 0;
        committed = false; armed = true; bool threw = false;
        try { insert.scale({0, 0}, {2, 2}); }
        catch (const std::bad_alloc&) { threw = true; }
        armed = false; watchedInsertChild = nullptr;
        if (!committed) {
            if (!threw && insert.lastSourceEditSucceeded()) return 63;
            ++precommitFailures;
            const auto after = insert.getData();
            if (after.name != before.name || after.insertionPoint != before.insertionPoint ||
                after.scaleFactor != before.scaleFactor || after.extrusion != before.extrusion ||
                after.angle != before.angle || after.cols != before.cols || after.rows != before.rows ||
                after.spacing != before.spacing || after.blockSource != before.blockSource ||
                after.updateMode != before.updateMode ||
                insert.count() != 2 || insert.entityAt(0) != oldGlyph || insert.entityAt(1) != oldSpline ||
                oldGlyph->count() != 1 || oldGlyph->entityAt(0) != oldLine ||
                insert.getMin() != low || insert.getMax() != high ||
                graphic.getSelection()->isEmpty() || graphic.getSelection()->first() != oldLine ||
                oldGlyph->getSelection()->isEmpty() || oldGlyph->getSelection()->first() != oldLine ||
                block->getSelection()->isEmpty() || block->getSelection()->first() != sourceSpline ||
                !oldLine->getFlag(RS2::FlagSelected) || !sourceSpline->getFlag(RS2::FlagSelected) ||
                RS_Spline::geometryFingerprint(sourceSpline->getData()) != sourceFingerprint) return 64;
        } else {
            if (threw) ++postcommitFailures;
            if (!insert.lastSourceEditSucceeded() || insert.getData().scaleFactor.x != 2.0 ||
                insert.getData().scaleFactor.y != 2.0 ||
                insert.count() != 2 || insert.entityAt(0) == oldGlyph || insert.entityAt(1) == oldSpline ||
                insert.getMin() != RS_Vector(0, 0) || insert.getMax() != RS_Vector(6, 8) ||
                !graphic.getSelection()->isEmpty() || block->getSelection()->isEmpty() ||
                block->getSelection()->first() != sourceSpline ||
                RS_Spline::geometryFingerprint(sourceSpline->getData()) != sourceFingerprint) return 65;
            if (!threw) {
                std::printf("insert_precommit_std_new_failures=%zu postcommit_std_new_failures=%zu allocations=%zu\n",
                            precommitFailures, postcommitFailures, allocations);
                return precommitFailures > 0 ? 0 : 66;
            }
        }
    }
    return 67;
}

int testRetiredDocumentFailures() {
    std::size_t provenFailures = 0;
    for (std::size_t injection = 1; injection < 256; ++injection) {
        RS_Graphic graphic; AtomicContainer target(&graphic);
        auto *old = new RetiredBlock(&target, RS_BlockData("retired", {0, 0}, false));
        auto *leaf = new RS_Line(old, RS_LineData({1, 2}, {3, 4})); old->addEntity(leaf);
        target.addEntity(old); target.forcedCalculateBorders();
        old->select(QList<RS_Entity*>{leaf}); graphic.getSelection()->add(leaf);
        std::vector<std::unique_ptr<RS_Entity>> input;
        input.push_back(std::make_unique<RS_Line>(nullptr, RS_LineData({100, 200}, {110, 220})));
        auto *incoming = input.front().get();
        blockDestroyed = false; failAt = injection; allocations = commitAllocations = 0;
        committed = false; armed = true; bool threw = false;
        try {
            auto notification = target.replaceRetiringDocument(std::move(input));
            armed = false;
            if (blockDestroyed || target.first() != incoming || !graphic.getSelection()->isEmpty() ||
                !old->getSelection()->isEmpty()) return 50;
            notification.notify();
        } catch (const std::bad_alloc &) { armed = false; threw = true; }
        if (threw) {
            ++provenFailures;
            if (blockDestroyed || target.first() != old || old->first() != leaf ||
                target.getMin() != RS_Vector(1, 2) || target.getMax() != RS_Vector(3, 4) ||
                graphic.getSelection()->isEmpty() || old->getSelection()->isEmpty() ||
                !leaf->getFlag(RS2::FlagSelected) || input.front().get() != incoming ||
                incoming->getParent() != nullptr) return 51;
        } else {
            std::printf("retired_document_precommit_std_new_failures=%zu allocations=%zu\n", provenFailures, allocations);
            return provenFailures > 0 && blockDestroyed ? 0 : 52;
        }
    }
    return 53;
}
int main(int argc,char **argv) {
    QCoreApplication application(argc,argv);
    QTemporaryDir settings;
    if (!settings.isValid()) return 40;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,settings.path());
    RS_Settings::init("LibreCAD","LibreCAD-tests");
    std::size_t provenFailures=0;
    for (std::size_t injection=1;injection<128;++injection) {
        RS_Graphic graphic;AtomicContainer target(&graphic);
        auto *old=new RetiredLine(&target,RS_LineData({1,2},{3,4}));target.addEntity(old);graphic.select(QList<RS_Entity*>{old});
        std::vector<std::unique_ptr<RS_Entity>> input;
        input.push_back(std::make_unique<RS_Line>(nullptr,RS_LineData({100,200},{110,220})));
        auto *incoming=input.front().get();
        failAt=injection;allocations=commitAllocations=0;committed=false;armed=true;
        bool threw=false;
        try {
            auto notification=target.replaceOwnedEntities(std::move(input));
            armed=false;notification.notify();
        } catch (const std::bad_alloc &) { armed=false;threw=true; }
        if (threw) {
            ++provenFailures;
            if (committed||target.first()!=old||target.getMin()!=RS_Vector(1,2)||target.getMax()!=RS_Vector(3,4)||
                !old->getFlag(RS2::FlagSelected)||graphic.getSelection()->isEmpty()||
                input.front().get()!=incoming||incoming->getParent()!=nullptr) return 10;
        } else {
            std::printf("precommit_std_new_failures=%zu successful_prepare_allocations=%zu postcommit_std_new=%zu\n",
                        provenFailures,allocations,commitAllocations);
            // This injects C++ new, not Qt's private malloc. Qt list reserve/
            // detach sites are additionally ordered before commit by inspection.
            if (!(provenFailures>0&&committed&&commitAllocations==0&&target.first()==incoming&&
                graphic.getSelection()->isEmpty())) return 20;
            const int retiredResult = testRetiredDocumentFailures();
            return retiredResult == 0 ? testInsertSourceEditFailures() : retiredResult;
        }
    }
    return 30;
}
