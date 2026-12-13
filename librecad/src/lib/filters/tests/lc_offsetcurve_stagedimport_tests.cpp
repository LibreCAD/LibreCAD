/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The staged import session: source capture and identity, limits, worker validation, partial reads and XREFs.

#include "lc_offsetcurve_hostilefile_fixture.h"

TEST_CASE("Staged offset import resolves a private drawing through the real helper",
          "[lc-offsetcurve][import-session][worker]") {
    Setup setup;
    for (const auto lane : lanes()) {
        CAPTURE(static_cast<int>(lane));
        lc::test::OutputDirectory directory("offset-staged-import");
        const auto input = directory.file(isDwg(lane) ? "input.dwg" : "input.dxf");
        writeInput(input, lane, f::raw(3));
        auto outcome = stagedImport(input, lane);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome.graphic); CHECK_FALSE(outcome.partial);
        CHECK(outcome.sourceStamp.valid); CHECK_FALSE(outcome.sourceUnverified);
        CHECK(outcome.admitted == 1); CHECK(outcome.downgraded == 0);
        CHECK(outcome.diagnostics.empty()); CHECK(outcome.suppressedDiagnostics == 0);
        auto* native = f::native(*outcome.graphic, 3); REQUIRE(native);
        CHECK(native->unknownOwnedFlags() == 0x40); CHECK(native->unknownOwnedTail().size() == 5);
        f::foreign(*native);
        RS_Graphic synchronous; REQUIRE(lc::test::importDrawing(synchronous, input, format(lane)));
        CHECK(outcome.graphic->getFormatType() == synchronous.getFormatType());
        auto* expected = f::native(synchronous, 3); REQUIRE(expected);
        CHECK(RS_Spline::geometryFingerprint(native->getData()) == RS_Spline::geometryFingerprint(expected->getData()));
        CHECK(f::tagsState(native->getDrwExtData()) == f::tagsState(expected->getDrwExtData()));
        CHECK(native->getPen(false) == expected->getPen(false));
        REQUIRE(native->getLayer(false)); REQUIRE(expected->getLayer(false));
        CHECK(native->getLayer(false)->getName() == expected->getLayer(false)->getName());
        CHECK(native->checkedWorldTolerance() == expected->checkedWorldTolerance());
    }
}

TEST_CASE("Staged offset import keeps ordinary fallback when cache validation refuses",
          "[lc-offsetcurve][import-session][worker][refusal]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-staged-refusal");
    const auto input = directory.file("input.dxf");
    auto raw = f::raw(3); raw.controllist[1]->x += 8;
    writeInput(input, Lane::Ascii, raw);
    auto outcome = stagedImport(input, Lane::Ascii);
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(outcome.admitted == 0); CHECK(outcome.downgraded == 1);
    REQUIRE(outcome.diagnostics.size() == 1);
    CHECK(outcome.diagnostics.front().kind == LC_OffsetImportDiagnostic::Kind::Validation);
    auto* entity = f::sole(*outcome.graphic); REQUIRE(entity);
    CHECK(entity->rtti() == RS2::EntitySpline); CHECK(dynamic_cast<LC_OffsetCurve*>(entity) == nullptr);
    CHECK(dynamic_cast<LC_OffsetImportPlaceholder*>(entity) == nullptr); f::foreign(*entity);
    const auto* fallback = dynamic_cast<const RS_Spline*>(entity); REQUIRE(fallback);
    const auto& saved = fallback->getData();
    CHECK(saved.degree == static_cast<std::size_t>(raw.degree));
    CHECK(saved.knotslist == raw.knotslist);
    REQUIRE(saved.controlPoints.size() == raw.controllist.size());
    for (std::size_t i = 0; i < raw.controllist.size(); ++i) {
        REQUIRE(raw.controllist[i]);
        CHECK(saved.controlPoints[i].x == raw.controllist[i]->x);
        CHECK(saved.controlPoints[i].y == raw.controllist[i]->y);
        CHECK(saved.controlPoints[i].z == raw.controllist[i]->z);
    }
}

TEST_CASE("Offset import preserves typed source XDATA when staging fails",
          "[lc-offsetcurve][import-session][typed-source][fallback]") {
    Setup setup;
    LC_OffsetCurveXData::Definition definition;
    definition.source = LC_OffsetSourceDefinition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    const auto tags = LC_OffsetCurveXData::forExport(f::foreignBefore(), definition);
    REQUIRE(tags);
    RS_Graphic graphic; graphic.initForNewDocument();
    auto expected = f::tagsState(*tags);
    SECTION("carrier metadata exceeds the clone allowance") {
        struct Filter final : RS_FilterDXFRW {
            void addSpline(const DRW_Spline* raw) override {
                auto spline = *raw;
                spline.reactorHandles.resize(4097, 1);
                RS_FilterDXFRW::addSpline(&spline);
            }
        } filter;
        lc::test::OutputDirectory directory("offset-staged-metadata");
        const auto path = directory.file("typed.dxf");
        writeInput(path, Lane::Binary18, f::raw(1, *tags));
        // The DXF codec exposes group 1004 as hex text on read.
        const auto decoded = f::readCodec(path);
        REQUIRE(decoded.splines.size() == 1);
        expected = f::tagsState(decoded.splines.front().extData);
        REQUIRE(filter.fileImport(graphic, QString::fromStdString(path.string()), format(Lane::Binary18)));
        CHECK(f::sole(graphic)->reactorHandles().size() == 4097);
    }
    SECTION("a detached carrier prevents validation of a caller-owned drawing") {
        auto carrier = std::make_shared<LC_OffsetImportPlaceholder::Carrier>();
        carrier->fallbackXData = *tags;
        RS_Spline spline{nullptr, RS_SplineData{}};
        auto* marker = new LC_OffsetImportPlaceholder(spline, carrier);
        graphic.addEntity(marker);
        marker->setParent(nullptr);
        const auto outcome = LC_OffsetImportSession::validateExistingGraphic(graphic, {});
        CHECK(outcome.status == LC_OffsetImportSession::Status::ResourceLimit);
        CHECK(outcome.downgraded == 1);
    }
    const auto* fallback = f::sole(graphic);
    CHECK(fallback->rtti() == RS2::EntitySpline);
    CHECK_FALSE(dynamic_cast<const LC_OffsetImportPlaceholder*>(fallback));
    CHECK(f::tagsState(fallback->getDrwExtData()) == expected);
}

TEST_CASE("Staged offset import reports malformed schema and raw carrier refusals",
          "[lc-offsetcurve][import-session][refusal]") {
    Setup setup;
    for (bool malformedSchema : {false, true}) {
        CAPTURE(malformedSchema); lc::test::OutputDirectory directory("offset-staged-malformed");
        const auto input = directory.file("input.dxf"); auto raw = f::raw(3);
        if (malformedSchema) { auto payload = f::owned(); f::append(payload, f::owned()); raw.extData = f::metadata(payload); }
        else raw.knotslist[1] = .125;
        writeInput(input, Lane::Ascii, raw);
        auto outcome = stagedImport(input, Lane::Ascii);
        REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
        CHECK(outcome.admitted == 0); CHECK(outcome.downgraded == 1);
        REQUIRE_FALSE(outcome.diagnostics.empty());
        const auto wanted = malformedSchema ? LC_OffsetImportDiagnostic::Kind::XData : LC_OffsetImportDiagnostic::Kind::Carrier;
        CHECK(std::any_of(outcome.diagnostics.begin(), outcome.diagnostics.end(),
            [&](const LC_OffsetImportDiagnostic& diagnostic) { return diagnostic.kind == wanted; }));
        auto* entity = f::sole(*outcome.graphic); REQUIRE(entity);
        CHECK(dynamic_cast<LC_OffsetImportPlaceholder*>(entity) == nullptr);
        const auto* fallback = dynamic_cast<const RS_Spline*>(entity); REQUIRE(fallback);
        const auto& saved = fallback->getData();
        CHECK(saved.degree == static_cast<std::size_t>(raw.degree));
        CHECK(saved.knotslist == raw.knotslist);
        REQUIRE(saved.controlPoints.size() == raw.controllist.size());
        for (std::size_t i = 0; i < raw.controllist.size(); ++i) {
            REQUIRE(raw.controllist[i]);
            CHECK(saved.controlPoints[i].x == raw.controllist[i]->x);
            CHECK(saved.controlPoints[i].y == raw.controllist[i]->y);
            CHECK(saved.controlPoints[i].z == raw.controllist[i]->z);
        }
    }
}

TEST_CASE("Staged offset import cancels without delivering a private drawing",
          "[lc-offsetcurve][import-session][lifetime][asan]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-cancel");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    bool delivered = false;
    {
        LC_OffsetImportSession session;
        REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
            RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome) { delivered = true; }));
        REQUIRE(session.busy()); session.cancel(); CHECK_FALSE(session.busy());
    }
    QElapsedTimer elapsed; elapsed.start();
    while (elapsed.elapsed() < 100) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    CHECK_FALSE(delivered);
}

TEST_CASE("Staged offset source capture yields cancels and detects changes",
          "[lc-offsetcurve][import-session][snapshot]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-snapshot");
    const auto path = directory.file("input.dxf");
    f::put(path, f::ascii(f::raw(3)) + std::string(600000, '\n'));
    const int scenario = GENERATE(0, 1, 2, 3); CAPTURE(scenario);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    bool hookCalled = false, heartbeat = false;
    LC_OffsetImportSessionTestAccess::afterSnapshotChunk(session, [&] {
        hookCalled = true;
        if (scenario == 0) QTimer::singleShot(0, [&] { heartbeat = true; });
        else if (scenario == 1) session.cancel();
        else if (scenario == 2) {
            QFile file(QString::fromStdString(path.string())); REQUIRE(file.open(QIODevice::Append));
            REQUIRE(file.write("changed", 7) == 7); file.close();
        } else {
            std::filesystem::rename(path, directory.file("original.dxf"));
            f::put(path, "0\nEOF\n");
        }
    });
    REQUIRE(session.start(QString::fromStdString(path.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!hookCalled || session.busy()) {
        REQUIRE(elapsed.elapsed() < 35000);
        QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    REQUIRE(hookCalled);
    if (scenario == 0) {
        REQUIRE(outcome); CHECK(heartbeat); REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete);
        REQUIRE(outcome->graphic); CHECK(f::native(*outcome->graphic, 3) != nullptr);
    }
    else if (scenario == 1) {
        CHECK_FALSE(outcome);
        auto retry = stagedImport(path, Lane::Ascii);
        REQUIRE(retry.status == LC_OffsetImportSession::Status::Complete); REQUIRE(retry.graphic);
        CHECK(f::native(*retry.graphic, 3) != nullptr);
    }
    else {
        REQUIRE(outcome); CHECK(outcome->status == LC_OffsetImportSession::Status::SourceChanged);
        CHECK_FALSE(outcome->graphic);
    }
}

#ifdef Q_OS_WIN
TEST_CASE("Windows staged source identity binds its open handle",
          "[lc-offsetcurve][import-session][snapshot][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-win-identity");
    const auto path = directory.file("input.dxf"); writeInput(path, Lane::Ascii, f::raw(3));
    const auto stamp = LC_OffsetImportSourceStamp::capture(QString::fromStdString(path.string()));
    REQUIRE(stamp.valid); REQUIRE(stamp.native.valid);
    QFile file(QString::fromStdString(path.string())); REQUIRE(file.open(QIODevice::ReadOnly));
    REQUIRE(stamp.matchesDescriptor(file.handle()));
    {
        QFile writer(QString::fromStdString(path.string())); REQUIRE(writer.open(QIODevice::Append));
        REQUIRE(writer.write("X", 1) == 1); REQUIRE(writer.flush());
    }
    CHECK_FALSE(stamp.matchesDescriptor(file.handle()));
    CHECK_FALSE(stamp.matches(QString::fromStdString(path.string())));
}

TEST_CASE("Windows staged source replacement before open is refused",
          "[lc-offsetcurve][import-session][snapshot][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-win-swap");
    const auto path = directory.file("input.dxf"), previous = directory.file("previous.dxf");
    writeInput(path, Lane::Ascii, f::raw(3));
    const auto original = lc::test::fileBytes(path);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    bool parsed = false;
    LC_OffsetImportSessionTestAccess::beforeSourceOpen(session, [&] {
        std::filesystem::rename(path, previous); f::put(path, original);
    });
    LC_OffsetImportSessionTestAccess::afterRead(session, [&] { parsed = true; });
    REQUIRE(session.start(QString::fromStdString(path.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); }
    CHECK(outcome->status == LC_OffsetImportSession::Status::SourceChanged);
    CHECK_FALSE(outcome->graphic); CHECK_FALSE(parsed);
}

#endif
#ifdef Q_OS_UNIX
TEST_CASE("Staged source identity binds path and open descriptor",
          "[lc-offsetcurve][import-session][snapshot][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-identity");
    const auto path = directory.file("input.dxf"); writeInput(path, Lane::Ascii, f::raw(3));
    const auto symlink = directory.file("symlink.dxf"), hardlink = directory.file("hardlink.dxf");
    std::filesystem::create_symlink(path, symlink);
    std::filesystem::create_hard_link(path, hardlink);
    for (const auto& linked : {path, symlink, hardlink}) {
        CAPTURE(linked.string());
        const auto stamp = LC_OffsetImportSourceStamp::capture(QString::fromStdString(linked.string()));
        REQUIRE(stamp.valid); REQUIRE(stamp.native.valid);
        QFile opened(QString::fromStdString(linked.string())); REQUIRE(opened.open(QIODevice::ReadOnly));
        CHECK(stamp.matchesDescriptor(opened.handle())); CHECK(stamp.matches(QString::fromStdString(linked.string())));
    }
    const auto stamp = LC_OffsetImportSourceStamp::capture(QString::fromStdString(path.string()));
    QFile opened(QString::fromStdString(path.string())); REQUIRE(opened.open(QIODevice::ReadOnly));
    REQUIRE(stamp.matchesDescriptor(opened.handle()));
    QFile modified(QString::fromStdString(path.string())); REQUIRE(modified.open(QIODevice::Append));
    REQUIRE(modified.write("x", 1) == 1); modified.close();
    CHECK_FALSE(stamp.matchesDescriptor(opened.handle())); CHECK_FALSE(stamp.matches(QString::fromStdString(path.string())));
}

TEST_CASE("Staged source swap before open refuses before parsing",
          "[lc-offsetcurve][import-session][snapshot][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-open-swap");
    const auto path = directory.file("input.dxf"), previous = directory.file("previous.dxf");
    writeInput(path, Lane::Ascii, f::raw(3));
    const auto original = lc::test::fileBytes(path);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    bool parsed = false;
    LC_OffsetImportSessionTestAccess::beforeSourceOpen(session, [&] {
        std::filesystem::rename(path, previous); f::put(path, original);
    });
    LC_OffsetImportSessionTestAccess::afterRead(session, [&] { parsed = true; });
    REQUIRE(session.start(QString::fromStdString(path.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); }
    CHECK(outcome->status == LC_OffsetImportSession::Status::SourceChanged);
    CHECK_FALSE(outcome->graphic); CHECK_FALSE(parsed);
}

#endif
#ifdef Q_OS_UNIX
#if defined(Q_OS_DARWIN) || defined(Q_OS_LINUX)
TEST_CASE("Staged source descriptor detects a same-size rewrite with restored mtime",
          "[lc-offsetcurve][import-session][snapshot][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-rewrite");
    const auto path = directory.file("input.dxf"); writeInput(path, Lane::Ascii, f::raw(3));
    const auto stamp = LC_OffsetImportSourceStamp::capture(QString::fromStdString(path.string()));
    REQUIRE(stamp.native.valid);
    QFile file(QString::fromStdString(path.string())); REQUIRE(file.open(QIODevice::ReadWrite));
    REQUIRE(stamp.matchesDescriptor(file.handle()));
    struct stat before{}; REQUIRE(::fstat(file.handle(), &before) == 0);
    REQUIRE(file.write("X", 1) == 1); REQUIRE(file.flush());
#if defined(Q_OS_DARWIN)
    const timespec times[] = {before.st_atimespec, before.st_mtimespec};
#else
    const timespec times[] = {before.st_atim, before.st_mtim};
#endif
    REQUIRE(::futimens(file.handle(), times) == 0);
    struct stat after{}; REQUIRE(::fstat(file.handle(), &after) == 0);
    CHECK(after.st_size == before.st_size);
    const auto current = LC_OffsetImportSourceStamp::capture(QString::fromStdString(path.string()));
    CHECK(current.native.modifiedSeconds == stamp.native.modifiedSeconds);
    CHECK(current.native.modifiedNanos == stamp.native.modifiedNanos);
    CHECK_FALSE(stamp.matchesDescriptor(file.handle())); CHECK_FALSE(stamp.matches(QString::fromStdString(path.string())));
}

#endif
#endif
#ifdef Q_OS_UNIX
TEST_CASE("Staged offset import reads a file over the snapshot limit directly",
          "[lc-offsetcurve][import-session][snapshot][limit]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-direct-large");
    const auto path = directory.file("large.dxf"); writeInput(path, Lane::Ascii, f::raw(3));
    REQUIRE(::truncate(path.c_str(), 256LL * 1024 * 1024 + 1) == 0);
    auto outcome = stagedImport(path, Lane::Ascii);
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(outcome.admitted == 1); CHECK(outcome.downgraded == 0);
    CHECK(f::native(*outcome.graphic, 3) != nullptr);
}

TEST_CASE("Staged offset import reads the verified large drawing when its symlink is retargeted",
          "[lc-offsetcurve][import-session][snapshot][limit][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-direct-link");
    const auto path = directory.file("large.dxf"), other = directory.file("other.dxf");
    writeInput(path, Lane::Ascii, f::raw(3)); writeInput(other, Lane::Ascii, f::raw(1));
    REQUIRE(::truncate(path.c_str(), 256LL * 1024 * 1024 + 1) == 0);
    const auto link = directory.file("link.dxf");
    const auto retarget = [&](const auto& target) {
        std::filesystem::remove(link);
        std::filesystem::create_symlink(target, link);
    };
    retarget(path);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    LC_OffsetImportSessionTestAccess::beforeSourceOpen(session, [&] {
        QTimer::singleShot(0, &session, [&] { retarget(other); });
    });
    LC_OffsetImportSessionTestAccess::afterRead(session, [&] {
        CHECK(std::filesystem::equivalent(link, other));
        retarget(path);
    });
    REQUIRE(session.start(QString::fromStdString(link.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared, false, [&](auto result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); }
    REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
    CHECK(f::native(*outcome->graphic, 3) != nullptr);
}

TEST_CASE("Staged offset import refuses a file over the snapshot limit that changes while it is read",
          "[lc-offsetcurve][import-session][snapshot][limit][identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-direct-large-change");
    const auto path = directory.file("large.dxf"); writeInput(path, Lane::Ascii, f::raw(3));
    REQUIRE(::truncate(path.c_str(), 256LL * 1024 * 1024 + 1) == 0);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    LC_OffsetImportSessionTestAccess::afterRead(session, [&] {
        QFile file(QString::fromStdString(path.string())); REQUIRE(file.open(QIODevice::ReadWrite));
        REQUIRE(file.seek(200LL * 1024 * 1024)); REQUIRE(file.write("x", 1) == 1);
    });
    REQUIRE(session.start(QString::fromStdString(path.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); }
    CHECK(outcome->status == LC_OffsetImportSession::Status::SourceChanged);
    CHECK_FALSE(outcome->graphic);
}

#endif
TEST_CASE("Staged offset import handles a killed helper without exposing its carrier",
          "[lc-offsetcurve][import-session][worker][fault]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-worker-fault");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    LC_OffsetImportSession session; bool started = false;
    LC_OffsetWorkerClientTestAccess::onStarted(LC_OffsetImportSessionTestAccess::worker(session),
        [&](QProcess& process) { started = process.processId() > 0; process.kill(); });
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(started); REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
    CHECK(outcome->admitted == 0); CHECK(outcome->downgraded == 1);
    REQUIRE(outcome->diagnostics.size() == 1);
    CHECK(outcome->diagnostics.front().kind == LC_OffsetImportDiagnostic::Kind::Worker);
    auto* entity = f::sole(*outcome->graphic); REQUIRE(entity);
    CHECK(entity->rtti() == RS2::EntitySpline); CHECK(dynamic_cast<LC_OffsetImportPlaceholder*>(entity) == nullptr);
}

TEST_CASE("Staged offset import validates carriers in batches, one helper process each",
          "[lc-offsetcurve][import-session][worker][batch]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-worker-batch");
    const auto input = directory.file("input.dxf"); writeCarriers(input, 40);
    int starts = 0;
    const auto outcome = importCounting(input, starts);
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(outcome.admitted == 40); CHECK(outcome.downgraded == 0); CHECK(outcome.diagnostics.empty());
    CHECK(starts == 2); // 32 carriers, then 8
    CHECK(outcome.graphic->count() == 40);
    for (auto* entity : *outcome.graphic) CHECK(entity->rtti() == RS2::EntityOffsetCurve);
}

TEST_CASE("Staged offset import sends a failed batch again one carrier at a time",
          "[lc-offsetcurve][import-session][worker][batch][fault]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-worker-batch-fault");
    const auto input = directory.file("input.dxf"); writeCarriers(input, 3);
    int starts = 0;
    const auto outcome = importCounting(input, starts, [](QProcess& process, int start) { if (start == 1) process.kill(); });
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(starts == 4); // the killed batch, then each carrier alone
    CHECK(outcome.admitted == 3); CHECK(outcome.downgraded == 0); CHECK(outcome.diagnostics.empty());
}

TEST_CASE("Direct offset import validates carriers without running the caller's queued events",
          "[lc-offsetcurve][import-session][worker][batch][reentrancy]") {
    Setup setup; lc::test::OutputDirectory directory("offset-direct-worker-batch");
    const auto input = directory.file("input.dxf"); writeCarriers(input, 40);
    bool timerRan = false;
    QTimer::singleShot(0, [&] { timerRan = true; });
    QPointer<QObject> deferred = new QObject; deferred->deleteLater();
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileImport(graphic, QString::fromStdString(input.string()), RS2::FormatDXFRW2018));
    CHECK_FALSE(timerRan); CHECK(deferred);
    CHECK(graphic.count() == 40);
    for (auto* entity : graphic) CHECK(entity->rtti() == RS2::EntityOffsetCurve);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    CHECK(timerRan); CHECK_FALSE(deferred);
}

TEST_CASE("Staged offset import bounds its aggregate carrier allowance",
          "[lc-offsetcurve][import-session][quota]") {
    LC_OffsetImportBudget budget; RS_SplineData cache;
    LC_OffsetCurveXData::Definition definition;
    for (std::size_t i = 0; i < LC_OffsetImportBudget::MaximumCarriers; ++i) REQUIRE(budget.admit(cache, definition, 0));
    CHECK_FALSE(budget.admit(cache, definition, 0)); CHECK(budget.refused == 1);
    LC_OffsetImportBudget bytes; cache.controlPoints.resize(LC_OffsetImportBudget::MaximumBytes / (3 * sizeof(RS_Vector)) + 1);
    CHECK_FALSE(bytes.admit(cache, definition, 0)); CHECK(bytes.carriers == 0); CHECK(bytes.refused == 1);
    LC_OffsetImportBudget metadata; RS_SplineData small;
    CHECK_FALSE(metadata.admit(small, definition, LC_OffsetImportBudget::MaximumBytes / sizeof(std::shared_ptr<DRW_Variant>)));
    for (unsigned i = 0; i < 40; ++i) metadata.report(LC_OffsetImportDiagnostic::Kind::Carrier, int(i), i);
    CHECK(metadata.diagnostics.size() == 32); CHECK(metadata.suppressedDiagnostics == 9);
}

TEST_CASE("Staged offset import cancellation after helper start suppresses delivery",
          "[lc-offsetcurve][import-session][worker][lifetime][asan]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-active-cancel");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    LC_OffsetImportSession session; bool started = false, delivered = false;
    auto& worker = LC_OffsetImportSessionTestAccess::worker(session);
    LC_OffsetWorkerClientTestAccess::onStarted(worker, [&](QProcess& process) { started = process.processId() > 0; session.cancel(); });
    REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome) { delivered = true; }));
    QElapsedTimer elapsed; elapsed.start();
    while (!started || worker.busy()) {
        REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    CHECK_FALSE(session.busy()); CHECK_FALSE(delivered); CHECK_FALSE(LC_OffsetWorkerClientTestAccess::hasStartHook(worker));
    std::optional<LC_OffsetImportSession::Outcome> retry;
    REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) { retry.emplace(std::move(result)); }));
    elapsed.restart();
    while (!retry) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(retry->status == LC_OffsetImportSession::Status::Complete); REQUIRE(retry->graphic);
    CHECK(retry->admitted == 1); CHECK_FALSE(delivered);
}

TEST_CASE("Staged offset import requires explicit partial-read acceptance",
          "[lc-offsetcurve][import-session][partial]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-partial");
    const auto input = directory.file("input.dxf");
    auto text = f::ascii(f::raw(3));
    const auto end = text.rfind("0\nENDSEC\n0\nEOF\n"); REQUIRE(end != std::string::npos);
    text.replace(end, std::string::npos, "0\nLINE\n8\n0\n10\n0.0\n"); f::put(input, text);
    auto refused = stagedImport(input, Lane::Ascii);
    CHECK(refused.status == LC_OffsetImportSession::Status::ReadFailed); CHECK_FALSE(refused.graphic);
    auto accepted = stagedImport(input, Lane::Ascii, true);
    REQUIRE(accepted.status == LC_OffsetImportSession::Status::Complete); REQUIRE(accepted.graphic);
    CHECK(accepted.partial); CHECK(accepted.admitted == 1); CHECK(accepted.downgraded == 0);
    CHECK(accepted.graphic->getFormatType() == RS2::FormatUnknown);
    CHECK(f::native(*accepted.graphic, 3) != nullptr);
}

TEST_CASE("Staged offset import asks for partial-read acceptance without reparsing",
          "[lc-offsetcurve][import-session][partial][lifetime]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-decision");
    const auto input = directory.file("input.dxf");
    auto text = f::ascii(f::raw(3));
    const auto end = text.rfind("0\nENDSEC\n0\nEOF\n"); REQUIRE(end != std::string::npos);
    text.replace(end, std::string::npos, "0\nLINE\n8\n0\n10\n0.0\n"); f::put(input, text);
    auto session = std::make_unique<LC_OffsetImportSession>();
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    bool asked = false;
    bool accept = false, cancel = false, destroy = false;
    SECTION("accept") { accept = true; }
    SECTION("reject") {}
    SECTION("cancel during decision") { cancel = true; }
    SECTION("destroy during decision") { destroy = true; }
    REQUIRE(session->start(QString::fromStdString(input.string()), format(Lane::Ascii), RS2::DxfTextEncoding::Declared,
        [&](bool hasEntities, const QString&) {
            asked = true; CHECK(hasEntities);
            if (accept) CHECK(std::filesystem::remove(input));
            if (cancel) session->cancel();
            if (destroy) session.reset();
            return accept;
        }, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!asked || (!cancel && !destroy && !outcome)) {
        REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    if (cancel || destroy) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        CHECK_FALSE(outcome); if (session) CHECK_FALSE(session->busy());
    } else if (accept) {
        REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
        CHECK(outcome->partial); CHECK(outcome->graphic->getFormatType() == RS2::FormatUnknown);
        CHECK(outcome->sourceUnverified);
        CHECK(f::native(*outcome->graphic, 3) != nullptr);
    } else {
        CHECK(outcome->status == LC_OffsetImportSession::Status::ReadFailed); CHECK_FALSE(outcome->graphic);
    }
}

TEST_CASE("Hatch pattern import rejects partial DXF and keeps ordinary native display cache",
          "[lc-offsetcurve][hatch-pattern][hostile]") {
    Setup setup;
    lc::test::OutputDirectory directory("offset-pattern-import");
    const auto complete = f::ascii(f::raw(3));

    const auto validPath = directory.file("valid.dxf");
    f::put(validPath, complete);
    RS_Graphic drawing;
    REQUIRE(lc::test::importDrawing(drawing, validPath, RS2::FormatDXFRW2018));
    REQUIRE(f::native(drawing, 3));

    RS_Pattern valid(lc::test::toQString(validPath));
    REQUIRE(valid.loadPattern());
    CHECK_FALSE(valid.empty());
    bool keptSpline = false;
    for (const auto* entity : valid) {
        REQUIRE(entity);
        CHECK((entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntityArc ||
               entity->rtti() == RS2::EntityEllipse || entity->rtti() == RS2::EntitySpline));
        if (entity->rtti() == RS2::EntitySpline) {
            keptSpline = true;
            CHECK(dynamic_cast<const LC_OffsetCurve*>(entity) == nullptr);
            CHECK(f::markerCount(entity->getDrwExtData()) == 0);
        }
    }
    CHECK(keptSpline);

    auto partialBytes = complete;
    const auto end = partialBytes.rfind("0\nENDSEC\n0\nEOF\n");
    REQUIRE(end != std::string::npos);
    partialBytes.replace(end, std::string::npos, "0\nLINE\n8\n0\n10\n0.0\n");
    const auto partialPath = directory.file("partial.dxf");
    f::put(partialPath, partialBytes);
    RS_Pattern partial(lc::test::toQString(partialPath));
    CHECK_FALSE(partial.loadPattern());
    CHECK(partial.empty());
}

TEST_CASE("Staged offset import waits for a one-shot asynchronous partial decision",
          "[lc-offsetcurve][import-session][partial][lifetime][async]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-async-decision");
    const auto input = directory.file("input.dxf");
    auto text = f::ascii(f::raw(3));
    const auto end = text.rfind("0\nENDSEC\n0\nEOF\n"); REQUIRE(end != std::string::npos);
    text.replace(end, std::string::npos, "0\nLINE\n8\n0\n10\n0.0\n"); f::put(input, text);
    auto session = std::make_unique<LC_OffsetImportSession>();
    LC_OffsetImportSession::PartialReply reply;
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    int deliveries = 0, ticks = 0;
    REQUIRE(session->startWithDecision(QString::fromStdString(input.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared,
        [&](bool hasEntities, const QString&, LC_OffsetImportSession::PartialReply decide) {
            CHECK(hasEntities); reply = std::move(decide);
        }, [&](LC_OffsetImportSession::Outcome result) { ++deliveries; outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!reply) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); }
    REQUIRE(session->busy()); CHECK_FALSE(outcome);
    QTimer::singleShot(0, [&] { ++ticks; });
    QCoreApplication::processEvents(QEventLoop::AllEvents); CHECK(ticks == 1); CHECK_FALSE(outcome);
    SECTION("accept once without reparsing") {
        REQUIRE(std::filesystem::remove(input)); reply(true); reply(false);
        while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
        CHECK(outcome->graphic->getFormatType() == RS2::FormatUnknown);
        CHECK(f::native(*outcome->graphic, 3) != nullptr); CHECK(deliveries == 1);
    }
    SECTION("reject once") {
        reply(false); reply(true); REQUIRE(outcome);
        CHECK(outcome->status == LC_OffsetImportSession::Status::ReadFailed); CHECK_FALSE(outcome->graphic);
        CHECK(deliveries == 1);
    }
    SECTION("cancel then reply") {
        session->cancel(); reply(true); QCoreApplication::processEvents(QEventLoop::AllEvents);
        CHECK_FALSE(session->busy()); CHECK_FALSE(outcome); CHECK(deliveries == 0);
    }
    SECTION("stale reply cannot affect a new import") {
        session->cancel();
        REQUIRE(session->start(QString::fromStdString(input.string()), format(Lane::Ascii),
            RS2::DxfTextEncoding::Declared, true,
            [&](LC_OffsetImportSession::Outcome result) { ++deliveries; outcome.emplace(std::move(result)); }));
        reply(false);
        while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
        CHECK(f::native(*outcome->graphic, 3) != nullptr); CHECK(deliveries == 1);
    }
    SECTION("destroy then reply") {
        session.reset(); reply(true); QCoreApplication::processEvents(QEventLoop::AllEvents);
        CHECK_FALSE(outcome); CHECK(deliveries == 0);
    }
}

TEST_CASE("A partial decision callback cannot revoke its own accepted reply by throwing",
          "[lc-offsetcurve][import-session][partial][async]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-decision-throw");
    const auto input = directory.file("input.dxf"); auto text = f::ascii(f::raw(3));
    const auto end = text.rfind("0\nENDSEC\n0\nEOF\n"); REQUIRE(end != std::string::npos);
    text.replace(end, std::string::npos, "0\nLINE\n8\n0\n10\n0.0\n"); f::put(input, text);
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.startWithDecision(QString::fromStdString(input.string()), format(Lane::Ascii),
        RS2::DxfTextEncoding::Declared,
        [](bool, const QString&, LC_OffsetImportSession::PartialReply reply) {
            reply(true); throw std::runtime_error("after reply");
        }, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 35000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
    CHECK(f::native(*outcome->graphic, 3) != nullptr);
}

TEST_CASE("Staged offset import refuses formats outside its DXF and DWG contract",
          "[lc-offsetcurve][import-session][refusal]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-format");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    LC_OffsetImportSession session; std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatSHP,
        RS2::DxfTextEncoding::Declared, true, [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    CHECK(outcome->status == LC_OffsetImportSession::Status::ReadFailed); CHECK_FALSE(outcome->graphic);
    CHECK_FALSE(outcome->error.isEmpty()); CHECK_FALSE(outcome->partial);
}

TEST_CASE("Staged offset import follows XREF clones into the host block",
          "[lc-offsetcurve][import-session][xref][worker]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-xref");
    const auto external = directory.file("external.dxf"), host = directory.file("host.dxf");
    writeInput(external, Lane::Ascii, f::raw(3));
    auto prefix = f::ascii(f::raw(3));
    const auto entities = prefix.find("0\nSECTION\n2\nENTITIES\n"); REQUIRE(entities != std::string::npos);
    prefix.resize(entities);
    f::put(host, prefix + "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n5\nB1\n8\n0\n2\nREF\n70\n4\n1\nexternal.dxf\n"
        "10\n0\n20\n0\n30\n0\n0\nENDBLK\n5\nB2\n8\n0\n0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n0\nINSERT\n5\nB3\n8\n0\n2\nREF\n10\n0\n20\n0\n30\n0\n"
        "0\nENDSEC\n0\nEOF\n");
    auto outcome = stagedImport(host, Lane::Ascii);
    INFO(outcome.error.toStdString());
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(outcome.admitted == 1); CHECK(outcome.downgraded == 0);
    auto* block = outcome.graphic->findBlock("REF"); REQUIRE(block); REQUIRE(block->count() == 1);
    auto* native = dynamic_cast<LC_OffsetCurve*>(block->entityAt(0)); REQUIRE(native);
    CHECK(native->hasEditableDefinition()); CHECK(native->getParent() == block);
    REQUIRE(native->getLayer(false)); CHECK(native->getLayer(false)->getName() == "REF|FixtureOffsets");
    auto* insert = outcome.graphic->entityAt(0); REQUIRE(insert); REQUIRE(insert->isContainer());
    CHECK(static_cast<RS_EntityContainer*>(insert)->count() > 0);
}

TEST_CASE("Staged XREF parsing uses captured bytes and refuses a changed dependency",
          "[lc-offsetcurve][import-session][xref][snapshot]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-xref-snapshot");
    const auto external = directory.file("external.dxf"), host = directory.file("host.dxf");
    writeInput(external, Lane::Ascii, f::raw(3));
    writeXrefHost(host, {{"REF", "external.dxf"}});

    LC_OffsetImportSession session;
    LC_OffsetImportSessionTestAccess::afterXrefSnapshot(session, [&] {
        f::put(external, "0\nEOF\n");
    });
    bool parsedCapturedXref = false;
    LC_OffsetImportSessionTestAccess::afterSnapshotParse(session, [&](RS_Graphic& graphic) {
        const auto* block = graphic.findBlock("REF");
        parsedCapturedXref = block && block->count() == 1 &&
            dynamic_cast<const LC_OffsetImportPlaceholder*>(block->entityAt(0));
    });
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(host.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false,
        [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) {
        REQUIRE(elapsed.elapsed() < 10000);
        QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    CHECK(parsedCapturedXref);
    CHECK(outcome->status == LC_OffsetImportSession::Status::SourceChanged);
    CHECK_FALSE(outcome->graphic);
}

TEST_CASE("Staged XREF admission fails closed for missing and oversized dependencies",
          "[lc-offsetcurve][import-session][xref][snapshot][limit]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-xref-admission");
    const auto host = directory.file("host.dxf");
    const auto run = [&](const std::filesystem::path& source) {
        LC_OffsetImportSession session;
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        REQUIRE(session.start(QString::fromStdString(source.string()), RS2::FormatDXFRW2018,
            RS2::DxfTextEncoding::Declared, false,
            [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
        QElapsedTimer elapsed; elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < 10000);
            QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
        }
        return std::move(*outcome);
    };

    SECTION("missing dependency") {
        writeXrefHost(host, {{"MISSING", "not-present.dxf"}});
        const auto outcome = run(host);
        CHECK(outcome.status == LC_OffsetImportSession::Status::ReadFailed);
        CHECK_FALSE(outcome.graphic);
    }
    SECTION("dependency exceeds the aggregate byte budget") {
        const auto external = directory.file("oversized.dxf");
        QFile sparse(QString::fromStdString(external.string()));
        REQUIRE(sparse.open(QIODevice::WriteOnly));
        REQUIRE(sparse.resize(qint64{256} * 1024 * 1024));
        sparse.close();
        writeXrefHost(host, {{"OVERSIZED", "oversized.dxf"}});
        const auto outcome = run(host);
        CHECK(outcome.status == LC_OffsetImportSession::Status::ResourceLimit);
        CHECK_FALSE(outcome.graphic);
    }
}

TEST_CASE("Staged XREF snapshots parse DWG dependencies from captured bytes",
          "[lc-offsetcurve][import-session][xref][dwg]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-dwg-xref-snapshot");
    const auto external = directory.file("external.dwg"), host = directory.file("host.dxf");
    writeInput(external, Lane::Eed18, f::raw(3));
    writeXrefHost(host, {{"DWG_REF", "external.dwg"}});
    const auto outcome = stagedImport(host, Lane::Ascii);
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete);
    REQUIRE(outcome.graphic);
    const auto* block = outcome.graphic->findBlock("DWG_REF");
    REQUIRE(block);
    REQUIRE(block->count() == 1);
    CHECK(dynamic_cast<const LC_OffsetCurve*>(block->entityAt(0)) != nullptr);
}

TEST_CASE("Staged XREF snapshots deduplicate paths and cap distinct dependencies",
          "[lc-offsetcurve][import-session][xref][snapshot][limit]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-xref-bounds");
    SECTION("repeated references share one captured byte buffer") {
        const auto external = directory.file("external.dxf"), host = directory.file("host.dxf");
        writeInput(external, Lane::Ascii, f::raw(3));
        writeXrefHost(host, {{"REF1", "external.dxf"}, {"REF2", "external.dxf"}});
        LC_OffsetImportSession session; std::size_t captures = 0;
        LC_OffsetImportSessionTestAccess::afterXrefSnapshot(session, [&] { ++captures; });
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        REQUIRE(session.start(QString::fromStdString(host.string()), RS2::FormatDXFRW2018,
            RS2::DxfTextEncoding::Declared, false,
            [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
        QElapsedTimer elapsed; elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < 35000);
            QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
        }
        REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
        CHECK(captures == 1);
        for (const auto* name : {"REF1", "REF2"}) {
            const auto* block = outcome->graphic->findBlock(name); REQUIRE(block); REQUIRE(block->count() == 1);
            CHECK(dynamic_cast<const LC_OffsetCurve*>(block->entityAt(0)) != nullptr);
        }
    }
    SECTION("the sixty-fifth distinct dependency is rejected before publication") {
        std::vector<std::pair<std::string, std::string>> refs;
        refs.reserve(65);
        for (std::size_t i = 0; i < 65; ++i) {
            const auto name = "external-" + std::to_string(i) + ".dxf";
            writeInput(directory.file(name), Lane::Ascii, f::raw(3));
            refs.emplace_back("REF" + std::to_string(i), name);
        }
        const auto host = directory.file("host.dxf"); writeXrefHost(host, refs);
        LC_OffsetImportSession session; std::size_t captures = 0;
        LC_OffsetImportSessionTestAccess::afterXrefSnapshot(session, [&] { ++captures; });
        std::optional<LC_OffsetImportSession::Outcome> outcome;
        REQUIRE(session.start(QString::fromStdString(host.string()), RS2::FormatDXFRW2018,
            RS2::DxfTextEncoding::Declared, false,
            [&](LC_OffsetImportSession::Outcome result) { outcome.emplace(std::move(result)); }));
        QElapsedTimer elapsed; elapsed.start();
        while (!outcome) {
            REQUIRE(elapsed.elapsed() < 15000);
            QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
        }
        CHECK(outcome->status == LC_OffsetImportSession::Status::ResourceLimit);
        CHECK_FALSE(outcome->graphic); CHECK(captures == 64);
    }
}

TEST_CASE("Offset filter imports DXF and DWG streams using a logical source path",
          "[lc-offsetcurve][import-session][stream]") {
    Setup setup; lc::test::OutputDirectory directory("offset-filter-stream");
    unsigned index = 0;
    for (const auto lane : lanes()) {
        CAPTURE(static_cast<int>(lane));
        const std::string stem = std::to_string(index++);
        const auto source = directory.file(stem + (isDwg(lane) ? "-source.dwg" : "-source.dxf"));
        const auto logical = directory.file(stem + (isDwg(lane) ? "-logical.dwg" : "-logical.dxf"));
        writeInput(source, lane, f::raw(3));
        const auto bytes = lc::test::fileBytes(source); REQUIRE_FALSE(bytes.empty());
        CHECK_FALSE(std::filesystem::exists(logical));
        const std::string prefix("prefix\0", 7);
        std::istringstream input(prefix + bytes, std::ios::in | std::ios::binary);
        input.seekg(static_cast<std::streamoff>(prefix.size())); REQUIRE(input.good());
        RS_Graphic graphic; graphic.initForNewDocument(); RS_FilterDXFRW filter;
        REQUIRE(filter.fileImportStream(graphic, QString::fromStdString(logical.string()), format(lane), input));
        CHECK(f::native(graphic, 3) != nullptr);
    }
}

TEST_CASE("Offset filter resolves stream XREFs relative to the logical host path",
          "[lc-offsetcurve][import-session][stream][xref]") {
    Setup setup; lc::test::OutputDirectory directory("offset-filter-stream-xref");
    const auto external = directory.file("external.dxf"), logical = directory.file("unwritten-host.dxf");
    writeInput(external, Lane::Ascii, f::raw(3));
    auto text = f::ascii(f::raw(3));
    const auto entities = text.find("0\nSECTION\n2\nENTITIES\n"); REQUIRE(entities != std::string::npos);
    text.resize(entities);
    text += "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n5\nB1\n8\n0\n2\nREF\n70\n4\n1\nexternal.dxf\n"
        "10\n0\n20\n0\n30\n0\n0\nENDBLK\n5\nB2\n8\n0\n0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n0\nINSERT\n5\nB3\n8\n0\n2\nREF\n10\n0\n20\n0\n30\n0\n"
        "0\nENDSEC\n0\nEOF\n";
    CHECK_FALSE(std::filesystem::exists(logical));
    std::istringstream input(text, std::ios::in | std::ios::binary);
    RS_Graphic graphic; graphic.initForNewDocument(); RS_FilterDXFRW filter;
    REQUIRE(filter.fileImportStream(graphic, QString::fromStdString(logical.string()), RS2::FormatDXFRW2018, input));
    auto* block = graphic.findBlock("REF"); REQUIRE(block); REQUIRE(block->count() == 1);
    auto* native = dynamic_cast<LC_OffsetCurve*>(block->entityAt(0)); REQUIRE(native);
    CHECK(native->hasEditableDefinition()); CHECK(native->getParent() == block);
    REQUIRE(native->getLayer(false)); CHECK(native->getLayer(false)->getName() == "REF|FixtureOffsets");
}

TEST_CASE("Staged offset import preserves carrier order around ordinary entities",
          "[lc-offsetcurve][import-session][worker][order]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-order");
    const auto input = directory.file("input.dxf");
    auto text = f::ascii(f::raw(3));
    const auto first = text.find("0\nSPLINE\n"); const auto end = text.rfind("0\nENDSEC\n0\nEOF\n");
    REQUIRE(first != std::string::npos); REQUIRE(end != std::string::npos); REQUIRE(end > first);
    auto second = text.substr(first, end - first);
    const auto handle = second.find("5\nA1\n"); REQUIRE(handle != std::string::npos);
    second.replace(handle, 5, "5\nA2\n");
    text.insert(end, "0\nLINE\n5\nA3\n8\n0\n10\n0\n20\n0\n11\n1\n21\n0\n" + second);
    f::put(input, text);
    auto outcome = stagedImport(input, Lane::Ascii);
    REQUIRE(outcome.status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome.graphic);
    CHECK(outcome.admitted == 2); CHECK(outcome.downgraded == 0); REQUIRE(outcome.graphic->count() == 3);
    CHECK(dynamic_cast<LC_OffsetCurve*>(outcome.graphic->entityAt(0)) != nullptr);
    CHECK(outcome.graphic->entityAt(1)->rtti() == RS2::EntityLine);
    CHECK(dynamic_cast<LC_OffsetCurve*>(outcome.graphic->entityAt(2)) != nullptr);
}

#ifdef Q_OS_UNIX
TEST_CASE("Staged offset import waits for a timed-out helper to be reaped before delivery",
          "[lc-offsetcurve][import-session][worker][timeout][asan]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-timeout");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    LC_OffsetImportSession session; auto& worker = LC_OffsetImportSessionTestAccess::worker(session);
    qint64 child = 0; bool stopped = false, reapedAtDelivery = false;
    LC_OffsetWorkerClientTestAccess::onStarted(worker, [&](QProcess& process) {
        child = process.processId(); stopped = ::kill(static_cast<pid_t>(child), SIGSTOP) == 0;
        LC_OffsetImportSessionTestAccess::deadline(session).start(500);
    });
    std::optional<LC_OffsetImportSession::Outcome> outcome;
    REQUIRE(session.start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome result) {
            errno = 0; reapedAtDelivery = worker.healthyAndIdle() && ::kill(static_cast<pid_t>(child), 0) == -1 && errno == ESRCH;
            outcome.emplace(std::move(result));
        }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(child > 0); REQUIRE(stopped); REQUIRE(reapedAtDelivery);
    REQUIRE(outcome->status == LC_OffsetImportSession::Status::Complete); REQUIRE(outcome->graphic);
    CHECK(outcome->admitted == 0); CHECK(outcome->downgraded == 1);
    REQUIRE(outcome->diagnostics.size() == 1);
    CHECK(outcome->diagnostics.front().kind == LC_OffsetImportDiagnostic::Kind::Timeout);
    auto* entity = f::sole(*outcome->graphic); REQUIRE(entity);
    CHECK(dynamic_cast<LC_OffsetImportPlaceholder*>(entity) == nullptr);
}

TEST_CASE("Staged offset import owner destruction reaps an active stopped helper",
          "[lc-offsetcurve][import-session][worker][lifetime][asan]") {
    Setup setup; lc::test::OutputDirectory directory("offset-staged-owner-death");
    const auto input = directory.file("input.dxf"); writeInput(input, Lane::Ascii, f::raw(3));
    auto session = std::make_unique<LC_OffsetImportSession>();
    qint64 child = 0; bool stopped = false, delivered = false;
    LC_OffsetWorkerClientTestAccess::onStarted(LC_OffsetImportSessionTestAccess::worker(*session),
        [&](QProcess& process) {
            child = process.processId(); stopped = ::kill(static_cast<pid_t>(child), SIGSTOP) == 0;
            QTimer::singleShot(0, [&] { session.reset(); });
        });
    REQUIRE(session->start(QString::fromStdString(input.string()), RS2::FormatDXFRW2018,
        RS2::DxfTextEncoding::Declared, false, [&](LC_OffsetImportSession::Outcome) { delivered = true; }));
    QElapsedTimer elapsed; elapsed.start();
    while (session) { REQUIRE(elapsed.elapsed() < 5000); QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(child > 0); REQUIRE(stopped); CHECK_FALSE(delivered);
    errno = 0; CHECK(::kill(static_cast<pid_t>(child), 0) == -1); CHECK(errno == ESRCH);
    elapsed.restart(); while (elapsed.elapsed() < 100) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    CHECK_FALSE(delivered);
}

#endif
