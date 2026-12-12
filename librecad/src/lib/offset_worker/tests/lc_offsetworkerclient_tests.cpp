/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <tuple>
#include <utility>
#include <vector>

#include "../lc_offsetworkerclient.h"
#include "../lc_offsetworkeredit.h"
#include "../lc_offsetworkersourcecache.h"
#include "../lc_offsetworkertolerance.h"
#include "lc_filtertestsupport.h"
#include "lc_hyperbola.h"
#include "lc_offsetbatchpreparation.h"
#include "lc_offsetcurve_internal.h"
#include "lc_offsetcurvexdata.h"
#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "rs_entitycontainer.h"
#include "rs_arc.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_pen.h"
#include "rs_polyline.h"
#include "rs_spline.h"

// The declared friend changes deadlines only, never process paths or completion values.
class LC_OffsetWorkerClientTestAccess {
public:
    static void lowerDeadlines(LC_OffsetWorkerClient& client) {
        client.m_startupLimit = 1;
        client.m_previewLimit = 1;
        client.m_commitLimit = 1;
    }
    static void restoreDeadlines(LC_OffsetWorkerClient& client) {
        client.m_startupLimit = LC_OffsetWorkerClient::Deadlines::startup;
        client.m_previewLimit = LC_OffsetWorkerClient::Deadlines::preview;
        client.m_commitLimit = LC_OffsetWorkerClient::Deadlines::commit;
    }
};

namespace {
using Client = LC_OffsetWorkerClient;
using Completion = LC_OffsetWorkerCompletion;
namespace Req = LC_OffsetWorkerRequest;
namespace Reply = LC_OffsetWorkerResult;
namespace Geo = LC_EllipseOffsetGeometry;

struct ParabolaProfileFrame {
    std::size_t profile;
    double scale;
    double angle;
    RS_Vector translation;
    bool includePersistence{true};
    bool denseEndLayoutOnly{false};
    std::array<double, 4> clusteredLayout{{0.0, 0.98, 0.999, 1.0}};
};

const std::array<ParabolaProfileFrame, 34>& fourPointParabolaFrames() {
    static const std::array<ParabolaProfileFrame, 34> frames{{
        {0, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {0, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {0, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {1, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {1, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {1, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {2, 1e-6, 0.37, RS_Vector{123e-6, -87e-6}},
        {2, 1.0, 0.37, RS_Vector{123.0, -87.0}},
        {2, 1e6, 0.37, RS_Vector{123e6, -87e6}},
        {2, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}},
        {2, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {2, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {1, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true},
        {0, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-1, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {0, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {1, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-3, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1e-2, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e6, -2e6}, true, true,
            {{0.0, 0.95, 0.995, 1.0}}},
        {2, 1.0, 0.6435011087932844, RS_Vector{1e9, -2e9}, true, true,
            {{0.1, 0.3, 0.7, 0.9}}},
    }};
    return frames;
}

static_assert(!std::is_default_constructible_v<Completion>);
static_assert(!std::is_copy_constructible_v<Completion>);
static_assert(!std::is_copy_assignable_v<Completion>);
static_assert(std::is_nothrow_move_constructible_v<Completion>);
static_assert(std::is_nothrow_move_assignable_v<Completion>);
static_assert(!std::is_constructible_v<Completion, Req::Request&&, Reply::Reply&&>);

constexpr int SuiteTimeoutMs = 150000;
constexpr int MaxSuiteTimeoutMs = 1800000;
constexpr int WaitTimeoutMs = static_cast<int>(Client::Deadlines::commit +
                                               Client::Deadlines::terminate +
                                               Client::Deadlines::reap + 5000);
constexpr const char* Tags = "[lc-offsetcurve][worker-client]";

int boundedSuiteTimeout(const int requested, const bool valid) {
    return valid ? std::clamp(requested, SuiteTimeoutMs, MaxSuiteTimeoutMs) : SuiteTimeoutMs;
}

int suiteTimeoutFromEnvironment() {
    bool valid = false;
    const int requested = qEnvironmentVariableIntValue("LC_OFFSET_CLIENT_TEST_TIMEOUT_MS", &valid);
    return boundedSuiteTimeout(requested, valid);
}

TEST_CASE("Worker client suite timeout override remains bounded", Tags) {
    CHECK(boundedSuiteTimeout(0, false) == SuiteTimeoutMs);
    CHECK(boundedSuiteTimeout(-1, true) == SuiteTimeoutMs);
    CHECK(boundedSuiteTimeout(300000, true) == 300000);
    CHECK(boundedSuiteTimeout(1000000, true) == 1000000);
    CHECK(boundedSuiteTimeout(3000000, true) == MaxSuiteTimeoutMs);
}

class Runtime {
public:
    Runtime() : suiteTimeout{suiteTimeoutFromEnvironment()} {
        // The target's existing settings-isolation listener owns QSettings setup.
        if (!QCoreApplication::instance()) application = std::make_unique<QCoreApplication>(argc, argv);
        elapsed.start();
    }

    void check() const {
        INFO("client suite watchdog elapsed=" << elapsed.elapsed() << "ms");
        REQUIRE(elapsed.elapsed() < suiteTimeout);
    }

    void helperAvailable() const {
        check();
        const QFileInfo helper(Client::helperPath());
        REQUIRE(helper.isAbsolute());
        REQUIRE(helper.isFile());
        REQUIRE(helper.isExecutable());
        CHECK(helper.absolutePath() == QDir(QCoreApplication::applicationDirPath()).absolutePath());
#ifdef Q_OS_WIN
        CHECK(helper.fileName() == QStringLiteral("LibreCADOffsetWorker.exe"));
#else
        CHECK(helper.fileName() == QStringLiteral("LibreCADOffsetWorker"));
#endif
    }

    template<class Predicate> void until(Predicate ready) const {
        QElapsedTimer waiting;
        waiting.start();
        while (!ready()) {
            check();
            INFO("client callback watchdog elapsed=" << waiting.elapsed() << "ms");
            REQUIRE(waiting.elapsed() < WaitTimeoutMs);
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            if (!ready()) QThread::msleep(1);
        }
        check();
    }

    void settle() const {
        QElapsedTimer waiting;
        waiting.start();
        while (waiting.elapsed() < 15) {
            check();
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QThread::msleep(1);
        }
    }

private:
    int argc = 1;
    char name[27] = "offset-worker-client-tests";
    char* argv[2] = {name, nullptr};
    std::unique_ptr<QCoreApplication> application;
    QElapsedTimer elapsed;
    const int suiteTimeout;
};

Runtime& runtime() {
    static Runtime instance;
    return instance;
}

class OwnedClient {
public:
    explicit OwnedClient(Runtime& rt) {
        rt.helperAvailable();
        client = std::make_unique<Client>();
    }
    ~OwnedClient() {
        // Client destruction disconnects callbacks and performs bounded kill/reap,
        // quarantining its notifier if the OS cannot reap within its fixed deadline.
        client.reset();
    }
    Client& get() const { return *client; }
private:
    std::unique_ptr<Client> client;
};

struct Receipts {
    std::array<std::optional<Client::Outcome>, 4> outcomes;
    std::array<unsigned, 4> calls{};

    Client::Callback into(std::size_t slot) {
        return [this, slot](Client::Outcome outcome) {
            // Assertions stay outside Qt's event dispatch and signal stacks.
            ++calls[slot];
            outcomes[slot].emplace(std::move(outcome));
        };
    }
    const Client::Outcome& at(std::size_t slot) const {
        REQUIRE(calls[slot] == 1);
        REQUIRE(outcomes[slot]);
        return *outcomes[slot];
    }
};

Req::Token token(qint64 id) { return {id, 11, 13, 17}; }

LC_EllipseOffsetDefinition definition() {
    return {{{0, 0}, {1, 0}, 1, 0, .001, false}, 1, false, false, 1e-4};
}

Req::Request generate(qint64 id) { return {token(id), Req::Generate{definition(), {}, {}}}; }

Req::Request validate(qint64 id) {
    RS_SplineData cache{1, false};
    cache.controlPoints = {{2, 0}, {2 * std::cos(.001), 2 * std::sin(.001)}};
    cache.knotslist = {0, 0, 1, 1};
    cache.weights = {1, 1};
    return {token(id), Req::ValidateCache{std::move(cache), definition(), .01, {}}};
}

Req::Request heavyValidate(qint64 id) {
    constexpr std::size_t spans = 4096;
    constexpr double step = .001 / double(spans);
    const auto point = [](double angle) { return RS_Vector{101 * std::cos(angle), 101 * std::sin(angle)}; };
    const auto tangent = [](double angle) { return RS_Vector{-101 * std::sin(angle), 101 * std::cos(angle)}; };
    RS_SplineData cache{3, false};
    cache.controlPoints.reserve(3 * spans + 1);
    cache.knotslist.reserve(3 * spans + 5);
    cache.controlPoints.push_back(point(0));
    cache.knotslist.assign(4, 0.0);
    for (std::size_t i = 0; i < spans; ++i) {
        const double from = double(i) * step, to = double(i + 1) * step;
        cache.controlPoints.push_back(point(from) + tangent(from) * (step / 3));
        cache.controlPoints.push_back(point(to) - tangent(to) * (step / 3));
        cache.controlPoints.push_back(point(to));
        cache.knotslist.insert(cache.knotslist.end(), i + 1 == spans ? 4 : 3, double(i + 1));
    }
    cache.weights.assign(cache.controlPoints.size(), 1.0);
    auto def = definition();
    def.basis.majorP = {100, 0};
    return {token(id), Req::ValidateCache{std::move(cache), def, .01, {}}};
}

void boundedOutcome(const Client::Outcome& outcome) {
    CHECK(outcome.reaped);
    CHECK(outcome.elapsedMilliseconds >= 0);
    CHECK(outcome.diagnostics.size() <= 65536);
    CHECK(outcome.transportWork.payloadBytes <= LC_OffsetWorkerWire::Limits{}.frameBytes);
}

const Completion& completed(const Client::Outcome& outcome, qint64 id, std::size_t operation) {
    INFO("client status=" << int(outcome.status) << " diagnostics=" << outcome.diagnostics.toStdString());
    boundedOutcome(outcome);
    REQUIRE(outcome.status == Client::Status::Completed);
    REQUIRE(outcome.completed);
    CHECK(outcome.exactGeometryWorkKnown);
    CHECK(outcome.transportWork.payloadBytes > 0);
    CHECK(outcome.transportWork.items > 0);
    const auto& completion = *outcome.completed;
    const auto& request = completion.request();
    const auto& reply = completion.reply();
    CHECK(request.token.requestId == id);
    CHECK(request.token.generation == 11);
    CHECK(request.token.sourceRevision == 13);
    CHECK(request.token.undoEpoch == 17);
    CHECK(reply.token.requestId == request.token.requestId);
    CHECK(reply.token.generation == request.token.generation);
    CHECK(reply.token.sourceRevision == request.token.sourceRevision);
    CHECK(reply.token.undoEpoch == request.token.undoEpoch);
    CHECK(reply.operation == operation);
    CHECK(request.operation.index() == operation);
    CHECK(reply.failure == Reply::Failure::None);
    return completion;
}

void stopped(const Client::Outcome& outcome, Client::Status status, bool knownWork = false) {
    boundedOutcome(outcome);
    CHECK(outcome.status == status);
    CHECK_FALSE(outcome.completed);
    CHECK(outcome.exactGeometryWorkKnown == knownWork);
}

bool exact(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }
bool exact(const RS_Vector& a, const RS_Vector& b) {
    return exact(a.x, b.x) && exact(a.y, b.y) && exact(a.z, b.z) && a.valid == b.valid;
}
template<class T> void exactValues(const std::vector<T>& a, const std::vector<T>& b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) CHECK(exact(a[i], b[i]));
}
void exactCache(const RS_SplineData& a, const RS_SplineData& b) {
    CHECK(a.degree == b.degree);
    CHECK(a.type == b.type);
    CHECK(a.savedOpenType == b.savedOpenType);
    CHECK(a.m_closedFlag == b.m_closedFlag);
    CHECK(a.m_periodicFlag == b.m_periodicFlag);
    exactValues(a.controlPoints, b.controlPoints);
    exactValues(a.knotslist, b.knotslist);
    exactValues(a.weights, b.weights);
    exactValues(a.fitPoints, b.fitPoints);
    exactValues(a.savedOpenKnots, b.savedOpenKnots);
}

void nativeOutput(const Completion& completion, const RS_Entity& attributes) {
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    const auto& value = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(value.refusal == LC_OffsetCurveRefusal::None);
    REQUIRE(value.curve);
    auto curve = completion.native(attributes);
    REQUIRE(curve);
    CHECK(curve->hasEditableDefinition());
    CHECK(curve->getParent() == attributes.getParent());
    CHECK(curve->getLayer() == attributes.getLayer());
    CHECK(curve->getPen(false) == attributes.getPen(false));
    CHECK(curve->getFlags() == attributes.getFlags());
    CHECK(curve->getUserDefVar("client-local") == attributes.getUserDefVar("client-local"));
    exactCache(curve->getData(), value.curve->cache);
    exactValues(curve->cachedDefinitionGrips(), value.curve->grips);
    CHECK(exact(curve->getMiddlePoint(), value.curve->midpoint));
    // This is an independent C run on the actual materialized cache, not codec proof.
    const auto checked = Geo::checkCache(curve->getData(), curve->definition(), curve->checkedWorldTolerance());
    REQUIRE(checked);
    REQUIRE(checked.analysis);
    CHECK(curve->cacheFormsClosedChain() == checked.analysis->closed());
    CHECK(exact(curve->checkedWorldTolerance(), value.curve->worldTolerance));
    REQUIRE_FALSE(curve->cachedDefinitionGrips().empty());
    CHECK(Geo::isFinite2D(curve->getMiddlePoint()));
    REQUIRE(curve->setOwnedExtensions(0x10, {{1000, QStringLiteral("old geometry tail")}}));
    const auto identity = curve->getId();
    const auto applied = completion.apply(*curve);
    REQUIRE(applied); CHECK(applied.changed);
    CHECK(applied.engineRuns == value.engineRuns);
    CHECK(applied.engineStatus == value.engineStatus); CHECK(applied.checkReason == value.checkReason);
    CHECK(applied.checkWork.distancePairs == value.checkWork.distancePairs);
    CHECK(applied.throughWork.distancePairs == value.throughWork.distancePairs);
    CHECK(curve->getId() == identity); CHECK(curve->unknownOwnedFlags() == 0);
    CHECK(curve->unknownOwnedTail().empty()); exactCache(curve->getData(), value.curve->cache);
    // A late invalidation cannot be cured by applying a result intended for an
    // earlier input; the caller's final seal is an additional transaction guard.
    curve->getData().controlPoints.front().x += 1;
    const auto stale = RS_Spline::geometryFingerprint(curve->getData());
    const auto rejected = completion.apply(*curve);
    CHECK(rejected.refusal == LC_OffsetCurveRefusal::Inconsistent); CHECK_FALSE(rejected.changed);
    CHECK(rejected.engineRuns == value.engineRuns);
    CHECK(rejected.checkWork.distancePairs == value.checkWork.distancePairs);
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == stale);
}

struct LowerDeadlines {
    Client& client;
    explicit LowerDeadlines(Client& value) : client(value) { LC_OffsetWorkerClientTestAccess::lowerDeadlines(client); }
    ~LowerDeadlines() { LC_OffsetWorkerClientTestAccess::restoreDeadlines(client); }
};

class CancelBeforeDelivery final : public QObject {
public:
    explicit CancelBeforeDelivery(Client& value) : client(value) { client.installEventFilter(this); }
    bool intercepted = false;
protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (!intercepted && watched == &client && event->type() == QEvent::MetaCall && !client.busy()) {
            intercepted = true;
            client.cancel();
        }
        return false;
    }
private:
    Client& client;
};

class DestroyBeforeDelivery final : public QObject {
public:
    DestroyBeforeDelivery(Client& value, std::unique_ptr<QObject>& valueOwner) : client(value), owner(valueOwner) {
        client.installEventFilter(this);
    }
    bool intercepted = false;
protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (!intercepted && watched == &client && event->type() == QEvent::MetaCall && !client.busy()) {
            intercepted = true;
            owner.reset();
            return true; // The watched receiver was deleted; do not dispatch its functor.
        }
        return false;
    }
private:
    Client& client;
    std::unique_ptr<QObject>& owner;
};
}

TEST_CASE("Worker client deadlines use a monotonic inclusive boundary", Tags) {
    for (const auto limit : {Client::Deadlines::startup, Client::Deadlines::preview, Client::Deadlines::commit,
                            Client::Deadlines::terminate, Client::Deadlines::reap}) {
        CAPTURE(limit);
        REQUIRE(limit > 0);
        CHECK_FALSE(Client::Deadlines::expired(0, limit));
        CHECK_FALSE(Client::Deadlines::expired(limit - 1, limit));
        CHECK(Client::Deadlines::expired(limit, limit));
        CHECK(Client::Deadlines::expired(limit + 1, limit));
        CHECK(Client::Deadlines::expired(std::numeric_limits<qint64>::max(), limit));
    }
    CHECK(Client::Deadlines::expired(0, 0));
}

TEST_CASE("Worker client real completions materialize exact caches with caller-owned attributes", Tags) {
    auto& rt = runtime();
    Receipts receipts, rejected;
    RS_EntityContainer parent;
    RS_Layer layer(QStringLiteral("client-local-layer"));
    RS_Line attributes(&parent, {17, 19}, {23, 29});
    attributes.setLayer(&layer);
    attributes.setPen(RS_Pen{RS_Color{17, 31, 47}, RS2::Width11, RS2::DashLine});
    attributes.setFlag(RS2::FlagTransparent);
    attributes.setVisible(false);
    attributes.setUserDefVar("client-local", "not transported to child");
    OwnedClient owned(rt);
    auto& client = owned.get();
    for (std::size_t slot = 0; slot < 2; ++slot) {
        const auto request = slot == 0 ? generate(10) : validate(11);
        REQUIRE(client.submit(request, Client::Mode::Commit, receipts.into(slot)));
        CHECK(client.busy());
        CHECK(receipts.calls[slot] == 0);
        // Attribute choice remains in the parent and is read only at materialization.
        attributes.setPen(RS_Pen{RS_Color{53, 71, int(89 + slot)}, RS2::Width11, RS2::DashLine});
        rt.until([&] { return receipts.calls[slot] != 0; });
        CHECK_FALSE(client.busy());
        const auto& completion = completed(receipts.at(slot), request.token.requestId, slot);
        nativeOutput(completion, attributes);
        if (slot == 1) exactCache(std::get<Req::ValidateCache>(request.operation).cache,
                                  std::get<Reply::Native>(completion.reply().result).curve->cache);
    }
    for (const qint64 id : {qint64{-1}, qint64{0}, qint64{10}, qint64{11}})
        CHECK_FALSE(client.submit(generate(id), Client::Mode::Preview, rejected.into(0)));
    CHECK_FALSE(client.submit(generate(12), Client::Mode::Preview, Client::Callback{}));
    CHECK_FALSE(client.submit(generate(12), static_cast<Client::Mode>(2), rejected.into(0)));
    REQUIRE(client.submit(generate(12), Client::Mode::Preview, receipts.into(2)));
    rt.until([&] { return receipts.calls[2] != 0; });
    completed(receipts.at(2), 12, 0);
    rt.settle();
    CHECK(rejected.calls[0] == 0);
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[1] == 1);
    CHECK(receipts.calls[2] == 1);
}

TEST_CASE("Worker client reports exact known work for a real geometric refusal", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto request = validate(1);
    std::get<Req::ValidateCache>(request.operation).cache.degree = 2;
    REQUIRE(owned.get().submit(request, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 1);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    const auto& value = std::get<Reply::Native>(completion.reply().result);
    CHECK(value.refusal == LC_OffsetCurveRefusal::CheckFailed);
    REQUIRE(value.checkReason);
    CHECK(*value.checkReason == LC_OffsetCheckResult::Reason::Layout);
    CHECK(value.engineRuns == 0);
    CHECK_FALSE(value.engineStatus);
    CHECK_FALSE(value.curve);
    const RS_Line attributes(nullptr, {0, 0}, {1, 0});
    CHECK_FALSE(completion.native(attributes));
}

TEST_CASE("Worker rejects a sub-tolerance short arc without publishing partial geometry",
          "[lc-offsetcurve][worker-client][arc][refusal]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    constexpr double seam = 1e-8;
    const LC_OffsetSourceGeometry source{
        RS_ArcData{{3.0, -4.0}, 4.0, 2.0 * M_PI - seam, seam, false}};
    const LC_OffsetSourceDefinition definition{source, .25, 1e-4, false};
    const Req::Request request{token(71), Req::GenerateSource{definition, {}}};

    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 71, 7);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::UndefinedTangent);
    CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::None);
    CHECK(result.ordinary.empty());
    CHECK_FALSE(result.curve);
    const RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    CHECK_FALSE(completion.native(attributes));
}

TEST_CASE("Worker client generates the 100-to-1 elliptic arc above its cusp radius", "[lc-offsetcurve][worker-client][ellipse][cusp]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    const double angle = M_PI / 6.0;
    const LC_OffsetSourceGeometry source{
        RS_EllipseData{{100.0, -100.0}, {100.0 * std::cos(angle), 100.0 * std::sin(angle)}, 1e-2, -0.2, 0.2, false}};
    const LC_OffsetSourceDefinition definition{source, 1.1e-2, 1e-4, false};
    REQUIRE(owned.get().submit({token(106), Req::GenerateSource{definition, {}}}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 106, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.sampleUnits, result.attemptedOutputUsage.cubicPieces, result.attemptedOutputUsage.deepEntities);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
}

TEST_CASE("Worker client preserves a high-origin ellipse source while moving its cache",
          "[lc-offsetcurve][worker-client][ellipse][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin ellipse")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    constexpr double angle = 37.0 * M_PI / 180.0;
    const RS_Vector major{1e5 * std::cos(angle), 1e5 * std::sin(angle)};
    const LC_OffsetSourceGeometry source{
        RS_EllipseData{{1e12, -2e12}, major, 0.25, 0.0, 0.0, false}};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(107), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 107, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<RS_EllipseData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    const RS_Vector translation{2.0, 3.0};
    editable->move(translation);
    REQUIRE(editable->sourceDefinition());
    const auto* moved = std::get_if<RS_EllipseData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(moved);
    CHECK(moved->center.x == 1e12 + translation.x);
    CHECK(moved->center.y == -2e12 + translation.y);
    CHECK(moved->majorP == major);
    CHECK(moved->ratio == 0.25);
    CHECK(moved->angle1 == 0.0);
    CHECK(moved->angle2 == 0.0);
    CHECK_FALSE(editable->sourceDefinition()->cacheReversed);
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) != cacheFingerprint);

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    const auto persistedFingerprint = RS_Spline::geometryFingerprint(editable->getData());
    lc::test::OutputDirectory directory("offset-high-origin-ellipse");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const PersistenceLane& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened) {
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        }
        REQUIRE(reopenedCurve);
        CHECK(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        const auto* reopenedEllipse = std::get_if<RS_EllipseData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedEllipse);
        CHECK(reopenedEllipse->center.x == moved->center.x);
        CHECK(reopenedEllipse->center.y == moved->center.y);
        CHECK(reopenedEllipse->ratio == moved->ratio);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              persistedFingerprint);
    }

    auto sourceEntity = source.makeEntity();
    REQUIRE(sourceEntity);
    RS_OffsetData offset;
    offset.distance = 2500.0;
    const RS_Vector outward = major.normalized();
    offset.coord = RS_Vector{1e12, -2e12} + major + outward * 5000.0;
    offset.sideFallback = offset.coord;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {sourceEntity.get()}, false, {}};
    LC_DocumentModificationBatch batch;
    CHECK_FALSE(prepared.advance(batch));
    const auto produceRequest = prepared.request(token(108));
    REQUIRE(produceRequest);
    Receipts producedReceipts;
    REQUIRE(owned.get().submit(*produceRequest, Client::Mode::Commit,
                               producedReceipts.into(0)));
    rt.until([&] { return producedReceipts.calls[0] != 0; });
    const auto& producedCompletion = completed(producedReceipts.at(0), 108, 5);
    const auto* produced = std::get_if<Reply::Produced>(
        &producedCompletion.reply().result);
    REQUIRE(produced);
    CAPTURE(produced->source.status, produced->source.engineStatus,
            produced->source.detail, produced->outputs.size());
    REQUIRE(produced->source.status == LC_OffsetSourceStatus::Succeeded);
    REQUIRE(prepared.accept(producedCompletion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().complete());
    REQUIRE_FALSE(batch.entitiesToAdd.empty());
    prepared.release();
    qDeleteAll(batch.entitiesToAdd);
}

TEST_CASE("Worker client preserves a high-origin polynomial spline source through persistence",
          "[lc-offsetcurve][worker-client][spline][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin spline")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    RS_SplineData data{2, false};
    data.controlPoints = {center, center + RS_Vector{1e5, 1e5},
                          center + RS_Vector{2e5, 0}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights = {1, 1, 1};
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(109), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 109, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<RS_SplineData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->degree == data.degree);
    CHECK(preserved->controlPoints == data.controlPoints);
    CHECK(preserved->knotslist == data.knotslist);
    CHECK(preserved->weights == data.weights);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-spline");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened) {
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        }
        REQUIRE(reopenedCurve);
        CHECK(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        const auto* reopenedSpline = std::get_if<RS_SplineData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedSpline);
        CHECK(reopenedSpline->degree == data.degree);
        REQUIRE(reopenedSpline->controlPoints.size() == data.controlPoints.size());
        for (std::size_t i = 0; i < data.controlPoints.size(); ++i)
            CHECK(reopenedSpline->controlPoints[i].distanceTo(data.controlPoints[i]) <= 1e-3);
        CHECK(reopenedSpline->knotslist == data.knotslist);
        CHECK(reopenedSpline->weights == data.weights);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker preserves current mixed fit source across a high-origin frame",
          "[lc-offsetcurve][worker-client][spline][mixed-fit][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer parent;
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    constexpr double origin = 1048576.0; // 2^20: sub-unit features remain representable
    const RS_Vector shift{origin, -origin};

    RS_SplineData worldData{2, false};
    worldData.controlPoints = {shift, shift + RS_Vector{2, 1}, shift + RS_Vector{4, 0}};
    worldData.knotslist = {0, 0, 0, 1, 1, 1};
    worldData.weights = {1, 1, 1};
    worldData.fitPoints = {shift, shift + RS_Vector{2, 0.5}, shift + RS_Vector{4, 0}};
    worldData.fitTolerance = 1e-7;
    worldData.fitTangentsConstrained = true;
    worldData.fitStartTangent = {4, 2};
    worldData.fitEndTangent = {4, -2};
    RS_Spline world{nullptr, worldData};
    REQUIRE(world.validate());
    REQUIRE(world.hasCurrentFitDefinition());
    REQUIRE(world.fitTangentsMatchCurve());

    // Derive the local input from the stored world doubles so the comparison
    // does not assume that adding a large origin preserved fractional bits.
    RS_Spline local{nullptr, world.getData()};
    local.move({-shift.x, -shift.y});
    REQUIRE(local.hasCurrentFitDefinition());
    REQUIRE(local.fitTangentsMatchCurve());
    const auto worldSource = LC_OffsetSourceGeometry::captureForGeneration(world);
    const auto localSource = LC_OffsetSourceGeometry::captureForGeneration(local);
    REQUIRE(worldSource);
    REQUIRE(localSource);
    REQUIRE(lc::test::ensureSettings());
    lc::test::OutputDirectory directory("offset-high-origin-mixed-fit");
    qint64 requestId = 98000;

    for (const double distance : {0.125, -0.125}) {
        CAPTURE(distance);
        const LC_OffsetSourceDefinition worldDefinition{*worldSource, distance, 1e-4, false};
        const LC_OffsetSourceDefinition localDefinition{*localSource, distance, 1e-4, false};
        const auto generate = [&](const LC_OffsetSourceDefinition& definition) {
            Receipts receipts;
            const qint64 id = requestId++;
            REQUIRE(owned.get().submit({token(id), Req::GenerateSource{definition, {}}},
                                      Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& completion = completed(receipts.at(0), id, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == 1);
            auto native = completion.nativeSource(attributes);
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            return native;
        };
        auto worldOffset = generate(worldDefinition);
        auto localOffset = generate(localDefinition);
        REQUIRE(worldOffset->isConsistent());
        REQUIRE(localOffset->isConsistent());

        // B(t) = (4t, 2t(1-t)); use its analytic normal independently of
        // worker generation. Nearest searches use the display approximation,
        // so the allowance also includes its tessellation error.
        for (int i = 0; i <= 20; ++i) {
            const double t = static_cast<double>(i) / 20.0;
            const double dx = 4.0, dy = 2.0 - 4.0 * t;
            const double norm = std::hypot(dx, dy);
            const RS_Vector expected{4.0 * t - distance * dy / norm,
                                     2.0 * t * (1.0 - t) + distance * dx / norm};
            const auto localNearest = localOffset->getNearestPointOnEntity(expected, true);
            const auto worldNearest = worldOffset->getNearestPointOnEntity(expected + shift, true);
            REQUIRE(localNearest.valid);
            REQUIRE(worldNearest.valid);
            CHECK(localNearest.distanceTo(expected) < 0.01);
            CHECK(worldNearest.distanceTo(expected + shift) < 0.01);
            CHECK((worldNearest - shift).distanceTo(localNearest) < 0.01);
        }

        RS_Graphic graphic;
        graphic.initForNewDocument();
        RS_Layer* layer = graphic.findLayer("0");
        REQUIRE(layer);
        auto persisted = std::unique_ptr<RS_Entity>{worldOffset->clone()};
        REQUIRE(persisted);
        persisted->setParent(&graphic);
        persisted->setLayer(layer);
        graphic.addEntity(persisted.release());
        const auto path = directory.file(distance > 0 ? "positive.dxf" : "negative.dxf");
        REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, RS2::FormatDXFRW));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened)
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        REQUIRE(reopenedCurve);
        REQUIRE(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        const auto* saved = std::get_if<RS_SplineData>(&reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(saved);
        CHECK(saved->controlPoints == worldData.controlPoints);
        CHECK(saved->fitPoints == worldData.fitPoints);
        CHECK(saved->knotslist == worldData.knotslist);
        CHECK(saved->weights == worldData.weights);
        CHECK(saved->fitTolerance == worldData.fitTolerance);
        CHECK(saved->fitTangentsConstrained);
        CHECK(saved->fitStartTangent == worldData.fitStartTangent);
        CHECK(saved->fitEndTangent == worldData.fitEndTangent);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == distance);
        for (int i = 0; i <= 20; ++i) {
            const double t = static_cast<double>(i) / 20.0;
            const double dy = 2.0 - 4.0 * t;
            const double norm = std::hypot(4.0, dy);
            const RS_Vector expected = shift + RS_Vector{
                4.0 * t - distance * dy / norm,
                2.0 * t * (1.0 - t) + distance * 4.0 / norm};
            const auto nearest = reopenedCurve->getNearestPointOnEntity(expected, true);
            REQUIRE(nearest.valid);
            CHECK(nearest.distanceTo(expected) < 0.01);
        }
    }
}

TEST_CASE("Worker round trip characterizes stale and current mixed fit bindings",
          "[lc-offsetcurve][worker-client][spline][mixed-fit][fit-binding][characterization]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer parent;
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {2,1}, {4,0}};
    data.knotslist = {0,0,0,1,1,1};
    data.weights = {1,1,1};
    data.fitPoints = {{0,0}, {2,.5}, {4,0}};
    data.fitTolerance = 1e-7;
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {4,2}; data.fitEndTangent = {4,-2};
    RS_Spline stale{nullptr, data};
    REQUIRE(stale.hasCurrentFitDefinition());
    stale.getData().fitTolerance = 2e-7; // Direct edit invalidates its binding.
    REQUIRE_FALSE(stale.hasCurrentFitDefinition());
    RS_Spline current{nullptr, stale.getData()};
    REQUIRE(current.hasCurrentFitDefinition());
    REQUIRE(current.fitTangentsMatchCurve());
    const auto staleSource = LC_OffsetSourceGeometry::captureForGeneration(stale);
    const auto currentSource = LC_OffsetSourceGeometry::captureForGeneration(current);
    REQUIRE(staleSource); REQUIRE(currentSource);
    const auto staleWire = Req::Values::encodeSourceGeometry(*staleSource);
    REQUIRE(staleWire);
    REQUIRE(staleWire == Req::Values::encodeSourceGeometry(*currentSource));

    std::unique_ptr<LC_OffsetCurve> saved;
    std::optional<std::uint64_t> fingerprint;
    for (int i=0; i<2; ++i) {
        const auto& source = i==0 ? *staleSource : *currentSource;
        const LC_OffsetSourceDefinition definition{source, .125, 1e-4, false};
        const qint64 id=99000+i;
        Receipts receipts;
        REQUIRE(owned.get().submit({token(id), Req::GenerateSource{definition, {}}},
                                   Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), id, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        auto native = completion.nativeSource(attributes);
        REQUIRE(native); REQUIRE(native->sourceDefinition());
        CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
              Req::Values::encodeSourceDefinition(definition));
        const auto actual = RS_Spline::geometryFingerprint(native->getData());
        if (fingerprint) CHECK(actual == *fingerprint); else fingerprint = actual;
        // The source is B(t)=(4t,2t(1-t)); compare its analytic left offset
        // independently of the transported spline and worker cache.
        for (int sample=0; sample<=10; ++sample) {
            const double t=static_cast<double>(sample)/10.;
            const double dy=2.-4.*t, norm=std::hypot(4.,dy);
            const RS_Vector expected{4.*t-.125*dy/norm, 2.*t*(1.-t)+.5/norm};
            const auto nearest=native->getNearestPointOnEntity(expected,true);
            REQUIRE(nearest.valid);
            CHECK(nearest.distanceTo(expected)<.01);
        }
        auto restored = native->sourceDefinition()->source.makeGenerationEntity();
        const auto* spline = dynamic_cast<const RS_Spline*>(restored.get());
        REQUIRE(spline);
        // Current wire values cannot encode the original entity binding state.
        CHECK(spline->hasCurrentFitDefinition());
        CHECK(spline->getData().fitTolerance == stale.getData().fitTolerance);
        if (i==0) saved = std::move(native);
    }
    CHECK_FALSE(stale.hasCurrentFitDefinition());
    CHECK(current.hasCurrentFitDefinition());
    REQUIRE(saved);
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic; graphic.initForNewDocument();
    saved->setParent(&graphic); saved->setLayer(graphic.getActiveLayer());
    graphic.addEntity(saved.release());
    lc::test::OutputDirectory directory("offset-stale-fit-worker-characterization");
    const auto path = directory.file("roundtrip.dxf");
    REQUIRE(lc::test::exportDrawing(graphic, path, RS2::FormatDXFRW2018));
    RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, path, RS2::FormatDXFRW));
    const LC_OffsetCurve* curve=nullptr;
    for (const auto* entity : reopened) if (const auto* candidate=dynamic_cast<const LC_OffsetCurve*>(entity)) {
        REQUIRE(curve == nullptr); curve=candidate;
    }
    REQUIRE(curve); REQUIRE(curve->sourceDefinition());
    auto restored = curve->sourceDefinition()->source.makeGenerationEntity();
    const auto* spline=dynamic_cast<const RS_Spline*>(restored.get());
    REQUIRE(spline); CHECK(spline->hasCurrentFitDefinition());
    CHECK(spline->getData().fitTolerance == stale.getData().fitTolerance);
    CHECK(spline->getData().fitPoints == stale.getData().fitPoints);
    CHECK(RS_Spline::geometryFingerprint(curve->getData()) == *fingerprint);
}

TEST_CASE("Worker client preserves high-origin spline-points source type through persistence",
          "[lc-offsetcurve][worker-client][spline-points][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin spline-points")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    LC_SplinePointsData data{false, false};
    data.splinePoints = {center, center + RS_Vector{1e5, 1e5},
                         center + RS_Vector{2e5, 1e5},
                         center + RS_Vector{3e5, 0}};
    data.fitTolerance = 1e-3;
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(110), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 110, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<LC_SplinePointsData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->splinePoints == data.splinePoints);
    CHECK(preserved->fitTolerance == data.fitTolerance);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-spline-points");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened) {
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        }
        REQUIRE(reopenedCurve);
        CHECK(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        CHECK(reopenedCurve->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::SplinePoints);
        const auto* reopenedPoints = std::get_if<LC_SplinePointsData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedPoints);
        REQUIRE(reopenedPoints->splinePoints.size() == data.splinePoints.size());
        for (std::size_t i = 0; i < data.splinePoints.size(); ++i)
            CHECK(reopenedPoints->splinePoints[i].distanceTo(data.splinePoints[i]) <= 1e-3);
        CHECK(reopenedPoints->fitTolerance == data.fitTolerance);
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker client preserves a high-origin polyline source through persistence",
          "[lc-offsetcurve][worker-client][polyline][origin][cache]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin polyline")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    const RS_Vector corner = center + RS_Vector{1e5, 0};
    const RS_Vector end = corner + RS_Vector{1e5, 0};
    const LC_OffsetPolylineData data{center, end, false,
        {RS_LineData{center, corner}, RS_LineData{corner, end}}};
    const LC_OffsetSourceGeometry source{data};
    const LC_OffsetSourceDefinition definition{source, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(111), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 111, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 1);

    auto editable = completion.nativeSource(attributes);
    REQUIRE(editable);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
          Req::Values::encodeSourceDefinition(definition));
    const auto* preserved = std::get_if<LC_OffsetPolylineData>(
        &editable->sourceDefinition()->source.value);
    REQUIRE(preserved);
    CHECK(preserved->startpoint == data.startpoint);
    CHECK(preserved->endpoint == data.endpoint);
    CHECK(preserved->segments.size() == data.segments.size());
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(editable->getData());

    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::unique_ptr<RS_Entity> persisted{editable->clone()};
    REQUIRE(persisted);
    persisted->setParent(&graphic);
    persisted->setLayer(outputLayer);
    graphic.addEntity(persisted.release());
    lc::test::OutputDirectory directory("offset-high-origin-polyline");
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : lanes) {
        const auto path = directory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        const LC_OffsetCurve* reopenedCurve = nullptr;
        for (const RS_Entity* entity : reopened) {
            if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                REQUIRE(reopenedCurve == nullptr);
                reopenedCurve = candidate;
            }
        }
        REQUIRE(reopenedCurve);
        CHECK(reopenedCurve->isConsistent());
        REQUIRE(reopenedCurve->sourceDefinition());
        CHECK(reopenedCurve->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Polyline);
        const auto* reopenedPolyline = std::get_if<LC_OffsetPolylineData>(
            &reopenedCurve->sourceDefinition()->source.value);
        REQUIRE(reopenedPolyline);
        CHECK(reopenedPolyline->startpoint.distanceTo(data.startpoint) <= 1e-3);
        CHECK(reopenedPolyline->endpoint.distanceTo(data.endpoint) <= 1e-3);
        REQUIRE(reopenedPolyline->segments.size() == data.segments.size());
        CHECK(reopenedCurve->sourceDefinition()->signedDistance == 2500.0);
        CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) ==
              cacheFingerprint);
    }
}

TEST_CASE("Worker client preserves ordinary branches for a high-origin polyline corner",
          "[lc-offsetcurve][worker-client][polyline][origin][branches]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_EntityContainer parent;
    RS_Layer layer{QStringLiteral("high-origin polyline corner")};
    RS_Line attributes{&parent, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    const RS_Vector center{1e12, -2e12};
    const RS_Vector corner = center + RS_Vector{1e5, 0};
    const RS_Vector end = corner + RS_Vector{0, 1e5};
    const LC_OffsetPolylineData data{center, end, false,
        {RS_LineData{center, corner}, RS_LineData{corner, end}}};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, 2500.0, 1e-4, false};
    REQUIRE(owned.get().submit(
        {token(112), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
        receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 112, 7);
    const auto& result = std::get<Reply::Native>(completion.reply().result);
    CAPTURE(result.engineStatus, result.refusal, result.ordinaryStatus,
            result.ordinary.size());
    REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    REQUIRE(result.ordinary.size() == 2);

    auto ordinary = completion.ordinary(attributes);
    REQUIRE(ordinary);
    REQUIRE(ordinary->size() == 2);
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* outputLayer = graphic.findLayer("0");
    REQUIRE(outputLayer);
    std::vector<const RS_Entity*> expected;
    for (auto& entity : *ordinary) {
        REQUIRE(entity);
        CHECK(entity->rtti() != RS2::EntityOffsetCurve);
        entity->setParent(&graphic);
        entity->setLayer(outputLayer);
        expected.push_back(entity.get());
        graphic.addEntity(entity.get());
        entity.release();
    }

    const auto sameGeometry = [](const RS_Entity& a, const RS_Entity& b) {
        if (a.rtti() != b.rtti()) return false;
        if (const auto* x = dynamic_cast<const RS_Spline*>(&a)) {
            const auto* y = dynamic_cast<const RS_Spline*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            if (xd.degree != yd.degree || xd.controlPoints.size() != yd.controlPoints.size() ||
                xd.knotslist != yd.knotslist || xd.weights != yd.weights)
                return false;
            for (std::size_t i = 0; i < xd.controlPoints.size(); ++i)
                if (xd.controlPoints[i].distanceTo(yd.controlPoints[i]) > 1e-3)
                    return false;
            return true;
        }
        if (const auto* x = dynamic_cast<const RS_Line*>(&a)) {
            const auto* y = dynamic_cast<const RS_Line*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            const bool same = xd.startpoint.distanceTo(yd.startpoint) <= 1e-3 &&
                              xd.endpoint.distanceTo(yd.endpoint) <= 1e-3;
            const bool reversed = xd.startpoint.distanceTo(yd.endpoint) <= 1e-3 &&
                                  xd.endpoint.distanceTo(yd.startpoint) <= 1e-3;
            return same || reversed;
        }
        return false;
    };

    lc::test::OutputDirectory directory("offset-high-origin-polyline-corner");
    const std::array<std::pair<RS2::FormatType, const char*>, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& [format, extension] : lanes) {
        const auto path = directory.file(extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, format));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        std::vector<const RS_Entity*> actual;
        for (const RS_Entity* entity : reopened) {
            if (entity->isDeleted()) continue;
            CHECK(entity->rtti() != RS2::EntityOffsetCurve);
            actual.push_back(entity);
        }
        REQUIRE(actual.size() == expected.size());
        std::vector<bool> matched(actual.size(), false);
        for (const RS_Entity* source : expected) {
            bool found = false;
            for (std::size_t i = 0; i < actual.size(); ++i) {
                if (matched[i] || !sameGeometry(*source, *actual[i])) continue;
                matched[i] = true;
                found = true;
                break;
            }
            CAPTURE(format, source->rtti());
            CHECK(found);
        }
    }
}

TEST_CASE("Worker ordinary completions materialize exact plain output with fresh identities", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt};
    RS_EntityContainer owner; RS_Layer layer{QStringLiteral("ordinary local")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 1}}};
    attributes.setLayer(&layer); attributes.setSourceHandle(91); attributes.setXDictHandle(92);
    attributes.setReactorHandles({93}); attributes.setOwnerLineage(94);
    attributes.setUserDefVar(QStringLiteral("ordinary-local"), QStringLiteral("kept"));
    const LC_OffsetCurveXData::XData foreign{
        std::make_shared<DRW_Variant>(1001, std::string("ORDINARY_FOREIGN")),
        std::make_shared<DRW_Variant>(1000, std::string("keep exactly"))};
    const auto stale = LC_OffsetCurveXData::forExport(foreign, LC_OffsetCurveXData::Definition{definition(), 0, {}});
    REQUIRE(stale); attributes.setDrwExtData(*stale);
    for (int mode = 0; mode < 5; ++mode) {
        auto input = generate(mode + 1); auto& op = std::get<Req::Generate>(input.operation);
        if (mode == 0) { op.definition.basis.center = {1e7, 0}; op.limits.outputBudget.maxDeepEntities = 31; }
        if (mode == 1 || mode == 4) op.limits.checkLimits.maxVertices = 1;
        if (mode == 2 || mode == 3) {
            const auto pi = std::acos(-1.0);
            op.definition.basis = mode == 2 ? RS_EllipseData{{0, 0}, {5, 0}, 1} :
                RS_EllipseData{{0, 0}, {100, 0}, .05, pi / 12, 7 * pi / 4, false};
            op.definition.distance = mode == 2 ? 5 : 4;
            op.definition.towardCentre = true; op.definition.relTolerance = mode == 2 ? 1e-4 : 1e-5;
        }
        if (mode == 4) op.throughPoint = RS_Vector{50, 50};
        Receipts receipts; REQUIRE(owned.get().submit(input, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.outcomes[0].has_value(); });
        const auto& receipt = completed(receipts.at(0), mode + 1, 0);
        const auto& result = std::get<Reply::Native>(receipt.reply().result);
        CHECK(result.engineRuns == 1); CHECK_FALSE(result.changed); CHECK_FALSE(receipt.native(attributes));
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        auto output = receipt.ordinary(attributes);
        if (mode == 4) { CHECK_FALSE(output); continue; }
        REQUIRE(output); REQUIRE(output->size() == result.ordinary.size());
        CHECK(output->empty() == (mode == 2));
        for (std::size_t i = 0; i < output->size(); ++i) {
            const auto& entity = *(*output)[i];
            CHECK(entity.rtti() != RS2::EntityOffsetCurve); CHECK(entity.getParent() == &owner);
            CHECK(entity.getLayer(false) == &layer); CHECK(entity.getPen(false) == attributes.getPen(false));
            CHECK(entity.getUserDefVar("ordinary-local") == QStringLiteral("kept"));
            const auto tags = LC_OffsetCurveXData::parseAndStrip(entity.getDrwExtData());
            CHECK(tags.knownCandidates == 0); REQUIRE(tags.remaining);
            REQUIRE(tags.remaining->size() == foreign.size() + 1);
            CHECK((*tags.remaining)[0] == foreign[0]); CHECK((*tags.remaining)[1] == foreign[1]);
            CHECK((*tags.remaining)[2]->code() == 1001);
            CHECK(*(*tags.remaining)[2]->content.s == LC_OffsetCurveXData::AppId);
            CHECK(entity.sourceHandle() == 0); CHECK(entity.xDictHandle() == 0);
            CHECK(entity.reactorHandles().empty()); CHECK(entity.ownerLineage() == 0);
            CHECK(entity.lineage() != attributes.lineage()); CHECK(entity.getId() != attributes.getId());
            const auto& raw = result.ordinary[i];
            if (const auto* line = std::get_if<Req::Segment>(&raw)) {
                REQUIRE(entity.rtti() == RS2::EntityLine);
                CHECK(exact(entity.getStartpoint(), line->start)); CHECK(exact(entity.getEndpoint(), line->end));
            } else {
                REQUIRE(entity.rtti() == RS2::EntitySpline);
                exactCache(static_cast<const RS_Spline&>(entity).getData(), std::get<RS_SplineData>(raw));
            }
        }
        CHECK(owner.count() == 0); CHECK(attributes.sourceHandle() == 91);
        CHECK(LC_OffsetCurveXData::parseAndStrip(attributes.getDrwExtData()).knownCandidates == 1);
    }
}

TEST_CASE("Worker client materializes self-crossing polyline regions as ordinary output only",
          "[lc-offsetcurve][worker-client][polyline][region-boundary]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("bow-tie source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    struct Profile {
        RS_Vector origin;
        double scale;
        double angle;
        bool reversed;
        double distance;
    };
    const std::array<Profile, 2> profiles{{
        {{100000, -250000}, 1.0, 0.0, false, 0.5},
        // Match the rotated, reversed high-origin fixture in the direct region test.
        {{1e9, -2e9}, 1000.0, 0.63, true, 1000.0},
    }};
    qint64 nextRequestId = 301;
    for (const auto& profile : profiles) {
        CAPTURE(profile.origin.x, profile.origin.y, profile.scale, profile.angle, profile.reversed);
        std::array<RS_Vector, 4> vertices{{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}}};
        if (profile.reversed) std::reverse(vertices.begin(), vertices.end());
        const double cosine = std::cos(profile.angle);
        const double sine = std::sin(profile.angle);
        RS_Polyline polyline;
        for (const auto& point : vertices) {
            const double x = point.x * profile.scale;
            const double y = point.y * profile.scale;
            polyline.addVertex({profile.origin.x + cosine * x - sine * y,
                                 profile.origin.y + sine * x + cosine * y});
        }
        polyline.setClosed(true);
        polyline.endPolyline();

        CHECK_FALSE(LC_OffsetSourceGeometry::capture(polyline));
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(polyline);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const auto [signedDistance, expectedOutputs] :
             {std::pair<double, std::size_t>{profile.distance, 2}, {-profile.distance, 1}}) {
            CAPTURE(signedDistance);
            const qint64 requestId = nextRequestId++;
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), requestId, 7);
            REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == expectedOutputs);
            CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(result.curve);
            CHECK_FALSE(completion.nativeSource(attributes));

            auto ordinary = completion.ordinary(attributes);
            REQUIRE(ordinary);
            REQUIRE(ordinary->size() == expectedOutputs);
            for (const auto& entity : *ordinary) {
                REQUIRE(entity);
                CHECK(entity->rtti() == RS2::EntitySpline);
                CHECK(entity->getParent() == &owner);
                CHECK(entity->getLayer(false) == &layer);
                const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                REQUIRE(spline);
                CHECK(spline->validate());
                double firstParameter = 0.0, lastParameter = 0.0;
                LC_CurveJet first, last;
                REQUIRE(spline->getParameterDomain(firstParameter, lastParameter));
                REQUIRE(spline->tryEvaluateJet(firstParameter, LC_CurveEvaluationSide::Right, first));
                REQUIRE(spline->tryEvaluateJet(lastParameter, LC_CurveEvaluationSide::Left, last));
                CHECK(first.point.distanceTo(last.point) <= 1e-5 * profile.scale);
                const double extent = 100.0 * profile.scale;
                for (const auto& point : spline->getData().controlPoints) {
                    CHECK(std::isfinite(point.x));
                    CHECK(std::isfinite(point.y));
                    CHECK(point.x > profile.origin.x - extent);
                    CHECK(point.x < profile.origin.x + extent);
                    CHECK(point.y > profile.origin.y - extent);
                    CHECK(point.y < profile.origin.y + extent);
                }
            }
            CHECK(owner.count() == 0);
        }
    }
}

TEST_CASE("Worker client handles a five-crossing polyline region",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][multi-crossing]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("five-crossing source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    std::vector<RS_Vector> points;
    for (const int index : {0, 2, 4, 1, 3}) {
        const double angle = -0.5 * M_PI + 2.0 * M_PI * index / 5.0;
        points.emplace_back(10.0 * std::cos(angle), 10.0 * std::sin(angle));
    }
    std::vector<LC_OffsetPolylineSegment> segments;
    for (std::size_t i = 0; i < points.size(); ++i)
        segments.emplace_back(RS_LineData{points[i], points[(i + 1) % points.size()]});
    const LC_OffsetSourceGeometry source{LC_OffsetPolylineData{
        points.front(), points.front(), true, std::move(segments)}};
    CHECK_FALSE(source.isWellFormed());
    REQUIRE(source.isWellFormedForGeneration());

    for (const auto [requestId, signedDistance] :
         {std::pair<qint64, double>{401, 0.2}, {402, -0.2}}) {
        const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });

        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        REQUIRE(result.ordinary.size() == 1);
        CHECK_FALSE(completion.nativeSource(attributes));
        auto ordinary = completion.ordinary(attributes);
        REQUIRE(ordinary);
        REQUIRE(ordinary->size() == 1);
        const auto* spline = dynamic_cast<const RS_Spline*>(ordinary->front().get());
        REQUIRE(spline);
        CHECK(spline->validate());
        CHECK(spline->getStartpoint().distanceTo(spline->getEndpoint()) < 0.02);
        CHECK(ordinary->front()->getParent() == &owner);
        CHECK(ordinary->front()->getLayer(false) == &layer);
    }
}

TEST_CASE("Worker client transports and persists concave polyline neck-collapse branches",
          "[lc-offsetcurve][worker-client][polyline][concave][components][persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-worker-concave-neck-collapse");
  auto &rt = runtime();
  OwnedClient owned{rt};
  const double rotation = GENERATE(0.0, 0.37);
  const double origin = GENERATE(0.0, 1e9);
  CAPTURE(rotation, origin);

  RS_Polyline sourceEntity;
  const double cosine = std::cos(rotation);
  const double sine = std::sin(rotation);
  for (const RS_Vector &point : std::vector<RS_Vector>{{0, 0},
                                                       {4, 0},
                                                       {4, 1.5},
                                                       {8, 1.5},
                                                       {8, 0},
                                                       {12, 0},
                                                       {12, 4},
                                                       {8, 4},
                                                       {8, 2.5},
                                                       {4, 2.5},
                                                       {4, 4},
                                                       {0, 4}}) {
    sourceEntity.addVertex({origin + point.x * cosine - point.y * sine,
                            -origin + point.x * sine + point.y * cosine});
  }
  sourceEntity.setClosed(true);
  sourceEntity.endPolyline();
  const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
  REQUIRE(source);
  REQUIRE(source->isWellFormed());

  struct Lane {
    RS2::FormatType format;
    const char *extension;
  };
  const std::array<Lane, 5> lanes{{
      {RS2::FormatDXFRW14, "r14.dxf"},
      {RS2::FormatDXFRW2000, "r2000.dxf"},
      {RS2::FormatDWG, "r2000.dwg"},
      {RS2::FormatDXFRW2018, "r2018.dxf"},
      {RS2::FormatDWG2018, "r2018.dwg"},
  }};
#ifdef DWGSUPPORT
  QString libreDwgReader = qEnvironmentVariable("DWGREAD");
  if (libreDwgReader.isEmpty())
    libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

  const qint64 requestId = 2101;
  const double signedDistance = .6;
  CAPTURE(signedDistance);
  const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
  const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
  Receipts receipts;
  REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
  rt.until([&] { return receipts.calls[0] != 0; });
  const auto &completion = completed(receipts.at(0), requestId, 7);
  const auto &generated = std::get<Reply::Native>(completion.reply().result);
  REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
  REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
  CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
  CHECK_FALSE(generated.curve);
  REQUIRE_FALSE(generated.ordinary.empty());

  auto directSource = source->makeGenerationEntity();
  REQUIRE(directSource);
  const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
  REQUIRE(options);
  CHECK(options->mode == LC_CurveOffsetMode::RegionBoundary);
  const LC_OffsetSourceDefinition outwardDefinition{*source, -signedDistance, 1e-4, false};
  const auto outwardOptions =
      LC_OffsetWorkerTolerance::directOptions(outwardDefinition, *directSource);
  REQUIRE(outwardOptions);
  CHECK(outwardOptions->mode == LC_CurveOffsetMode::Direct);
  const LC_CurveOffsetSide side = signedDistance > 0.0
                                      ? LC_CurveOffsetSide::Left
                                      : LC_CurveOffsetSide::Right;
  const auto direct = LC_CurveOffset::buildDirectBranches(
      *directSource,
      LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), *options,
      LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
  CHECK(direct.branches.size() == (signedDistance > 0.0 ? 2u : 1u));
  CHECK(direct.branches.size() == generated.ordinary.size());
  const auto materialized = LC_CurveOffset::materializeBranches(
      *directSource, direct, *options,
      LC_CurveOffset::makeDirectSourceBudget());
  REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
  REQUIRE(materialized.entities.size() == generated.ordinary.size());

  const auto checkSplineSets = [](const std::vector<RS_SplineData> &actual,
                                  const std::vector<RS_SplineData> &expected) {
    REQUIRE(actual.size() == expected.size());
    std::vector<bool> matched(actual.size(), false);
    for (const RS_SplineData &expectedData : expected) {
      RS_Spline expectedSpline{nullptr, expectedData};
      std::size_t best = actual.size();
      double bestEndpointDistance = std::numeric_limits<double>::infinity();
      for (std::size_t i = 0; i < actual.size(); ++i) {
        if (matched[i])
          continue;
        RS_Spline actualSpline{nullptr, actual[i]};
        const double endpointDistance =
            std::min(actualSpline.getStartpoint().distanceTo(expectedSpline.getStartpoint()) +
                         actualSpline.getEndpoint().distanceTo(expectedSpline.getEndpoint()),
                     actualSpline.getStartpoint().distanceTo(expectedSpline.getEndpoint()) +
                         actualSpline.getEndpoint().distanceTo(expectedSpline.getStartpoint()));
        if (endpointDistance < bestEndpointDistance) {
          best = i;
          bestEndpointDistance = endpointDistance;
        }
      }
      REQUIRE(best < actual.size());
      matched[best] = true;
      const RS_SplineData &actualData = actual[best];
      CHECK(actualData.degree == expectedData.degree);
      CHECK(actualData.knotslist == expectedData.knotslist);
      CHECK(actualData.weights == expectedData.weights);
      REQUIRE(actualData.controlPoints.size() == expectedData.controlPoints.size());
      double maxControlPointDelta = 0.0;
      for (std::size_t i = 0; i < actualData.controlPoints.size(); ++i) {
        maxControlPointDelta = std::max(
            maxControlPointDelta,
            actualData.controlPoints[i].distanceTo(expectedData.controlPoints[i]));
      }
      CHECK(maxControlPointDelta < 0.02);
    }
  };

  std::vector<RS_SplineData> expectedSplines;
  for (const auto &entity : materialized.entities) {
    const auto *spline = dynamic_cast<const RS_Spline *>(entity.get());
    REQUIRE(spline);
    expectedSplines.push_back(spline->getData());
  }
  std::vector<RS_SplineData> workerSplines;
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_Layer *outputLayer = graphic.findLayer("0");
  REQUIRE(outputLayer);
  for (const auto &output : generated.ordinary) {
    const auto *data = std::get_if<RS_SplineData>(&output);
    REQUIRE(data);
    RS_Spline spline{nullptr, *data};
    REQUIRE(spline.validate());
    CHECK(spline.getStartpoint().distanceTo(spline.getEndpoint()) < 0.02);
    workerSplines.push_back(spline.getData());
    auto *entity = new RS_Spline(&graphic, *data);
    entity->setLayer(outputLayer);
    graphic.addEntity(entity);
  }
  checkSplineSets(workerSplines, expectedSplines);
  auto nativeCurve = completion.nativeSource(graphic);
  REQUIRE(nativeCurve);
  CHECK(nativeCurve->isConsistent());
  REQUIRE(nativeCurve->sourceDefinition());
  CHECK(nativeCurve->sourceDefinition()->source.kind() ==
        LC_OffsetSourceGeometry::Kind::Polyline);
  RS_SplineData combinedCache;
  REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, combinedCache));
  CHECK(RS_Spline::geometryFingerprint(nativeCurve->getData()) ==
        RS_Spline::geometryFingerprint(combinedCache));

  for (const Lane &lane : lanes) {
    const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty() &&
        (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
      QProcess reader;
      reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
      REQUIRE(reader.waitForStarted());
      REQUIRE(reader.waitForFinished(30000));
      INFO(reader.readAllStandardError().toStdString());
      REQUIRE(reader.exitStatus() == QProcess::NormalExit);
      REQUIRE(reader.exitCode() == 0);
      const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
      REQUIRE(document.isObject());
      const QJsonArray objects = document.object().value("OBJECTS").toArray();
      CHECK(std::count_if(objects.begin(), objects.end(), [](const QJsonValue &object) {
              return object.toObject().value("entity").toString() == "SPLINE";
            }) == 2);
    }
#endif
    for (int pass = 0; pass < 2; ++pass) {
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
      std::vector<RS_SplineData> reopenedSplines;
      for (const RS_Entity *entity : reopened) {
        if (entity->isDeleted())
          continue;
        REQUIRE(entity->rtti() == RS2::EntitySpline);
        const auto *spline = dynamic_cast<const RS_Spline *>(entity);
        REQUIRE(spline);
        reopenedSplines.push_back(spline->getData());
      }
      checkSplineSets(reopenedSplines, expectedSplines);
      if (pass == 0)
        REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
    }
  }
}

TEST_CASE("Worker client persists concave mixed-bulge native offsets",
          "[lc-offsetcurve][worker-client][polyline][mixed-bulge][cache][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-concave-mixed-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    const double rotation = GENERATE(0.0, 0.37);
    const double origin = GENERATE(0.0, 1e9);
    CAPTURE(rotation, origin);

    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 0}, 0.2);
    sourceEntity.addVertex({8, 0}, -0.2);
    sourceEntity.addVertex({8, 6});
    sourceEntity.addVertex({0, 6});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    if (rotation != 0.0)
        sourceEntity.rotate({0, 0}, rotation);
    if (origin != 0.0)
        sourceEntity.move({origin, -origin});
    const auto source = LC_OffsetSourceGeometry::capture(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    constexpr qint64 requestId = 2110;
    const double signedDistance = GENERATE(-.25, .25);
    CAPTURE(rotation, origin, signedDistance);
    const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
    const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
    Receipts receipts;
    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), requestId, 7);
    const auto& generated = std::get<Reply::Native>(completion.reply().result);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
    CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    REQUIRE(generated.ordinary.size() == 1);
    const auto* ordinaryData = std::get_if<RS_SplineData>(&generated.ordinary.front());
    REQUIRE(ordinaryData);

    auto directSource = source->makeEntity();
    REQUIRE(directSource);
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
    REQUIRE(options);
    CHECK(options->mode == (signedDistance > 0.0
                                ? LC_CurveOffsetMode::RegionBoundary
                                : LC_CurveOffsetMode::Direct));
    const auto direct = LC_CurveOffset::buildDirectBranches(
        *directSource,
        LC_CurveOffset::makeSideRequest(signedDistance > 0.0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
    const auto materialized = LC_CurveOffset::materializeBranches(
        *directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(materialized.entities.size() == 1);
    const auto* directSpline = dynamic_cast<const RS_Spline*>(materialized.entities.front().get());
    REQUIRE(directSpline);
    const RS_SplineData& directData = directSpline->getData();
    CHECK(ordinaryData->degree == directData.degree);
    CHECK(ordinaryData->knotslist == directData.knotslist);
    CHECK(ordinaryData->weights == directData.weights);
    REQUIRE(ordinaryData->controlPoints.size() == directData.controlPoints.size());
    double maxControlPointDelta = 0.0;
    for (std::size_t i = 0; i < ordinaryData->controlPoints.size(); ++i) {
        maxControlPointDelta = std::max(maxControlPointDelta,
            ordinaryData->controlPoints[i].distanceTo(directData.controlPoints[i]));
    }
    CAPTURE(maxControlPointDelta);
    CHECK(maxControlPointDelta < 0.02);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_Layer* layer = graphic.findLayer("0");
    REQUIRE(layer);
    auto* ordinary = new RS_Spline(&graphic, *ordinaryData);
    ordinary->setLayer(layer);
    graphic.addEntity(ordinary);
    auto nativeCurve = completion.nativeSource(graphic);
    REQUIRE(nativeCurve);
    REQUIRE(nativeCurve->isConsistent());
    REQUIRE(nativeCurve->sourceDefinition());
    CHECK(nativeCurve->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    CHECK(nativeCurve->sourceDefinition()->signedDistance == signedDistance);
    const auto cacheFingerprint = RS_Spline::geometryFingerprint(nativeCurve->getData());
    nativeCurve->setLayer(layer);
    graphic.addEntity(nativeCurve.release());

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const Lane& lane : lanes) {
        const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
        REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
        for (int pass = 0; pass < 2; ++pass) {
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            const LC_OffsetCurve* reopenedCurve = nullptr;
            for (const RS_Entity* entity : reopened) {
                if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(entity)) {
                    REQUIRE(reopenedCurve == nullptr);
                    reopenedCurve = candidate;
                }
            }
            REQUIRE(reopenedCurve);
            CHECK(reopenedCurve->isConsistent());
            REQUIRE(reopenedCurve->sourceDefinition());
            CHECK(reopenedCurve->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Polyline);
            CHECK(reopenedCurve->sourceDefinition()->signedDistance == signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedCurve->getData()) == cacheFingerprint);
            if (pass == 0)
                REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
        }
    }
}

TEST_CASE("Worker client generates crossing mixed-bulge polyline regions",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-crossing-mixed-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    const double secondArcBulge = GENERATE(0.01, 0.1, 0.15, 0.25);
    CAPTURE(secondArcBulge);
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("mixed-bulge source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);
    RS_Polyline oracleSource;
    oracleSource.addVertex({20, 10});
    oracleSource.addVertex({20, -10}, -0.5);
    oracleSource.addVertex({-20, 10}, secondArcBulge);
    oracleSource.addVertex({-20, -10});
    oracleSource.setClosed(true);
    oracleSource.endPolyline();

    constexpr double rotation = 0.37;
    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    struct SourceFrame {
        RS_Vector translation;
        bool reflected;
        bool reversed;
    };
    const std::array<SourceFrame, 7> frames{{
        {{0.0, 0.0}, false, false},
        {{1e6, -2e6}, false, false},
        {{1e9, -2e9}, false, false},
        {{1e12, -2e12}, false, false},
        {{1e6, -2e6}, true, false},
        {{1e6, -2e6}, false, true},
        {{1e9, -2e9}, true, true},
    }};
    std::array<std::vector<RS_SplineData>, 2> originBranches;
    qint64 requestId = secondArcBulge < 0.05 ? 501
                       : secondArcBulge < 0.125 ? 1501
                       : secondArcBulge < 0.2 ? 2501
                                               : 3501;
    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
        const SourceFrame sourceFrame = frames[frame];
        const RS_Vector translation = sourceFrame.translation;
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, -0.5);
        sourceEntity.addVertex({-20, 10}, secondArcBulge);
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (sourceFrame.reflected)
            sourceEntity.mirror({0, 0}, {1, 0});
        if (sourceFrame.reversed)
            sourceEntity.revertDirection();
        if (frame > 0) {
            sourceEntity.rotate({0, 0}, rotation);
            sourceEntity.move(translation);
        }
        INFO("frame=" << frame << " reflected=" << sourceFrame.reflected
                       << " reversed=" << sourceFrame.reversed);
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (std::size_t side = 0; side < 2; ++side, ++requestId) {
            const double signedDistance = side == 0 ? 0.5 : -0.5;
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            auto liveSource = source->makeGenerationEntity();
            REQUIRE(liveSource);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *liveSource);
            if (frame == 3) {
                REQUIRE_FALSE(directOptions);
                const Req::Request refusalRequest{
                    token(requestId), Req::GenerateSource{definition, {}}};
                const auto refusalBytes = Req::encode(refusalRequest);
                REQUIRE(refusalBytes);
                const auto decodedRefusal = Req::decode(*refusalBytes);
                REQUIRE(decodedRefusal);
                Receipts refusalReceipts;
                REQUIRE(owned.get().submit(refusalRequest, Client::Mode::Commit,
                                           refusalReceipts.into(0)));
                rt.until([&] { return refusalReceipts.calls[0] != 0; });
                const auto& refusalCompletion = completed(
                    refusalReceipts.at(0), requestId, 7);
                REQUIRE(std::holds_alternative<Reply::Native>(
                    refusalCompletion.reply().result));
                const auto& refusal = std::get<Reply::Native>(
                    refusalCompletion.reply().result);
                CHECK(refusal.refusal == LC_OffsetCurveRefusal::InvalidInput);
                CHECK(refusal.engineRuns == 0);
                CHECK(refusal.ordinaryStatus == Reply::OrdinaryStatus::None);
                CHECK(refusal.ordinary.empty());
                CHECK_FALSE(refusal.curve);
                CHECK(owner.count() == 0);
                continue;
            }
            REQUIRE(directOptions);
            const double frameComparisonTolerance =
                2.5 * directOptions->tolerance.requestedGeometry;
            const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));
            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), requestId, 7);
            REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            INFO("frame=" << frame << " signedDistance=" << signedDistance << " status="
                           << (result.engineStatus ? static_cast<int>(*result.engineStatus) : -1));
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            CHECK(result.ordinary.size() == (signedDistance > 0.0 ? 2u : 1u));
            CHECK_FALSE(result.curve);
            CHECK_FALSE(completion.nativeSource(attributes));

            auto ordinary = completion.ordinary(attributes);
            REQUIRE(ordinary);
            REQUIRE(ordinary->size() == result.ordinary.size());
            std::vector<RS_SplineData> branches;
            for (const auto& entity : *ordinary) {
                REQUIRE(entity);
                REQUIRE(entity->rtti() == RS2::EntitySpline);
                CHECK(entity->getParent() == &owner);
                CHECK(entity->getLayer(false) == &layer);
                const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
                REQUIRE(spline);
                CHECK(spline->validate());
                branches.push_back(spline->getData());
            }
            CHECK(owner.count() == 0);

            for (const RS_SplineData& branch : branches) {
                const RS_Spline branchSpline{nullptr, branch};
                double start = 0.0;
                double end = 0.0;
                REQUIRE(branchSpline.getParameterDomain(start, end));
                constexpr int sourceDistanceSamples = 256;
                for (int sample = 0; sample <= sourceDistanceSamples; ++sample) {
                    const double fraction = static_cast<double>(sample) /
                                            sourceDistanceSamples;
                    RS_Vector point = branchSpline.getPointAt(
                        start + (end - start) * fraction);
                    if (frame > 0)
                        point = (point - translation).rotated(-rotation);
                    if (sourceFrame.reflected)
                        point.y = -point.y;
                    double bestOffsetDistanceError = std::numeric_limits<double>::infinity();
                    for (const RS_Entity* sourceSegment : oracleSource.getEntityList()) {
                        const RS_Vector nearest = sourceSegment->getNearestPointOnEntity(point, true);
                        bestOffsetDistanceError = std::min(
                            bestOffsetDistanceError,
                            std::abs(nearest.distanceTo(point) - std::abs(signedDistance)));
                    }
                    CAPTURE(frame, signedDistance, sample, bestOffsetDistanceError);
                    CHECK(bestOffsetDistanceError <= frameComparisonTolerance);
                }
            }

            RS_Graphic graphic;
            graphic.initForNewDocument();
            RS_Layer* outputLayer = graphic.findLayer("0");
            REQUIRE(outputLayer);
            for (const auto& branch : branches) {
                auto* spline = new RS_Spline(&graphic, branch);
                spline->setLayer(outputLayer);
                graphic.addEntity(spline);
            }

            const auto sampledCurveError = [](const RS_SplineData& expectedData,
                                              const RS_Spline& actualSpline) {
                const RS_Spline expectedSpline{nullptr, expectedData};
                double expectedStart = 0.0;
                double expectedEnd = 0.0;
                double actualStart = 0.0;
                double actualEnd = 0.0;
                REQUIRE(expectedSpline.getParameterDomain(expectedStart, expectedEnd));
                REQUIRE(actualSpline.getParameterDomain(actualStart, actualEnd));
                constexpr int sampleIntervals = 256;
                double maxError = 0.0;
                for (int sample = 0; sample <= sampleIntervals; ++sample) {
                    const double fraction = static_cast<double>(sample) / sampleIntervals;
                    const RS_Vector expectedPoint = expectedSpline.getPointAt(
                        expectedStart + (expectedEnd - expectedStart) * fraction);
                    const RS_Vector actualPoint = actualSpline.getPointAt(
                        actualStart + (actualEnd - actualStart) * fraction);
                    maxError = std::max(maxError, expectedPoint.distanceTo(actualPoint));
                }
                return maxError;
            };

            for (const Lane& lane : lanes) {
                const auto path = directory.file(
                    std::to_string(requestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                for (int pass = 0; pass < 2; ++pass) {
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<const RS_Spline*> reopenedBranches;
                    for (const RS_Entity* entity : reopened) {
                        if (const auto* spline = dynamic_cast<const RS_Spline*>(entity))
                            reopenedBranches.push_back(spline);
                    }
                    REQUIRE(reopenedBranches.size() == branches.size());
                    for (const RS_Spline* spline : reopenedBranches)
                        REQUIRE(spline->validate());
                    double bestPairingError = std::numeric_limits<double>::infinity();
                    if (branches.size() == 1) {
                        bestPairingError = sampledCurveError(branches[0],
                                                             *reopenedBranches[0]);
                    } else {
                        const double sameOrder = std::max(
                            sampledCurveError(branches[0], *reopenedBranches[0]),
                            sampledCurveError(branches[1], *reopenedBranches[1]));
                        const double swappedOrder = std::max(
                            sampledCurveError(branches[0], *reopenedBranches[1]),
                            sampledCurveError(branches[1], *reopenedBranches[0]));
                        bestPairingError = std::min(sameOrder, swappedOrder);
                    }
                    CAPTURE(frame, signedDistance, lane.extension, pass,
                            bestPairingError);
                    CHECK(bestPairingError <= frameComparisonTolerance);
                    if (pass == 0)
                        REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
                }
            }

            if (frame == 0) {
                originBranches[side] = branches;
            } else {
                REQUIRE(originBranches[side].size() == branches.size());
                const auto maxSampleError = [&](const RS_SplineData& expected,
                                                const RS_SplineData& actual) {
                    RS_Spline expectedEntity{nullptr, expected};
                    RS_Spline actualEntity{nullptr, actual};
                    double expectedStart = 0.0;
                    double expectedEnd = 0.0;
                    double actualStart = 0.0;
                    double actualEnd = 0.0;
                    REQUIRE(expectedEntity.getParameterDomain(expectedStart, expectedEnd));
                    REQUIRE(actualEntity.getParameterDomain(actualStart, actualEnd));
                    constexpr int sampleIntervals = 4096;
                    std::vector<RS_Vector> expectedPoints;
                    std::vector<RS_Vector> actualPoints;
                    expectedPoints.reserve(sampleIntervals + 1);
                    actualPoints.reserve(sampleIntervals + 1);
                    for (int sample = 0; sample <= sampleIntervals; ++sample) {
                        const double fraction = static_cast<double>(sample) / sampleIntervals;
                        expectedPoints.push_back(expectedEntity.getPointAt(
                            expectedStart + (expectedEnd - expectedStart) * fraction));
                        RS_Vector point = actualEntity.getPointAt(
                            actualStart + (actualEnd - actualStart) * fraction);
                        if (frame > 0)
                            point = (point - translation).rotated(-rotation);
                        if (sourceFrame.reflected)
                            point.y = -point.y;
                        actualPoints.push_back(point);
                    }
                    const auto pointSegmentDistance = [](const RS_Vector& point,
                                                         const RS_Vector& start,
                                                         const RS_Vector& end) {
                        const RS_Vector segment = end - start;
                        const double lengthSquared = segment.squared();
                        if (lengthSquared == 0.0)
                            return (point - start).magnitude();
                        const double fraction = std::clamp(
                            (point - start).dotP(segment) / lengthSquared, 0.0, 1.0);
                        return (point - (start + segment * fraction)).magnitude();
                    };
                    const auto directedDistance = [&](const std::vector<RS_Vector>& points,
                                                      const std::vector<RS_Vector>& polyline) {
                        double maximum = 0.0;
                        for (const RS_Vector& point : points) {
                            double nearest = std::numeric_limits<double>::infinity();
                            for (std::size_t segment = 1; segment < polyline.size(); ++segment)
                                nearest = std::min(nearest, pointSegmentDistance(
                                    point, polyline[segment - 1], polyline[segment]));
                            maximum = std::max(maximum, nearest);
                        }
                        return maximum;
                    };
                    return std::max(directedDistance(expectedPoints, actualPoints),
                                    directedDistance(actualPoints, expectedPoints));
                };
                double pairingError = std::numeric_limits<double>::infinity();
                if (branches.size() == 1) {
                    pairingError = maxSampleError(originBranches[side].front(), branches.front());
                } else {
                    const double sameOrder = std::max(
                        maxSampleError(originBranches[side][0], branches[0]),
                        maxSampleError(originBranches[side][1], branches[1]));
                    const double swappedOrder = std::max(
                        maxSampleError(originBranches[side][0], branches[1]),
                        maxSampleError(originBranches[side][1], branches[0]));
                    pairingError = std::min(sameOrder, swappedOrder);
                }
                CHECK(pairingError <= frameComparisonTolerance);
            }

            const auto& firstBranch = std::get<RS_SplineData>(result.ordinary.front());
            const Req::Request validationRequest{
                token(requestId + 10), Req::ValidateSourceCache{firstBranch, definition, {}}};
            CHECK_FALSE(Req::encode(validationRequest));
        }
    }
}

TEST_CASE("Worker client persists major-bulge polyline offsets",
          "[lc-offsetcurve][worker-client][polyline][major-bulge][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-major-bulge");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("major-bulge source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 0}, 2.0);
    sourceEntity.addVertex({10, 0}, -0.2);
    sourceEntity.addVertex({10, 10});
    sourceEntity.addVertex({0, 10});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};

    qint64 requestId = 1801;
    bool matrixHasSpline = false;
    for (const double signedDistance : {0.25, 0.5, -0.25, -0.5}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        const auto encoded = Req::encode(request);
        REQUIRE(encoded);
        const auto decoded = Req::decode(*encoded);
        REQUIRE(decoded);
        CHECK(Req::admitted(*decoded));

        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        REQUIRE_FALSE(result.ordinary.empty());
        CHECK_FALSE(result.curve);

        auto directSource = source->makeGenerationEntity();
        REQUIRE(directSource);
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
        REQUIRE(options);
        const auto direct = LC_CurveOffset::buildDirectBranches(
            *directSource,
            LC_CurveOffset::makeSideRequest(
                signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const auto materialized = LC_CurveOffset::materializeBranches(
            *directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinary.size() == materialized.entities.size());
        auto workerEntities = completion.ordinary(attributes);
        REQUIRE(workerEntities);
        REQUIRE(workerEntities->size() == result.ordinary.size());

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* outputLayer = new RS_Layer("Offset");
        graphic.addLayer(outputLayer);
        struct ExpectedEntity {
            RS2::EntityType type;
            RS_Vector start;
            RS_Vector end;
            std::uint64_t splineFingerprint{};
        };
        std::vector<ExpectedEntity> expected;
        for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
            RS_Entity* actual = workerEntities->at(branch).get();
            RS_Entity* directEntity = materialized.entities[branch].get();
            REQUIRE(actual);
            REQUIRE(directEntity);
            REQUIRE(actual->rtti() == directEntity->rtti());
            ExpectedEntity receipt{actual->rtti(), {}, {}, 0};
            if (actual->rtti() == RS2::EntityLine) {
                const auto* line = dynamic_cast<const RS_Line*>(actual);
                const auto* directLine = dynamic_cast<const RS_Line*>(directEntity);
                REQUIRE(line);
                REQUIRE(directLine);
                receipt.start = line->getStartpoint();
                receipt.end = line->getEndpoint();
                CHECK(receipt.start.distanceTo(directLine->getStartpoint()) == 0.0);
                CHECK(receipt.end.distanceTo(directLine->getEndpoint()) == 0.0);
            } else {
                REQUIRE(actual->rtti() == RS2::EntitySpline);
                matrixHasSpline = true;
                const auto* spline = dynamic_cast<const RS_Spline*>(actual);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directEntity);
                REQUIRE(spline);
                REQUIRE(directSpline);
                REQUIRE(spline->validate());
                receipt.splineFingerprint =
                    RS_Spline::geometryFingerprint(spline->getData());
                CHECK(receipt.splineFingerprint ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
            }
            expected.push_back(receipt);

            std::unique_ptr<RS_Entity> persisted{actual->clone()};
            REQUIRE(persisted);
            persisted->setParent(&graphic);
            persisted->setLayer(outputLayer);
            graphic.addEntity(persisted.release());
        }

        for (const Lane& lane : lanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                continue;
#endif
            const auto path = directory.file(
                std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            for (int pass = 0; pass < 2; ++pass) {
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<ExpectedEntity> actualEntities;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted())
                        continue;
                    ExpectedEntity receipt{entity->rtti(), {}, {}, 0};
                    if (entity->rtti() == RS2::EntityLine) {
                        const auto* line = dynamic_cast<const RS_Line*>(entity);
                        REQUIRE(line);
                        receipt.start = line->getStartpoint();
                        receipt.end = line->getEndpoint();
                    } else {
                        REQUIRE(entity->rtti() == RS2::EntitySpline);
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        receipt.splineFingerprint =
                            RS_Spline::geometryFingerprint(spline->getData());
                    }
                    actualEntities.push_back(receipt);
                }
                REQUIRE(actualEntities.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i) {
                    CHECK(actualEntities[i].type == expected[i].type);
                    if (expected[i].type == RS2::EntityLine) {
                        CHECK(actualEntities[i].start.distanceTo(expected[i].start) < 1e-10);
                        CHECK(actualEntities[i].end.distanceTo(expected[i].end) < 1e-10);
                    } else {
                        CHECK(actualEntities[i].splineFingerprint ==
                              expected[i].splineFingerprint);
                    }
                }
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        ++requestId;
    }
    // Region-boundary assembly may encode straight spans as part of a spline.
    // Entity-by-entity parity above verifies the representation that was produced.
    CHECK(matrixHasSpline);
}

TEST_CASE("Worker client persists rounded closed-polyline region offsets",
          "[lc-offsetcurve][worker-client][polyline][curved-boundary][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-rounded-region");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("rounded region source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    constexpr double quarterBulge = 0.4142135623730950488;
    RS_Polyline sourceEntity;
    sourceEntity.addVertex({0, 1}, quarterBulge);
    sourceEntity.addVertex({1, 0});
    sourceEntity.addVertex({3, 0}, quarterBulge);
    sourceEntity.addVertex({4, 1});
    sourceEntity.addVertex({4, 3}, quarterBulge);
    sourceEntity.addVertex({3, 4});
    sourceEntity.addVertex({1, 4}, quarterBulge);
    sourceEntity.addVertex({0, 3});
    sourceEntity.setClosed(true);
    sourceEntity.endPolyline();
    const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
    REQUIRE(source);
    REQUIRE(source->isWellFormed());

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};

    qint64 requestId = 1901;
    for (const double signedDistance : {-0.2, 0.2}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
        const Req::Request request{token(requestId), Req::GenerateSource{definition, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& generated = std::get<Reply::Native>(completion.reply().result);
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());
        const auto workerEntities = completion.ordinary(attributes);
        REQUIRE(workerEntities);

        auto directSource = source->makeGenerationEntity();
        REQUIRE(directSource);
        const auto* polylineData = std::get_if<LC_OffsetPolylineData>(&source->value);
        REQUIRE(polylineData);
        bool hasCircularSegments = false;
        if (const auto* polyline = dynamic_cast<const RS_Polyline*>(directSource.get())) {
            for (const RS_Entity* child : *polyline) {
                hasCircularSegments = hasCircularSegments || dynamic_cast<const RS_Arc*>(child) != nullptr;
            }
        }
        const bool selfIntersectingPolyline = LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *directSource);
        const bool keepWorldFrame = hasCircularSegments && selfIntersectingPolyline;
        const RS_Vector outputTranslation = keepWorldFrame ? RS_Vector{0, 0} : polylineData->startpoint;
        directSource->move({-outputTranslation.x, -outputTranslation.y});
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
        REQUIRE(options);
        const LC_CurveOffsetSide side = options->mode == LC_CurveOffsetMode::RegionBoundary
            ? (selfIntersectingPolyline && signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left)
            : (signedDistance > 0.0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right);
        const auto direct =
            LC_CurveOffset::buildDirectBranches(*directSource, LC_CurveOffset::makeSideRequest(side, std::abs(signedDistance)), *options,
                                                LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const auto materialized =
            LC_CurveOffset::materializeBranches(*directSource, direct, *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
        for (const auto& entity : materialized.entities) {
            REQUIRE(entity);
            entity->move(outputTranslation);
        }
        REQUIRE(workerEntities->size() == materialized.entities.size());
        REQUIRE(generated.ordinary.size() == materialized.entities.size());

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        const Req::Request validation{token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}};
        Receipts validationReceipts;
        REQUIRE(owned.get().submit(validation, Client::Mode::Commit, validationReceipts.into(0)));
        rt.until([&] { return validationReceipts.calls[0] != 0; });
        const auto& validationCompletion = completed(validationReceipts.at(0), requestId + 1, 8);
        const auto& validated = std::get<Reply::Native>(validationCompletion.reply().result);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* outputLayer = new RS_Layer("Offset");
        graphic.addLayer(outputLayer);
        struct ExpectedEntity {
            RS2::EntityType type;
            RS_Vector start;
            RS_Vector end;
            std::uint64_t splineFingerprint{};
        };
        std::vector<ExpectedEntity> expected;
        for (std::size_t i = 0; i < workerEntities->size(); ++i) {
            RS_Entity* actual = workerEntities->at(i).get();
            RS_Entity* directEntity = materialized.entities[i].get();
            REQUIRE(actual);
            REQUIRE(directEntity);
            REQUIRE(actual->rtti() == directEntity->rtti());
            CAPTURE(signedDistance, i, actual->getStartpoint(), actual->getEndpoint(), directEntity->getStartpoint(),
                    directEntity->getEndpoint());
            ExpectedEntity record{actual->rtti(), {}, {}, 0};
            if (actual->rtti() == RS2::EntityLine) {
                const auto* line = dynamic_cast<const RS_Line*>(actual);
                const auto* directLine = dynamic_cast<const RS_Line*>(directEntity);
                REQUIRE(line);
                REQUIRE(directLine);
                record.start = line->getStartpoint();
                record.end = line->getEndpoint();
                CHECK(record.start.distanceTo(directLine->getStartpoint()) == 0.0);
                CHECK(record.end.distanceTo(directLine->getEndpoint()) == 0.0);
            }
            else {
                REQUIRE(actual->rtti() == RS2::EntitySpline);
                const auto* spline = dynamic_cast<const RS_Spline*>(actual);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directEntity);
                REQUIRE(spline);
                REQUIRE(directSpline);
                REQUIRE(spline->validate());
                record.splineFingerprint = RS_Spline::geometryFingerprint(spline->getData());
                const auto sampleSpline = [](const RS_Spline& value) {
                    std::vector<RS_Vector> points;
                    double start = 0.0;
                    double end = 0.0;
                    if (!value.getParameterDomain(start, end))
                        return points;
                    constexpr int sampleCount = 1024;
                    points.reserve(sampleCount - 1);
                    for (int sample = 1; sample < sampleCount; ++sample) {
                        LC_CurveJet jet;
                        const double fraction = static_cast<double>(sample) / sampleCount;
                        if (!value.tryEvaluateJet(start + (end - start) * fraction, LC_CurveEvaluationSide::Interior, jet)) {
                            return std::vector<RS_Vector>{};
                        }
                        points.push_back(jet.point);
                    }
                    return points;
                };
                const auto directedPolylineDistance = [](const std::vector<RS_Vector>& from, const std::vector<RS_Vector>& to) {
                    if (from.empty() || to.size() < 2)
                        return RS_MAXDOUBLE;
                    double maximum = 0.0;
                    for (std::size_t i = 0; i < from.size(); i += 4) {
                        double nearest = RS_MAXDOUBLE;
                        for (std::size_t j = 1; j < to.size(); ++j) {
                            const RS_Vector a = to[j - 1];
                            const RS_Vector delta = to[j] - a;
                            const double lengthSquared = delta.x * delta.x + delta.y * delta.y;
                            if (!(lengthSquared > 0.0))
                                continue;
                            const RS_Vector offset = from[i] - a;
                            const double projection = std::clamp((offset.x * delta.x + offset.y * delta.y) / lengthSquared, 0.0, 1.0);
                            nearest = std::min(nearest, from[i].distanceTo(a + delta * projection));
                        }
                        maximum = std::max(maximum, nearest);
                    }
                    return maximum;
                };
                const auto workerSamples = sampleSpline(*spline);
                const auto directSamples = sampleSpline(*directSpline);
                REQUIRE(workerSamples.size() == directSamples.size());
                const double parityTolerance = 2.0 * options->tolerance.requestedGeometry;
                CHECK(directedPolylineDistance(workerSamples, directSamples) <= parityTolerance);
                CHECK(directedPolylineDistance(directSamples, workerSamples) <= parityTolerance);
            }
            expected.push_back(record);

            std::unique_ptr<RS_Entity> persisted{actual->clone()};
            REQUIRE(persisted);
            persisted->setParent(&graphic);
            persisted->setLayer(outputLayer);
            graphic.addEntity(persisted.release());
        }

        for (const Lane& lane : lanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                continue;
#endif
            const auto path = directory.file(std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            for (int pass = 0; pass < 2; ++pass) {
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<ExpectedEntity> actual;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted())
                        continue;
                    ExpectedEntity record{entity->rtti(), {}, {}, 0};
                    if (entity->rtti() == RS2::EntityLine) {
                        const auto* line = dynamic_cast<const RS_Line*>(entity);
                        REQUIRE(line);
                        record.start = line->getStartpoint();
                        record.end = line->getEndpoint();
                    }
                    else {
                        REQUIRE(entity->rtti() == RS2::EntitySpline);
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        record.splineFingerprint = RS_Spline::geometryFingerprint(spline->getData());
                    }
                    actual.push_back(record);
                }
                REQUIRE(actual.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i) {
                    CHECK(actual[i].type == expected[i].type);
                    if (expected[i].type == RS2::EntityLine) {
                        CHECK(actual[i].start.distanceTo(expected[i].start) < 1e-10);
                        CHECK(actual[i].end.distanceTo(expected[i].end) < 1e-10);
                    }
                    else {
                        CHECK(actual[i].splineFingerprint == expected[i].splineFingerprint);
                    }
                }
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        requestId += 2;
    }
}

TEST_CASE("Worker client validates mixed-frame positive-bulge region outcomes",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge][outcomes]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-positive-bulge-frames");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_Line attributes{nullptr, RS_LineData{{0, 0}, {1, 0}}};

    struct Frame {
        const char* name;
        bool rotate;
        bool translate;
    };
    constexpr std::array<Frame, 4> frames{{
        {"identity", false, false},
        {"rotation-only", true, false},
        {"translation-only", false, true},
        {"combined", true, true},
    }};

    qint64 requestId = 601;
    for (const Frame& frame : frames) {
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, 0.5);
        sourceEntity.addVertex({-20, 10});
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (frame.rotate) {
            sourceEntity.rotate({0, 0}, M_PI / 7.0);
        }
        if (frame.translate) {
            sourceEntity.move({123.25, -2000000.5});
        }
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const double signedDistance : {0.5, -0.5}) {
            const qint64 currentRequestId = requestId++;
            CAPTURE(frame.name, signedDistance);
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const auto& sourceData = std::get<LC_OffsetPolylineData>(source->value);
            auto recentered = source->makeGenerationEntity();
            REQUIRE(recentered);
            recentered->move({-sourceData.startpoint.x, -sourceData.startpoint.y});
            CHECK(LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *recentered));
            const Req::Request request{token(currentRequestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));

            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), currentRequestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            auto directSource = source->makeGenerationEntity();
            REQUIRE(directSource);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
            REQUIRE(directOptions);
            const auto direct = LC_CurveOffset::buildDirectBranches(
                *directSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                    std::abs(signedDistance)),
                *directOptions, LC_CurveOffset::makeDirectSourceBudget());
            const auto directMaterialized = direct.status == LC_CurveOffsetStatus::Ok
                ? LC_CurveOffset::materializeBranches(*directSource, direct, *directOptions,
                                                       LC_CurveOffset::makeDirectSourceBudget())
                : LC_CurveOffsetMaterializationResult{};
            const LC_CurveOffsetStatus expectedStatus = LC_CurveOffsetStatus::Ok;
            CHECK(direct.status == expectedStatus);
            if (direct.status == LC_CurveOffsetStatus::Ok)
                CHECK(directMaterialized.status == expectedStatus);
            const bool expectedSuccess = expectedStatus == LC_CurveOffsetStatus::Ok;
            CHECK(result.engineStatus == expectedStatus);
            CHECK_FALSE(completion.nativeSource(attributes));
            if (!expectedSuccess) {
                CHECK(result.ordinary.empty());
                CHECK_FALSE(result.curve);
                continue;
            }

            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == direct.branches.size());
            REQUIRE(directMaterialized.entities.size() == result.ordinary.size());
            for (const auto& ordinary : result.ordinary) {
                const auto* spline = std::get_if<RS_SplineData>(&ordinary);
                REQUIRE(spline);
                RS_Spline materialized{nullptr, *spline};
                CHECK(materialized.validate());
            }
            for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
                const auto* spline = std::get_if<RS_SplineData>(&result.ordinary[branch]);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(directMaterialized.entities[branch].get());
                REQUIRE(spline);
                REQUIRE(directSpline);
                CHECK(RS_Spline::geometryFingerprint(*spline) ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
            }

            if (expectedSuccess) {
                struct Lane {
                    RS2::FormatType format;
                    const char* extension;
                };
                const std::array<Lane, 5> lanes{{
                    {RS2::FormatDXFRW14, "r14.dxf"},
                    {RS2::FormatDXFRW2000, "r2000.dxf"},
                    {RS2::FormatDWG, "r2000.dwg"},
                    {RS2::FormatDXFRW2018, "r2018.dxf"},
                    {RS2::FormatDWG2018, "r2018.dwg"},
                }};
                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                std::vector<std::uint64_t> expected;
                for (const auto& ordinary : result.ordinary) {
                    const auto* data = std::get_if<RS_SplineData>(&ordinary);
                    REQUIRE(data);
                    auto* spline = new RS_Spline(&graphic, *data);
                    spline->setLayer(layer);
                    graphic.addEntity(spline);
                    expected.push_back(RS_Spline::geometryFingerprint(*data));
                }
                for (std::size_t laneIndex = 0; laneIndex < lanes.size(); ++laneIndex) {
                    const Lane& lane = lanes[laneIndex];
                    CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                    if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                        continue;
#endif
                    const auto path = directory.file(
                        std::to_string(currentRequestId) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<std::uint64_t> actual;
                    for (RS_Entity* entity : reopened) {
                        if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline)
                            continue;
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        actual.push_back(RS_Spline::geometryFingerprint(spline->getData()));
                    }
                    CHECK(actual == expected);
                }
            }
        }
    }
}

TEST_CASE("Worker client validates mixed-frame negative-bulge region outcomes",
          "[lc-offsetcurve][worker-client][polyline][region-boundary][mixed-bulge][negative][outcomes]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-negative-bulge-frames");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_Line attributes{nullptr, RS_LineData{{0, 0}, {1, 0}}};

    struct Frame {
        const char* name;
        bool rotate;
        bool translate;
    };
    constexpr std::array<Frame, 4> frames{{
        {"identity", false, false},
        {"rotation-only", true, false},
        {"translation-only", false, true},
        {"combined", true, true},
    }};
    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};

    qint64 requestId = 701;
    std::size_t successfulCells = 0;
    std::size_t refusedCells = 0;
    for (const Frame& frame : frames) {
        RS_Polyline sourceEntity;
        sourceEntity.addVertex({20, 10});
        sourceEntity.addVertex({20, -10}, -0.5);
        sourceEntity.addVertex({-20, 10});
        sourceEntity.addVertex({-20, -10});
        sourceEntity.setClosed(true);
        sourceEntity.endPolyline();
        if (frame.rotate) sourceEntity.rotate({0, 0}, M_PI / 7.0);
        if (frame.translate) sourceEntity.move({123.25, -2000000.5});
        const auto source = LC_OffsetSourceGeometry::captureForGeneration(sourceEntity);
        REQUIRE(source);
        CHECK_FALSE(source->isWellFormed());
        REQUIRE(source->isWellFormedForGeneration());

        for (const double signedDistance : {0.5, -0.5}) {
            const qint64 currentRequestId = requestId++;
            CAPTURE(frame.name, signedDistance);
            const LC_OffsetSourceDefinition definition{*source, signedDistance, 1e-4, false};
            const Req::Request request{token(currentRequestId), Req::GenerateSource{definition, {}}};
            const auto encoded = Req::encode(request);
            REQUIRE(encoded);
            const auto decoded = Req::decode(*encoded);
            REQUIRE(decoded);
            CHECK(Req::admitted(*decoded));

            Receipts receipts;
            REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });

            const auto& completion = completed(receipts.at(0), currentRequestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            auto directSource = source->makeGenerationEntity();
            REQUIRE(directSource);
            const bool classifiedCrossing =
                LC_OffsetWorkerTolerance::hasIntersectingPolyline(definition, *directSource);
            CHECK(classifiedCrossing);
            const auto directOptions = LC_OffsetWorkerTolerance::directOptions(definition, *directSource);
            REQUIRE(directOptions);
            const auto direct = LC_CurveOffset::buildDirectBranches(
                *directSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance < 0.0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                    std::abs(signedDistance)),
                *directOptions, LC_CurveOffset::makeDirectSourceBudget());
            LC_CurveOffsetMaterializationResult directMaterialized;
            LC_CurveOffsetStatus directFinalStatus = direct.status;
            if (direct.status == LC_CurveOffsetStatus::Ok) {
                directMaterialized = LC_CurveOffset::materializeBranches(
                    *directSource, direct, *directOptions, LC_CurveOffset::makeDirectSourceBudget());
                directFinalStatus = directMaterialized.status;
            }

            CAPTURE(static_cast<int>(result.refusal), result.engineRuns,
                    result.engineStatus ? static_cast<int>(*result.engineStatus) : -1,
                    static_cast<int>(result.ordinaryStatus),
                    static_cast<int>(direct.status), static_cast<int>(directFinalStatus), classifiedCrossing);
            CHECK(result.engineStatus == directFinalStatus);
            CHECK_FALSE(completion.nativeSource(attributes));
            if (directFinalStatus != LC_CurveOffsetStatus::Ok) {
                ++refusedCells;
                CHECK(result.ordinary.empty());
                CHECK_FALSE(result.curve);
                continue;
            }

            ++successfulCells;
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE(result.ordinary.size() == direct.branches.size());
            REQUIRE(directMaterialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(directMaterialized.entities.size() == result.ordinary.size());

            RS_Graphic graphic;
            graphic.initForNewDocument();
            auto* layer = new RS_Layer("Offset");
            graphic.addLayer(layer);
            std::vector<std::uint64_t> expected;
            for (std::size_t branch = 0; branch < result.ordinary.size(); ++branch) {
                const auto* spline = std::get_if<RS_SplineData>(&result.ordinary[branch]);
                const auto* directSpline = dynamic_cast<const RS_Spline*>(
                    directMaterialized.entities[branch].get());
                REQUIRE(spline);
                REQUIRE(directSpline);
                RS_Spline materialized{nullptr, *spline};
                CHECK(materialized.validate());
                CHECK(RS_Spline::geometryFingerprint(*spline) ==
                      RS_Spline::geometryFingerprint(directSpline->getData()));
                auto* entity = new RS_Spline(&graphic, *spline);
                entity->setLayer(layer);
                graphic.addEntity(entity);
                expected.push_back(RS_Spline::geometryFingerprint(*spline));
            }

            for (std::size_t laneIndex = 0; laneIndex < lanes.size(); ++laneIndex) {
                const Lane& lane = lanes[laneIndex];
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                    continue;
#endif
                const auto path = directory.file(
                    std::to_string(currentRequestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                std::vector<std::uint64_t> actual;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntitySpline)
                        continue;
                    const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                    REQUIRE(spline);
                    actual.push_back(RS_Spline::geometryFingerprint(spline->getData()));
                }
                CHECK(actual == expected);
            }
        }
    }
    CHECK(successfulCells == frames.size() * 2);
    CHECK(refusedCells == 0);
}

TEST_CASE("Worker client completes a tiny offset of a high-origin thin reversed ellipse arc",
          "[lc-offsetcurve][worker-client][ellipse][regression]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("thin reversed ellipse")};
    const RS_EllipseData ellipse{{1.0e4, -1.0e4},
        {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)},
        1.0e-3, 0.2, 0.0, true};
    RS_Ellipse source{&owner, ellipse};
    source.setLayer(&layer);

    RS_OffsetData offset;
    offset.coord = ellipse.center + ellipse.majorP * 2.0;
    offset.sideFallback = offset.coord;
    offset.distance = 5.0e-7;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
    LC_DocumentModificationBatch batch;
    if (prepared.advance(batch)) {
        CHECK(prepared.outcome().sources.size() == 1);
        if (!prepared.outcome().sources.empty())
            CHECK(prepared.outcome().sources.front().complete());
        prepared.release();
        qDeleteAll(batch.entitiesToAdd);
        return;
    }

    const auto request = prepared.request(token(1));
    REQUIRE(request);
    Receipts receipts;
    REQUIRE(owned.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    const auto* produced = std::get_if<Reply::Produced>(&completion.reply().result);
    REQUIRE(produced);
    CAPTURE(produced->source.status, produced->source.engineStatus,
            produced->source.detail, produced->outputs.size());
    CHECK(produced->source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(produced->source.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().complete());
    CHECK_FALSE(batch.entitiesToAdd.empty());
    prepared.release();
    qDeleteAll(batch.entitiesToAdd);
}

TEST_CASE("Fit tolerance similarity scaling rounds outward and refuses overflow",
          "[lc-offsetcurve][worker-client][typed-source][tangents][transform][tolerance]") {
    using LC_OffsetCurveDetail::scaleToleranceOutward;
    double down = 0x1.b7cdfd9d7bdbbp-34; // binary64 1e-10; exact product rounds down
    REQUIRE(scaleToleranceOutward(down, 3.0));
    CHECK(down == 0x1.49da7e361ce4dp-32);
    double up = 0x1.a36e2eb1c432dp-14; // binary64 1e-4; exact product rounds up
    REQUIRE(scaleToleranceOutward(up, 3.0));
    CHECK(up == 0x1.3a92a30553262p-12);
    double exact = 0.125;
    REQUIRE(scaleToleranceOutward(exact, 2.0));
    CHECK(exact == 0.25);
    double overflow = std::numeric_limits<double>::max();
    CHECK_FALSE(scaleToleranceOutward(overflow, 2.0));
    CHECK(overflow == std::numeric_limits<double>::max());
    double underflow = std::numeric_limits<double>::denorm_min();
    CHECK_FALSE(scaleToleranceOutward(underflow, 0.25));
    CHECK(underflow == std::numeric_limits<double>::denorm_min());
}

TEST_CASE("Typed offset similarities transport constrained source tangents",
          "[lc-offsetcurve][worker-client][typed-source][tangents][transform]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {4, 0}}};

    RS_SplineData splineData{1, false};
    splineData.controlPoints = {{0, 0}, {4, 0}};
    splineData.knotslist = {0, 0, 1, 1};
    splineData.weights = {1, 1};
    // This sample is deliberately off the curve but within the retained fit
    // tolerance; scaling must preserve that relationship.
    splineData.fitPoints = {{0, 0}, {2, 0.75}, {4, 0}};
    splineData.fitTangentsConstrained = true;
    splineData.fitTolerance = 1.0;
    splineData.fitStartTangent = {4, 0};
    splineData.fitEndTangent = {4, 0};
    RS_Spline spline{nullptr, splineData};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());

    LC_SplinePointsData pointsData{false, false};
    pointsData.splinePoints = {{0, 0}, {2, 0}, {4, 0}};
    pointsData.fitTangentsConstrained = true;
    pointsData.fitTolerance = 1e-10;
    pointsData.fitStartTangent = {1, 0};
    pointsData.fitEndTangent = {1, 0};
    LC_SplinePoints points{nullptr, pointsData};
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(points.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(points.tryEvaluateJet(static_cast<double>(points.getSegmentCount()),
                                  LC_CurveEvaluationSide::Left, endJet));
    points.getData().fitStartTangent = startJet.first;
    points.getData().fitEndTangent = endJet.first;
    REQUIRE(points.fitTangentsMatchCurve());

    const std::array<LC_OffsetSourceGeometry, 2> sources{{
        LC_OffsetSourceGeometry{spline.getData()},
        LC_OffsetSourceGeometry{points.getData()}
    }};
    qint64 requestId = 1;
    for (const auto& source : sources) {
        CAPTURE(source.kind());
        const LC_OffsetSourceDefinition definition{source, 0.5, 1e-4, false};
        Receipts receipts;
        REQUIRE(owned.get().submit({token(requestId), Req::GenerateSource{definition, {}}},
                                  Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId++, 7);
        auto native = completion.nativeSource(attributes);
        REQUIRE(native);
        REQUIRE(native->hasGeneralizedSourceDefinition());

        for (int transform = 0; transform != 7; ++transform) {
            CAPTURE(transform);
            std::unique_ptr<RS_Entity> cloned{native->clone()};
            auto* curve = dynamic_cast<LC_OffsetCurve*>(cloned.get());
            REQUIRE(curve);
            auto expected = source.makeEntity();
            REQUIRE(expected);
            const auto apply = [transform](RS_Entity& entity) {
                if (transform == 0) entity.move({2, 3});
                if (transform == 1) entity.rotate({0, 0}, RS_Vector{0, 1});
                if (transform == 2) entity.mirror({0, 0}, {0, 1});
                if (transform == 3) entity.scale({0, 0}, {2, 2});
                if (transform == 4) entity.scale({0, 0}, {0.5, 0.5});
                if (transform == 5) entity.scale({0, 0}, {-2, -2});
                if (transform == 6) entity.scale({0, 0}, {3, 3});
            };
            apply(*expected);
            apply(*curve);
            REQUIRE(curve->hasGeneralizedSourceDefinition());
            auto actual = curve->sourceDefinition()->source.makeEntity();
            REQUIRE(actual);
            if (const auto* expectedSpline = dynamic_cast<const RS_Spline*>(expected.get())) {
                const auto* actualSpline = dynamic_cast<const RS_Spline*>(actual.get());
                REQUIRE(actualSpline);
                CHECK(actualSpline->getData().fitStartTangent == expectedSpline->getData().fitStartTangent);
                CHECK(actualSpline->getData().fitEndTangent == expectedSpline->getData().fitEndTangent);
                const double scale = transform == 3 || transform == 5 ? 2.0 : transform == 4 ? 0.5 : transform == 6 ? 3.0 : 1.0;
                CHECK(actualSpline->getData().fitTolerance == splineData.fitTolerance * scale);
                CHECK(actualSpline->fitTangentsMatchCurve());
            } else {
                const auto* expectedPoints = dynamic_cast<const LC_SplinePoints*>(expected.get());
                const auto* actualPoints = dynamic_cast<const LC_SplinePoints*>(actual.get());
                REQUIRE(expectedPoints);
                REQUIRE(actualPoints);
                CHECK(actualPoints->getData().fitStartTangent == expectedPoints->getData().fitStartTangent);
                CHECK(actualPoints->getData().fitEndTangent == expectedPoints->getData().fitEndTangent);
                const double scale = transform == 3 || transform == 5 ? 2.0 : transform == 4 ? 0.5 : transform == 6 ? 3.0 : 1.0;
                const double expectedTolerance = transform == 6
                    ? std::nextafter(pointsData.fitTolerance * scale, std::numeric_limits<double>::infinity())
                    : pointsData.fitTolerance * scale;
                CHECK(actualPoints->getData().fitTolerance == expectedTolerance);
                CHECK(actualPoints->fitTangentsMatchCurve());
            }

            // Exercise the transported definition through the actual helper,
            // where inconsistent source tangents reject regeneration.
            const LC_OffsetSourceDefinition transported = *curve->sourceDefinition();
            Receipts regeneratedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{transported, {}}},
                Client::Mode::Commit, regeneratedReceipts.into(0)));
            rt.until([&] { return regeneratedReceipts.calls[0] != 0; });
            const auto& regeneratedCompletion =
                completed(regeneratedReceipts.at(0), requestId++, 7);
            const auto& regeneratedReply =
                std::get<Reply::Native>(regeneratedCompletion.reply().result);
            REQUIRE(regeneratedReply.engineStatus);
            CHECK(*regeneratedReply.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(regeneratedReply.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            auto regenerated = regeneratedCompletion.nativeSource(attributes);
            REQUIRE(regenerated);
            REQUIRE(regenerated->hasGeneralizedSourceDefinition());
            REQUIRE(regenerated->sourceDefinition());
            const auto transportedEncoding = Req::Values::encodeSourceDefinition(transported);
            const auto regeneratedEncoding =
                Req::Values::encodeSourceDefinition(*regenerated->sourceDefinition());
            REQUIRE(transportedEncoding);
            REQUIRE(regeneratedEncoding);
            CHECK(*regeneratedEncoding == *transportedEncoding);
            CHECK(owned.get().healthyAndIdle());
            if (transform == 6) {
                const auto& originalCache = native->getData();
                const auto& scaledCache = curve->getData();
                REQUIRE(scaledCache.controlPoints.size() == originalCache.controlPoints.size());
                CHECK(scaledCache.knotslist == originalCache.knotslist);
                CHECK(scaledCache.weights == originalCache.weights);
                for (std::size_t i = 0; i < originalCache.controlPoints.size(); ++i) {
                    CHECK(scaledCache.controlPoints[i].x == originalCache.controlPoints[i].x * 3.0);
                    CHECK(scaledCache.controlPoints[i].y == originalCache.controlPoints[i].y * 3.0);
                }
                // The stored bound must be the least binary64 value that is
                // no smaller than the exact scaled bound on this platform.
                using Exact = boost::multiprecision::cpp_rational;
                const Exact scaledBound = Exact(native->checkedWorldTolerance()) * 3;
                const double transportedBound = curve->checkedWorldTolerance();
                CHECK(Exact(transportedBound) >= scaledBound);
                CHECK(Exact(std::nextafter(transportedBound, 0.0)) < scaledBound);

                Receipts validationReceipts;
                const qint64 validationId = requestId++;
                REQUIRE(owned.get().submit(
                    {token(validationId), Req::ValidateSourceCache{curve->getData(), transported, {}}},
                    Client::Mode::Commit, validationReceipts.into(0)));
                rt.until([&] { return validationReceipts.calls[0] != 0; });
                auto& validationCompletion = completed(validationReceipts.at(0), validationId, 8);
                const auto& validationReply = std::get<Reply::Native>(validationCompletion.reply().result);
                CHECK(validationReply.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validationReply.changed);
                auto revalidated = validationCompletion.nativeValidatedSource(attributes);
                REQUIRE(revalidated);
                CHECK(revalidated->isConsistent());

                REQUIRE(lc::test::ensureSettings());
                lc::test::OutputDirectory outDir("offset-scaled-tolerance");
                for (const auto format : {RS2::FormatDXFRW2018, RS2::FormatDWG2018}) {
                    RS_Graphic graphic;
                    graphic.initForNewDocument();
                    auto persisted = std::unique_ptr<RS_Entity>{curve->clone()};
                    REQUIRE(persisted);
                    RS_Layer* layer = graphic.findLayer("0");
                    REQUIRE(layer);
                    persisted->setParent(&graphic);
                    persisted->setLayer(layer);
                    graphic.addEntity(persisted.release());
                    const auto path = outDir.file(format == RS2::FormatDXFRW2018 ? "scaled.dxf" : "scaled.dwg");
                    REQUIRE(lc::test::exportDrawing(graphic, path, format));
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, format));
                    const LC_OffsetCurve* readback = nullptr;
                    for (const auto* item : reopened) {
                        if (const auto* candidate = dynamic_cast<const LC_OffsetCurve*>(item)) {
                            REQUIRE(readback == nullptr);
                            readback = candidate;
                        }
                    }
                    REQUIRE(readback);
                    REQUIRE(readback->sourceDefinition());
                    CHECK(readback->isConsistent());
                    CHECK(RS_Spline::geometryFingerprint(readback->getData()) ==
                          RS_Spline::geometryFingerprint(curve->getData()));
                    CHECK(Req::Values::encodeSourceDefinition(*readback->sourceDefinition()) == transportedEncoding);
                }
            }
        }
    }

    // An overflowing retained fit tolerance must refuse the similarity
    // without changing the constrained source spline or its geometry.
    auto largeToleranceData = splineData;
    largeToleranceData.fitTolerance = std::numeric_limits<double>::max();
    RS_Spline largeNative(nullptr, largeToleranceData);
    REQUIRE(largeNative.hasCurrentFitDefinition());
    const auto beforeGeometry = RS_Spline::geometryFingerprint(largeNative.getData());
    const auto beforeMin = largeNative.getMin();
    const auto beforeMax = largeNative.getMax();
    const auto beforeChildren = largeNative.count();
    CHECK_FALSE(largeNative.tryScale({0, 0}, {2, 2}));
    CHECK(largeNative.getData().fitTolerance == std::numeric_limits<double>::max());
    CHECK(RS_Spline::geometryFingerprint(largeNative.getData()) == beforeGeometry);
    CHECK(largeNative.getMin() == beforeMin);
    CHECK(largeNative.getMax() == beforeMax);
    CHECK(largeNative.count() == beforeChildren);
    CHECK(largeNative.validate());
}

TEST_CASE("Worker client joins typed source generation for every modeled source family", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Layer layer{QStringLiteral("typed source")};
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    attributes.setLayer(&layer);

    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData points{false, false};
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    LC_SplinePointsData tangentFitPoints{false, false};
    tangentFitPoints.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    tangentFitPoints.fitTangentsConstrained = true;
    tangentFitPoints.fitTolerance = 1e-10;
    LC_SplinePoints tangentFitPointEntity{nullptr, tangentFitPoints};
    LC_CurveJet tangentFitStart;
    LC_CurveJet tangentFitEnd;
    REQUIRE(tangentFitPointEntity.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, tangentFitStart));
    REQUIRE(tangentFitPointEntity.tryEvaluateJet(
        static_cast<double>(tangentFitPointEntity.getSegmentCount()),
        LC_CurveEvaluationSide::Left, tangentFitEnd));
    tangentFitPointEntity.getData().fitStartTangent = tangentFitStart.first;
    tangentFitPointEntity.getData().fitEndTangent = tangentFitEnd.first;
    REQUIRE(tangentFitPointEntity.fitTangentsMatchCurve());
    tangentFitPoints = tangentFitPointEntity.getData();
    LC_SplinePoints reversedTangentFitPointEntity{nullptr, tangentFitPoints};
    reversedTangentFitPointEntity.revertDirection();
    REQUIRE(reversedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData reversedTangentFitPoints =
        reversedTangentFitPointEntity.getData();
    const auto makeTangentFitPoints = [](std::vector<RS_Vector> points) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = std::move(points);
        data.fitTangentsConstrained = true;
        data.fitTolerance = 1e-10;
        LC_SplinePoints entity{nullptr, data};
        LC_CurveJet start;
        LC_CurveJet end;
        REQUIRE(entity.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
        REQUIRE(entity.tryEvaluateJet(static_cast<double>(entity.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left, end));
        entity.getData().fitStartTangent = start.first;
        entity.getData().fitEndTangent = end.first;
        REQUIRE(entity.fitTangentsMatchCurve());
        return entity.getData();
    };
    const LC_SplinePointsData threePointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {2, 3}, {4, 0}});
    const LC_SplinePointsData fivePointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 2}, {3, 1.5}, {4, 0}, {6, -2}});
    const LC_SplinePointsData sixPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 1}, {2, 2}, {3, 1}, {4, -1}, {5, 0}});
    const LC_SplinePointsData sevenPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 2}, {2, 2.5}, {3, 1.5}, {4, 0},
                              {5, -1}, {6, 0}});
    const LC_SplinePointsData eightPointTangentFitPoints =
        makeTangentFitPoints({{0, 0}, {1, 1.5}, {2, 2}, {3, 1}, {4, -1},
                              {5, -2}, {6, -1}, {7, 0}});
    LC_SplinePoints transformedTangentFitPointEntity{nullptr, tangentFitPoints};
    transformedTangentFitPointEntity.rotate({0, 0}, M_PI / 4.0);
    transformedTangentFitPointEntity.scale({0, 0}, {1.5, 1.5});
    transformedTangentFitPointEntity.move({1e4, -1e4});
    REQUIRE(transformedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData transformedTangentFitPoints =
        transformedTangentFitPointEntity.getData();
    LC_SplinePoints nonuniformTangentFitPointEntity{nullptr, tangentFitPoints};
    nonuniformTangentFitPointEntity.scale({0, 0}, {1.5, 0.75});
    REQUIRE(nonuniformTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData nonuniformTangentFitPoints =
        nonuniformTangentFitPointEntity.getData();
    LC_SplinePoints shearedTangentFitPointEntity{nullptr, tangentFitPoints};
    shearedTangentFitPointEntity.shear(0.4);
    REQUIRE(shearedTangentFitPointEntity.fitTangentsMatchCurve());
    const LC_SplinePointsData shearedTangentFitPoints =
        shearedTangentFitPointEntity.getData();
    LC_SplinePointsData startOnlyTangentFitPoints = tangentFitPoints;
    startOnlyTangentFitPoints.fitEndTangent = {0, 0};
    LC_SplinePoints startOnlyTangentFitEntity{nullptr, startOnlyTangentFitPoints};
    REQUIRE(startOnlyTangentFitEntity.fitTangentsMatchCurve());
    startOnlyTangentFitPoints = startOnlyTangentFitEntity.getData();
    LC_SplinePointsData endOnlyTangentFitPoints = tangentFitPoints;
    endOnlyTangentFitPoints.fitStartTangent = {0, 0};
    LC_SplinePoints endOnlyTangentFitEntity{nullptr, endOnlyTangentFitPoints};
    REQUIRE(endOnlyTangentFitEntity.fitTangentsMatchCurve());
    endOnlyTangentFitPoints = endOnlyTangentFitEntity.getData();
    LC_SplinePointsData closedFitPoints{true, false};
    closedFitPoints.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    RS_SplineData degreeOne{1, false};
    degreeOne.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    degreeOne.knotslist = {0, 0, .5, 1, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30},
                                   RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setClosed(true);
    auto wrapped = periodic.getData();
    wrapped.weights.clear();
    RS_Spline periodicLinear{nullptr, RS_SplineData{1, false}};
    for (const RS_Vector& point :
         {RS_Vector{0, 0}, RS_Vector{30, -15}, RS_Vector{60, 0}, RS_Vector{55, 35}, RS_Vector{20, 50}, RS_Vector{-15, 25}})
        periodicLinear.addControlPoint(point);
    periodicLinear.setKnotVector({0, 0, .5, 1.5, 2.5, 4, 5, 5});
    periodicLinear.setClosed(true);
    auto wrappedLinear = periodicLinear.getData();
    wrappedLinear.weights.clear();
    const double pi = std::acos(-1.0);
    LC_OffsetPolylineData closedArcPolyline{{2, 0},
                                            {2, 0},
                                            true,
                                            {RS_ArcData{{0, 0}, 2, 0, pi / 2, false}, RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
                                             RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
                                             RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}};
    const auto clampedRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 2.0 * t * (1.0 - t));
            data.weights.push_back(0.75 + 0.5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto multiSpanRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        const std::size_t count = degree + 4;
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(count - 1);
            data.controlPoints.emplace_back(8.0 * t,
                2.5 * t * (1.0 - t) * (1.0 + 0.15 * (2.0 * t - 1.0)));
            data.weights.push_back(0.6 + 0.9 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {0.35, 0.65, 0.65});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    RS_Spline tangentConstrainedSpline{nullptr, RS_SplineData{3, false}};
    REQUIRE(tangentConstrainedSpline.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    const LC_ParabolaData endpointTangentParabola = LC_ParabolaData::FromEndPointsTangents(
        {RS_Vector{7, -2}, RS_Vector{-5, 0.5}},
        {RS_Vector{-2, 9.25}, RS_Vector{-10, -6.75}});
    REQUIRE(endpointTangentParabola.isValid());
    const std::array<RS_Vector, 3> reconstructedControls{{{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}}};
    const auto reconstructedQuadraticAt = [&reconstructedControls](const double t) {
        const double u = 1.0 - t;
        return reconstructedControls[0] * (u * u) + reconstructedControls[1] * (2.0 * u * t) +
               reconstructedControls[2] * (t * t);
    };
    const std::vector<RS_Vector> reconstructedSamples{
        reconstructedQuadraticAt(0.0), reconstructedQuadraticAt(0.3),
        reconstructedQuadraticAt(0.7), reconstructedQuadraticAt(1.0)};
    const auto reconstructedParabolas = LC_ParabolaData::From4Points(reconstructedSamples);
    const auto reconstructedParabola = std::find_if(
        reconstructedParabolas.begin(), reconstructedParabolas.end(),
        [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(reconstructedParabola != reconstructedParabolas.end());
    const std::array<RS_Vector, 3> secondParabolaControls{{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}};
    const auto secondParabolaAt = [&secondParabolaControls](const double t) {
        const double u = 1.0 - t;
        return secondParabolaControls[0] * (u * u) + secondParabolaControls[1] * (2.0 * u * t) + secondParabolaControls[2] * (t * t);
    };
    const std::vector<RS_Vector> secondParabolaSamples{secondParabolaAt(0.0), secondParabolaAt(0.3), secondParabolaAt(0.7),
                                                       secondParabolaAt(1.0)};
    const auto secondParabolas = LC_ParabolaData::From4Points(secondParabolaSamples);
    const auto secondParabola =
        std::find_if(secondParabolas.begin(), secondParabolas.end(), [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(secondParabola != secondParabolas.end());
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, .2);
    mixedBulgePolyline.addVertex({8, 0}, -.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgeSource = LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgeSource);
    REQUIRE(mixedBulgeSource->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const LC_HyperbolaData reversedBoundsHyperbolaData{{-5.0, 9.0}, {6.128355544951824, -5.142300877492315}, 1.5, 1.7, -1.9, false};
    const LC_HyperbolaData translatedThinLeftHyperbolaData{{350.0, -275.0}, {17.32050807568877, 10.0}, 0.2, -1.4, 1.8, true};
    std::vector<LC_OffsetSourceGeometry> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{points},
        LC_OffsetSourceGeometry{fitPoints},
        LC_OffsetSourceGeometry{degreeOne},
        LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{*reconstructedParabola},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{
            LC_OffsetPolylineData{{0, 0}, {2, 2}, false, {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{
            {0, 0},
            {0, 0},
            true,
            {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}}, RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}}},
        LC_OffsetSourceGeometry{wrapped},
        LC_OffsetSourceGeometry{closedArcPolyline},
        LC_OffsetSourceGeometry{wrappedLinear},
        LC_OffsetSourceGeometry{clampedRationalSpline(4)},
        LC_OffsetSourceGeometry{clampedRationalSpline(5)},
        LC_OffsetSourceGeometry{clampedRationalSpline(6)},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5, true}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{12, -7}, {3, 1}, 1.2, -2.0, 1.8, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {100, 0}, .03, 0, 0, false}},
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, .25, 1.5, true}},
        LC_OffsetSourceGeometry{closedFitPoints},
        LC_OffsetSourceGeometry{RS_CircleData{{5, -2}, 2}},
        LC_OffsetSourceGeometry{RS_ArcData{{3, -4}, 4, .25, 1.5, true}},
        LC_OffsetSourceGeometry{RS_LineData{{1.0e9, -2.0e9}, {1.0e9 + 1000.0, -2.0e9 + 250.0}}},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{4.0, -3.0}, RS_Vector{15.0, 3.0}, RS_Vector{19.0, -5.0}}}},
        LC_OffsetSourceGeometry{endpointTangentParabola},
        LC_OffsetSourceGeometry{tangentConstrainedSpline.getData()},
        *mixedBulgeSource,
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0.0, 0.0}, {17.32050807568877, 10.0}, 0.2, -1.4, 1.8, true}},
        LC_OffsetSourceGeometry{*secondParabola}};
    struct MultiSpanRationalFixture { std::size_t index; std::size_t degree; };
    std::vector<MultiSpanRationalFixture> multiSpanRationalFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        multiSpanRationalFixtures.push_back({sources.size(), degree});
        sources.emplace_back(LC_OffsetSourceGeometry{multiSpanRationalSpline(degree)});
    }
    struct DegreeMultiplicityCornerFixture {
        std::size_t index;
        std::size_t degree;
        double joinAngle;
        double signedDistance;
        RS_Vector translation;
        double rotation;
    };
    std::vector<DegreeMultiplicityCornerFixture> degreeMultiplicityCornerFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        const double alpha = std::atan2(2.0 * std::sin(M_PI / static_cast<double>(degree)), 4.0 / static_cast<double>(degree));
        for (const double joinAngle : {M_PI / 6.0, M_PI / 2.0, 5.0 * M_PI / 6.0}) {
            for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                    for (const double signedDistance : {-0.1, 0.1}) {
                        RS_SplineData corner;
                        corner.degree = degree;
                        corner.type = RS_SplineData::SplineType::ClampedOpen;
                        corner.savedOpenType = corner.type;
                        for (std::size_t i = 0; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            corner.controlPoints.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
                            corner.weights.push_back(0.75 + 0.25 * t);
                        }
                        const double cornerHeading = joinAngle - 2.0 * alpha;
                        const double cosine = std::cos(cornerHeading);
                        const double sine = std::sin(cornerHeading);
                        for (std::size_t i = 1; i <= degree; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(degree);
                            const double x = 4.0 * t;
                            const double y = 2.0 * std::sin(M_PI * t);
                            corner.controlPoints.emplace_back(4.0 + cosine * x - sine * y, sine * x + cosine * y);
                            corner.weights.push_back(1.0 + 0.25 * t);
                        }
                        corner.knotslist.insert(corner.knotslist.end(), degree + 1, 0.0);
                        corner.knotslist.insert(corner.knotslist.end(), degree, 0.5);
                        corner.knotslist.insert(corner.knotslist.end(), degree + 1, 1.0);
                        const double cosineRotation = std::cos(rotation);
                        const double sineRotation = std::sin(rotation);
                        for (RS_Vector& point : corner.controlPoints) {
                            point = {cosineRotation * point.x - sineRotation * point.y + translation.x,
                                     sineRotation * point.x + cosineRotation * point.y + translation.y};
                        }
                        degreeMultiplicityCornerFixtures.push_back(
                            {sources.size(), degree, joinAngle, signedDistance, translation, rotation});
                        sources.emplace_back(LC_OffsetSourceGeometry{corner});
                    }
                }
            }
        }
    }
    constexpr std::array<double, 7> broadWeights{0.45, 2.1, 0.6, 1.8, 0.8, 1.4, 2.4};
    const auto degreeMinusOneMultiplicitySpline = [&broadWeights](const std::size_t degree, const double interiorKnot, const std::size_t weightProfile) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        std::vector<RS_Vector> firstSpan;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            firstSpan.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
        }
        data.controlPoints = firstSpan;
        const RS_Vector joint = firstSpan.back();
        const RS_Vector derivativeControl = joint - firstSpan[firstSpan.size() - 2];
        const RS_Vector secondHandle = joint + derivativeControl * ((1.0 - interiorKnot) / interiorKnot);
        const RS_Vector endpoint{8.0, 1.0};
        for (std::size_t i = 2; i <= degree; ++i) {
            const double t = static_cast<double>(i - 1) / static_cast<double>(degree - 1);
            data.controlPoints.push_back(secondHandle + (endpoint - secondHandle) * t);
        }
        data.weights.resize(data.controlPoints.size());
        for (std::size_t i = 0; i < data.weights.size(); ++i) {
            data.weights[i] = weightProfile == 0 ? 0.65 + 0.17 * static_cast<double>(i % 5) : broadWeights[i % broadWeights.size()];
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree - 1, interiorKnot);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    struct DegreeMinusOneMultiplicityFixture {
        std::size_t index;
        std::size_t degree;
        double signedDistance;
        RS_Vector translation;
        double rotation;
    };
    std::vector<DegreeMinusOneMultiplicityFixture> degreeMinusOneMultiplicityFixtures;
    for (const std::size_t degree : {4U, 5U, 6U}) {
        for (const std::size_t weightProfile : {0U, 1U}) {
            for (const double interiorKnot : {0.05, 0.15, 0.37, 0.63, 0.85, 0.95}) {
                for (const RS_Vector translation : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e6, -2.0e6}}) {
                    for (const double rotation : {0.0, M_PI / 180.0 * 37.0}) {
                        for (const double signedDistance : {-0.1, 0.1}) {
                                const bool nearEndKnot = interiorKnot == 0.05 || interiorKnot == 0.15 ||
                                    interiorKnot == 0.85 || interiorKnot == 0.95;
                                if (nearEndKnot &&
                                    (weightProfile != 0 || translation.x != 0.0 || translation.y != 0.0 || rotation != 0.0))
                                    continue;
                            RS_SplineData spline = degreeMinusOneMultiplicitySpline(degree, interiorKnot, weightProfile);
                            const double cosine = std::cos(rotation);
                            const double sine = std::sin(rotation);
                            for (RS_Vector& point : spline.controlPoints) {
                                point = {cosine * point.x - sine * point.y + translation.x, sine * point.x + cosine * point.y + translation.y};
                            }
                            degreeMinusOneMultiplicityFixtures.push_back({sources.size(), degree, signedDistance, translation, rotation});
                            sources.emplace_back(LC_OffsetSourceGeometry{spline});
                        }
                    }
                }
            }
        }
    }
    const std::size_t rotatedWideAxisEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, 1.4, false}});
    const std::size_t rotatedWideAxisReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 1.4, 0.2, true}});
    const std::size_t rotatedWideAxisNearCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisAtCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisOverCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisOutwardNearCuspEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.0, 0.0, false}});
    const std::size_t rotatedWideAxisNearCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisReversedNearCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t rotatedWideAxisAtCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisOverCuspEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, -0.2, 0.2, false}});
    const std::size_t rotatedWideAxisAtCuspReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t rotatedWideAxisOverCuspReversedEllipseArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{
        {1.0e4, -2.0e4}, {4.0 * std::cos(M_PI / 7.0), 4.0 * std::sin(M_PI / 7.0)}, 1.5, 0.2, -0.2, true}});
    const std::size_t tangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{tangentFitPoints});
    const std::size_t reversedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTangentFitPoints});
    const std::size_t transformedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{transformedTangentFitPoints});
    const std::size_t nonuniformTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{nonuniformTangentFitPoints});
    const std::size_t shearedTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{shearedTangentFitPoints});
    const std::size_t startOnlyTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{startOnlyTangentFitPoints});
    const std::size_t endOnlyTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{endOnlyTangentFitPoints});
    const std::size_t threePointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{threePointTangentFitPoints});
    const std::size_t fivePointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{fivePointTangentFitPoints});
    const std::size_t sixPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{sixPointTangentFitPoints});
    const std::size_t sevenPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{sevenPointTangentFitPoints});
    const std::size_t eightPointTangentFitPointFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{eightPointTangentFitPoints});
    const std::size_t reversedBoundsHyperbolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t reversedBoundsHyperbolaFarFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t translatedThinHyperbolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t translatedThinHyperbolaFarFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t smallCircleFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{{0.0, 0.0}, 2e-4}});
    const std::size_t largeCircleFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{{1e10, -1e10}, 2e4}});
    const LC_ParabolaData nearParallelParabola = LC_ParabolaData::FromEndPointsTangents(
        {{{0.0, 0.0}, {10.0, 0.0}}}, {{{1.0, 1e-8}, {1.0, -1e-8}}});
    REQUIRE(nearParallelParabola.isValid());
    const std::size_t nearParallelParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{nearParallelParabola});
    constexpr double largeOriginParabolaScale = 1e4;
    const RS_Vector largeOriginParabolaOrigin{1e6, -2e6};
    const LC_ParabolaData largeOriginParabola{
        {largeOriginParabolaOrigin, largeOriginParabolaOrigin + RS_Vector{5.0 * largeOriginParabolaScale, 10.0 * largeOriginParabolaScale},
         largeOriginParabolaOrigin + RS_Vector{10.0 * largeOriginParabolaScale, 0.0}}};
    REQUIRE(largeOriginParabola.isValid());
    const std::size_t largeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    constexpr double translatedSmallParabolaScale = 1e-3;
    const RS_Vector translatedSmallParabolaOrigin{10.0, -20.0};
    const LC_ParabolaData translatedSmallParabola{
        {translatedSmallParabolaOrigin,
         translatedSmallParabolaOrigin + RS_Vector{5.0 * translatedSmallParabolaScale, 10.0 * translatedSmallParabolaScale},
         translatedSmallParabolaOrigin + RS_Vector{10.0 * translatedSmallParabolaScale, 0.0}}};
    REQUIRE(translatedSmallParabola.isValid());
    const std::size_t translatedSmallParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    constexpr double smallLargeOriginParabolaScale = 1e-2;
    const RS_Vector smallLargeOriginParabolaOrigin{1e6, -2e6};
    const LC_ParabolaData smallLargeOriginParabola{
        {smallLargeOriginParabolaOrigin,
         smallLargeOriginParabolaOrigin + RS_Vector{5.0 * smallLargeOriginParabolaScale, 10.0 * smallLargeOriginParabolaScale},
         smallLargeOriginParabolaOrigin + RS_Vector{10.0 * smallLargeOriginParabolaScale, 0.0}}};
    REQUIRE(smallLargeOriginParabola.isValid());
    const std::size_t smallLargeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{smallLargeOriginParabola});
    constexpr double rotatedSmallLargeOriginParabolaScale = 1e-2;
    constexpr double rotatedSmallLargeOriginParabolaAngle = 0.6435011087932844;
    const RS_Vector rotatedSmallLargeOriginParabolaOrigin{1e6, -2e6};
    const auto rotateScaleTranslateParabolaPoint = [&](const RS_Vector& point) {
        return rotatedSmallLargeOriginParabolaOrigin +
               (point * rotatedSmallLargeOriginParabolaScale).rotated(rotatedSmallLargeOriginParabolaAngle);
    };
    const LC_ParabolaData rotatedSmallLargeOriginParabola{{rotateScaleTranslateParabolaPoint({0.0, 0.0}),
                                                           rotateScaleTranslateParabolaPoint({5.0, 10.0}),
                                                           rotateScaleTranslateParabolaPoint({10.0, 0.0})}};
    REQUIRE(rotatedSmallLargeOriginParabola.isValid());
    const std::size_t rotatedSmallLargeOriginParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{rotatedSmallLargeOriginParabola});
    const RS_Vector reversedTraversalParabolaOrigin{2.0, -3.0};
    const LC_ParabolaData reversedTraversalParabola{
        {reversedTraversalParabolaOrigin + RS_Vector{10.0, 0.0},
         reversedTraversalParabolaOrigin + RS_Vector{5.0, 10.0}, reversedTraversalParabolaOrigin}};
    REQUIRE(reversedTraversalParabola.isValid());
    const std::size_t reversedTraversalParabolaFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTraversalParabola});
    const double arcSeam = 1e-4;
    const std::size_t nearFullArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{
        RS_ArcData{{3.0, -4.0}, 4.0, arcSeam, 2.0 * M_PI - arcSeam, false}});
    constexpr double narrowArcSeam = 1e-8;
    const RS_ArcData narrowSeamArc{{3.0, -4.0}, 4.0,
        narrowArcSeam, 2.0 * M_PI - narrowArcSeam, false};
    REQUIRE(narrowSeamArc.isValid());
    const std::size_t narrowSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{narrowSeamArc});
    const RS_ArcData reversedNarrowSeamArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - narrowArcSeam, narrowArcSeam, true};
    REQUIRE(reversedNarrowSeamArc.isValid());
    const std::size_t reversedNarrowSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedNarrowSeamArc});
    const RS_ArcData shortSeamCrossingArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - arcSeam, arcSeam, false};
    REQUIRE(shortSeamCrossingArc.isValid());
    const std::size_t shortSeamCrossingArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{shortSeamCrossingArc});
    const RS_ArcData narrowShortSeamArc{{3.0, -4.0}, 4.0,
        2.0 * M_PI - narrowArcSeam, narrowArcSeam, false};
    REQUIRE(narrowShortSeamArc.isValid());
    const std::size_t narrowShortSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{narrowShortSeamArc});
    const RS_ArcData reversedNarrowShortSeamArc{{3.0, -4.0}, 4.0,
        narrowArcSeam, 2.0 * M_PI - narrowArcSeam, true};
    REQUIRE(reversedNarrowShortSeamArc.isValid());
    const std::size_t reversedNarrowShortSeamArcFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedNarrowShortSeamArc});
    const std::size_t scaledLineFixtureStart = sources.size();
    const std::size_t mixedBulgeFixture = scaledLineFixtureStart - 4;
    std::vector<double> scaledLineScales;
    std::vector<double> scaledLineDistances;
    const std::array<std::pair<RS_Vector, RS_Vector>, 3> lineProfiles{{
        {{0.0, 0.0}, {10.0, 0.0}},
        {{0.0, 0.0}, {6.0, 8.0}},
        {{6.0, 8.0}, {0.0, 0.0}},
    }};
    for (const double scale : {1e-6, 1e-8, 1.0, 1e8, 1e10}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (const auto& [start, end] : lineProfiles) {
                sources.emplace_back(LC_OffsetSourceGeometry{
                    RS_LineData{start * scale + translation, end * scale + translation}});
                scaledLineScales.push_back(scale);
                scaledLineDistances.push_back(.02 * scale);
            }
        }
    }
    const std::size_t scaledLineFixtureEnd = sources.size();
    struct ScaledCircleFixture {
        std::size_t fixture;
        double scale;
        bool inward;
    };
    std::vector<ScaledCircleFixture> scaledCircleFixtures;
    for (const double scale : {1e-6, 1e-4, 1.0, 1e4, 1e8}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector center{translationRatio * scale, -translationRatio * scale};
            for (const bool inward : {false, true}) {
                const std::size_t fixture = sources.size();
                sources.emplace_back(LC_OffsetSourceGeometry{RS_CircleData{center, 2.0 * scale}});
                scaledCircleFixtures.push_back({fixture, scale, inward});
            }
        }
    }
    std::vector<std::pair<std::size_t, double>> thinEllipseFixtures;
    for (const double major : {10.0, 100.0}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{{0.0, 0.0}, {major, 0.0}, 1e-4, 0.0, 0.0, false}});
        thinEllipseFixtures.emplace_back(fixture, 0.001 * major);
    }
    std::vector<std::pair<std::size_t, double>> thinEllipseCuspFixtures;
    std::vector<std::pair<std::size_t, std::size_t>> expectedVanishingThinCuspFixtures;
    std::vector<std::size_t> expectedSingularThinCuspFixtures;
    std::vector<std::size_t> expectedLimitExceededProduceFixtures;
    std::vector<std::size_t> expectedAmbiguousTopologyProduceFixtures;
    // This exact-curvature interior offset may be conservatively refused on some platforms.
    std::vector<std::size_t> platformDependentAmbiguousTopologyProduceFixtures;
    expectedLimitExceededProduceFixtures.push_back(rotatedWideAxisAtCuspEllipseFixture);
    std::vector<std::size_t> reversed100To1InteriorPickFixtures;
    std::vector<std::size_t> reversed100To1ExteriorPickFixtures;
    std::vector<std::size_t> reversed1000To1ExteriorPickFixtures;
    std::vector<std::size_t> reversed1000To1InteriorPickFixtures;
    const std::array<RS_EllipseData, 79> thinCuspEllipses{{
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false},
        {{100.0, -100.0}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {0.0, 100.0}, 1e-4, 0.0, 0.0, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.0, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.0, 0.0, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, -0.2, 0.2, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-4, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-1, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.5, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 2.0 / 3.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 0.8, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 10.0 / 11.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 20.0 / 21.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 40.0 / 41.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 80.0 / 81.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, -0.2, true},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 160.0 / 161.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 320.0 / 321.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 640.0 / 641.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1280.0 / 1281.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{100.0, -100.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1.0, -0.2, 0.2, false},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-3, 0.2, -0.2, true},
        {{1e4, -1e4}, {100.0 * std::cos(M_PI / 4.0), 100.0 * std::sin(M_PI / 4.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, 0.0, true},
        {{1e7, -1e7}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-2, 0.2, 0.0, true},
        {{1e7, -1e7}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-3, 0.2, 0.0, true},
        {{1e6, -1e6}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.2, 0.0, true},
    }};
    for (std::size_t profile = 0; profile < thinCuspEllipses.size(); ++profile) {
        const RS_EllipseData& ellipse = thinCuspEllipses[profile];
        std::vector<double> cuspDistances;
        switch (profile) {
            case 0:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 1:
                cuspDistances = {1.0e-6};
                break;
            case 7:
            case 8:
                cuspDistances = {1.1e-6};
                break;
            case 9:
                cuspDistances = {-1.1e-6};
                break;
            case 11:
                cuspDistances = {-0.5e-6};
                break;
            case 12:
                cuspDistances = {1.0e-6};
                break;
            case 13:
            case 14:
                cuspDistances = {-1.0e-6};
                break;
            case 15:
                cuspDistances = {0.9e-4};
                break;
            case 16:
                cuspDistances = {1.0e-4};
                break;
            case 17:
                cuspDistances = {1.1e-4};
                break;
            case 18:
                cuspDistances = {0.9e-2};
                break;
            case 19:
                cuspDistances = {1.0e-2};
                break;
            case 20:
                cuspDistances = {1.1e-2};
                break;
            case 21:
                cuspDistances = {0.9e-6};
                break;
            case 22:
                cuspDistances = {1.0e-6};
                break;
            case 23:
                cuspDistances = {1.1e-6};
                break;
            case 24:
                cuspDistances = {0.9e-6};
                break;
            case 25:
                cuspDistances = {1.0e-6};
                break;
            case 26:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 27:
                cuspDistances = {-0.9e-6, -1.0e-6, -1.1e-6};
                break;
            case 28:
                cuspDistances = {0.9};
                break;
            case 29:
                cuspDistances = {1.0};
                break;
            case 30:
                cuspDistances = {1.1};
                break;
            case 31:
                cuspDistances = {0.9 * 100.0 / 9.0};
                break;
            case 32:
                cuspDistances = {100.0 / 9.0};
                break;
            case 33:
                cuspDistances = {1.1 * 100.0 / 9.0};
                break;
            case 34:
                cuspDistances = {22.5};
                break;
            case 35:
                cuspDistances = {25.0};
                break;
            case 36:
                cuspDistances = {27.5};
                break;
            case 37:
                cuspDistances = {40.0};
                break;
            case 38:
                cuspDistances = {400.0 / 9.0};
                break;
            case 39:
                cuspDistances = {440.0 / 9.0};
                break;
            case 40:
                cuspDistances = {57.6};
                break;
            case 41:
                cuspDistances = {64.0};
                break;
            case 42:
                cuspDistances = {70.4};
                break;
            case 43:
                cuspDistances = {9000.0 / 121.0};
                break;
            case 44:
                cuspDistances = {11000.0 / 121.0};
                break;
            case 45:
                cuspDistances = {10000.0 / 121.0};
                break;
            case 46:
                cuspDistances = {36000.0 / 441.0};
                break;
            case 47:
                cuspDistances = {40000.0 / 441.0};
                break;
            case 48:
                cuspDistances = {44000.0 / 441.0};
                break;
            case 49:
                cuspDistances = {144000.0 / 1681.0};
                break;
            case 50:
                cuspDistances = {160000.0 / 1681.0};
                break;
            case 51:
                cuspDistances = {176000.0 / 1681.0};
                break;
            case 52:
                cuspDistances = {576000.0 / 6561.0};
                break;
            case 53:
                cuspDistances = {640000.0 / 6561.0};
                break;
            case 54:
                cuspDistances = {704000.0 / 6561.0};
                break;
            case 55:
                cuspDistances = {2304000.0 / 25921.0};
                break;
            case 56:
                cuspDistances = {2560000.0 / 25921.0};
                break;
            case 57:
                cuspDistances = {2816000.0 / 25921.0};
                break;
            case 58:
                cuspDistances = {9216000.0 / 103041.0};
                break;
            case 59:
                cuspDistances = {10240000.0 / 103041.0};
                break;
            case 60:
                cuspDistances = {11264000.0 / 103041.0};
                break;
            case 61:
                cuspDistances = {36864000.0 / 410881.0};
                break;
            case 62:
                cuspDistances = {40960000.0 / 410881.0};
                break;
            case 63:
                cuspDistances = {45056000.0 / 410881.0};
                break;
            case 64:
                cuspDistances = {147456000.0 / 1640961.0};
                break;
            case 65:
                cuspDistances = {163840000.0 / 1640961.0};
                break;
            case 66:
                cuspDistances = {180224000.0 / 1640961.0};
                break;
            case 67:
                cuspDistances = {90.0};
                break;
            case 68:
                cuspDistances = {100.0};
                break;
            case 69:
                cuspDistances = {110.0};
                break;
            case 70:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 71:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 72:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 73:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 74:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 75:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            case 76:
                cuspDistances = {0.9e-2, 1.0e-2, 1.1e-2};
                break;
            case 77:
                cuspDistances = {0.9e-4, 1.0e-4, 1.1e-4};
                break;
            case 78:
                cuspDistances = {0.9e-6, 1.0e-6, 1.1e-6};
                break;
            default:
                cuspDistances = {0.5e-6};
                break;
        }
        for (const double cuspDistance : cuspDistances) {
            const std::size_t fixture = sources.size();
            sources.emplace_back(LC_OffsetSourceGeometry{ellipse});
            thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
            if (profile == 36) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 3);
            }
            else if (profile == 39) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 42) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 44) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 48) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 51) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 54) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 57) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 60) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 63) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 66) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 69) {
                expectedVanishingThinCuspFixtures.emplace_back(fixture, 1);
            }
            else if (profile == 68) {
                expectedSingularThinCuspFixtures.push_back(fixture);
            }
            else if (profile == 75 && cuspDistance >= 1.0e-6) {
                expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
            }
            else if (profile == 78 && cuspDistance >= 1.0e-6) {
                expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
            }
        }
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[70]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[71]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[71]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[72]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[72]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[73]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[73]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
        if (cuspDistance == 1.0e-4)
            platformDependentAmbiguousTopologyProduceFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[74]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[74]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-6, 1.0e-6, 1.1e-6}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[75]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-6, 1.0e-6, 1.1e-6}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[75]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        if (cuspDistance >= 1.0e-6)
            expectedAmbiguousTopologyProduceFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[76]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-2, 1.0e-2, 1.1e-2}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[76]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed100To1InteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[77]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1ExteriorPickFixtures.push_back(fixture);
    }
    for (const double cuspDistance : {0.9e-4, 1.0e-4, 1.1e-4}) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{thinCuspEllipses[77]});
        thinEllipseCuspFixtures.emplace_back(fixture, cuspDistance);
        reversed1000To1InteriorPickFixtures.push_back(fixture);
    }
    const std::size_t translatedThinEllipseFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{RS_EllipseData{{1e8, -1e8}, {100.0, 0.0}, 1e-4, 0.0, 0.0, false}});
    thinEllipseFixtures.emplace_back(translatedThinEllipseFixture, 0.1);
    std::vector<std::pair<std::size_t, double>> thinEllipseArcFixtures;
    const std::array<RS_EllipseData, 15> thinEllipseArcs{{
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.25, 1.5, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 1.5, 0.25, true},
        {{1e8, -1e8}, {100.0, 0.0}, 1e-4, 0.25, 1.5, false},
        {{1e8, -1e8}, {100.0, 0.0}, 1e-4, 1.5, 0.25, true},
        {{0.0, 0.0}, {100.0 * std::cos(M_PI / 6.0), 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 0.25, 1.5, false},
        {{1e8, -1e8}, {50.0, 100.0 * std::sin(M_PI / 6.0)}, 1e-4, 1.5, 0.25, true},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 2.0 * M_PI - 0.1, 0.1, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 0.1, 2.0 * M_PI - 0.1, false},
        {{0.0, 0.0}, {100.0, 0.0}, 1e-4, 2.0 * M_PI - 0.1, 0.1, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .1, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .2, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .4, -.45, .75, false},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .1, -.45, .75, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .2, -.45, .75, true},
        {{4.0, -3.0}, {3.0 * std::cos(.37), 3.0 * std::sin(.37)}, .4, -.45, .75, true},
    }};
    for (const RS_EllipseData& arc : thinEllipseArcs) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{arc});
        thinEllipseArcFixtures.emplace_back(fixture, 0.1);
    }
    std::vector<std::size_t> negativeSplinePointsFixtures;
    auto appendNegativeSplinePointsFixture = [&](const LC_SplinePointsData& source) {
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{source});
        negativeSplinePointsFixtures.push_back(fixture);
    };
    LC_SplinePointsData stationarySplinePoints{false, false};
    stationarySplinePoints.useControlPoints = true;
    stationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}};
    const std::size_t stationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{stationarySplinePoints});
    appendNegativeSplinePointsFixture(stationarySplinePoints);
    LC_SplinePointsData multipleStationarySplinePoints{false, false};
    multipleStationarySplinePoints.useControlPoints = true;
    multipleStationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                                                    {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    const std::size_t multipleStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{multipleStationarySplinePoints});
    appendNegativeSplinePointsFixture(multipleStationarySplinePoints);
    LC_SplinePointsData stationaryPlateauSplinePoints{false, false};
    stationaryPlateauSplinePoints.useControlPoints = true;
    stationaryPlateauSplinePoints.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                                                    {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    const std::size_t stationaryPlateauSplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{stationaryPlateauSplinePoints});
    appendNegativeSplinePointsFixture(stationaryPlateauSplinePoints);
    LC_SplinePointsData leadingStationarySplinePoints{false, false};
    leadingStationarySplinePoints.useControlPoints = true;
    leadingStationarySplinePoints.controlPoints = {{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    const std::size_t leadingStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{leadingStationarySplinePoints});
    appendNegativeSplinePointsFixture(leadingStationarySplinePoints);
    LC_SplinePointsData trailingStationarySplinePoints{false, false};
    trailingStationarySplinePoints.useControlPoints = true;
    trailingStationarySplinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}};
    const std::size_t trailingStationarySplinePointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{trailingStationarySplinePoints});
    appendNegativeSplinePointsFixture(trailingStationarySplinePoints);
    const std::size_t negativeTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(tangentFitPoints);
    const std::size_t negativeReversedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(reversedTangentFitPoints);
    const std::size_t negativeTransformedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(transformedTangentFitPoints);
    const std::size_t negativeNonuniformTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(nonuniformTangentFitPoints);
    const std::size_t negativeShearedTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(shearedTangentFitPoints);
    const std::size_t negativeStartOnlyTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(startOnlyTangentFitPoints);
    const std::size_t negativeEndOnlyTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(endOnlyTangentFitPoints);
    const std::size_t negativeThreePointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(threePointTangentFitPoints);
    const std::size_t negativeFivePointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(fivePointTangentFitPoints);
    const std::size_t negativeSixPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(sixPointTangentFitPoints);
    const std::size_t negativeSevenPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(sevenPointTangentFitPoints);
    const std::size_t negativeEightPointTangentFitPointFixture = sources.size();
    appendNegativeSplinePointsFixture(eightPointTangentFitPoints);
    struct ClosedStationaryFixture {
        std::size_t positive;
        std::size_t negative;
        double pickParameter;
    };
    std::vector<ClosedStationaryFixture> closedStationarySplinePointsFixtures;
    const std::array<std::vector<RS_Vector>, 2> closedStationaryProfiles{{
        {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {-1, -1}},
        {{0, 0}, {0, 0}, {10, 0}, {13, 8}, {4, 13}, {0, 0}},
    }};
    for (std::size_t profile = 0; profile < closedStationaryProfiles.size(); ++profile) {
        LC_SplinePointsData closedStationary{true, false};
        closedStationary.useControlPoints = true;
        closedStationary.controlPoints = closedStationaryProfiles[profile];
        const std::size_t fixture = sources.size();
        sources.emplace_back(LC_OffsetSourceGeometry{closedStationary});
        const std::size_t negativeFixture = sources.size();
        appendNegativeSplinePointsFixture(closedStationary);
        closedStationarySplinePointsFixtures.push_back(
            {fixture, negativeFixture, profile == 0 ? 0.5 : 2.5});
    }
    LC_SplinePointsData closedControlPoints{true, false};
    closedControlPoints.useControlPoints = true;
    closedControlPoints.controlPoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    const std::size_t closedControlPointsFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{closedControlPoints});
    for (const double bulge : {0.2, 2.0}) {
        RS_Polyline openArcLine;
        openArcLine.addVertex({0.0, 0.0}, bulge);
        openArcLine.addVertex({2.0, 0.0});
        openArcLine.addVertex({2.0, 2.0});
        openArcLine.endPolyline();
        const auto openArcLineSource = LC_OffsetSourceGeometry::capture(openArcLine);
        REQUIRE(openArcLineSource);
        sources.emplace_back(*openArcLineSource);
    }
    RS_Polyline scaledMajorSweep;
    scaledMajorSweep.addVertex({1e6, -2e6}, 2.0);
    scaledMajorSweep.addVertex({1e6 + 2e4, -2e6});
    scaledMajorSweep.addVertex({1e6 + 2e4, -2e6 + 2e4});
    scaledMajorSweep.endPolyline();
    const auto scaledMajorSweepSource = LC_OffsetSourceGeometry::capture(scaledMajorSweep);
    REQUIRE(scaledMajorSweepSource);
    const std::size_t scaledMajorSweepFixture = sources.size();
    sources.emplace_back(*scaledMajorSweepSource);
    RS_Polyline scaledCorner;
    scaledCorner.addVertex({10.0, -20.0}, 0.2);
    scaledCorner.addVertex({10.002, -20.0});
    scaledCorner.addVertex({10.002, -19.998});
    scaledCorner.endPolyline();
    const auto scaledCornerSource = LC_OffsetSourceGeometry::capture(scaledCorner);
    REQUIRE(scaledCornerSource);
    const std::size_t scaledCornerFixture = sources.size();
    sources.emplace_back(*scaledCornerSource);
    RS_Polyline scaledCornerAtLargerScale;
    scaledCornerAtLargerScale.addVertex({10.0, -20.0}, 0.2);
    scaledCornerAtLargerScale.addVertex({10.02, -20.0});
    scaledCornerAtLargerScale.addVertex({10.02, -19.98});
    scaledCornerAtLargerScale.endPolyline();
    const auto scaledCornerAtLargerScaleSource = LC_OffsetSourceGeometry::capture(scaledCornerAtLargerScale);
    REQUIRE(scaledCornerAtLargerScaleSource);
    const std::size_t scaledCornerAtLargerScaleFixture = sources.size();
    sources.emplace_back(*scaledCornerAtLargerScaleSource);
    RS_Polyline scaledCornerLarge;
    scaledCornerLarge.addVertex({1e6, -2e6}, 0.2);
    scaledCornerLarge.addVertex({1e6 + 2e4, -2e6});
    scaledCornerLarge.addVertex({1e6 + 2e4, -2e6 + 2e4});
    scaledCornerLarge.endPolyline();
    const auto scaledCornerLargeSource = LC_OffsetSourceGeometry::capture(scaledCornerLarge);
    REQUIRE(scaledCornerLargeSource);
    const std::size_t scaledCornerLargeFixture = sources.size();
    sources.emplace_back(*scaledCornerLargeSource);
    const std::array<std::size_t, 2> initialCircleFixtures{{smallCircleFixture, largeCircleFixture}};
    std::vector<std::pair<LC_OffsetSourceDefinition, RS_SplineData>> cacheCandidates;
    std::size_t multiBranchCacheCount = 0;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        const qint64 requestId = static_cast<qint64>(i + 1);
        const auto scaledCircle = std::find_if(scaledCircleFixtures.begin(), scaledCircleFixtures.end(),
            [i](const auto& fixture) { return fixture.fixture == i; });
        const auto thinEllipse =
            std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseCusp = std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                                  [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseArc = std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                                 [i](const auto& fixture) { return fixture.first == i; });
        const bool negativeSplinePoints = std::find(negativeSplinePointsFixtures.begin(),
                                                    negativeSplinePointsFixtures.end(), i) !=
            negativeSplinePointsFixtures.end();
        const auto multiSpanRational = std::find_if(multiSpanRationalFixtures.begin(),
            multiSpanRationalFixtures.end(), [i](const MultiSpanRationalFixture& fixture) {
                return fixture.index == i;
            });
        const auto degreeMultiplicityCorner = std::find_if(
            degreeMultiplicityCornerFixtures.begin(), degreeMultiplicityCornerFixtures.end(),
            [i](const DegreeMultiplicityCornerFixture& fixture) { return fixture.index == i; });
        const auto degreeMinusOneMultiplicity = std::find_if(
            degreeMinusOneMultiplicityFixtures.begin(), degreeMinusOneMultiplicityFixtures.end(),
            [i](const DegreeMinusOneMultiplicityFixture& fixture) { return fixture.index == i; });
        const double sourceDistance = negativeSplinePoints                                                      ? -.25
            : i >= scaledLineFixtureStart && i < scaledLineFixtureEnd
            ? scaledLineDistances[i - scaledLineFixtureStart]
            : degreeMinusOneMultiplicity != degreeMinusOneMultiplicityFixtures.end()        ? degreeMinusOneMultiplicity->signedDistance
            : degreeMultiplicityCorner != degreeMultiplicityCornerFixtures.end()             ? degreeMultiplicityCorner->signedDistance
            : multiSpanRational != multiSpanRationalFixtures.end()                           ? .15
            : scaledCircle != scaledCircleFixtures.end()                                 ? 0.2 * scaledCircle->scale
            : thinEllipseCusp != thinEllipseCuspFixtures.end()                           ? thinEllipseCusp->second
            : thinEllipse != thinEllipseFixtures.end()                                   ? thinEllipse->second
            : thinEllipseArc != thinEllipseArcFixtures.end()                             ? thinEllipseArc->second
            : (i == narrowShortSeamArcFixture || i == reversedNarrowShortSeamArcFixture) ? 1e-6
            : i == mixedBulgeFixture                                                     ? -.25
            : i == smallCircleFixture                                                    ? 2e-5
            : i == largeCircleFixture                                                    ? 2e3
            : i == nearParallelParabolaFixture                                           ? .01
            : i == rotatedWideAxisEllipseArcFixture ||
                  i == rotatedWideAxisReversedEllipseArcFixture                          ? .1
            : i == rotatedWideAxisNearCuspEllipseFixture                                 ? 2.4
            : i == rotatedWideAxisAtCuspEllipseFixture                                   ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspEllipseFixture                                 ? 1.1 * (16.0 / 6.0)
            : i == rotatedWideAxisOutwardNearCuspEllipseFixture                          ? 2.4
            : i == rotatedWideAxisNearCuspEllipseArcFixture                              ? 2.4
            : i == rotatedWideAxisReversedNearCuspEllipseArcFixture                      ? 2.4
            : i == rotatedWideAxisAtCuspEllipseArcFixture                                ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspEllipseArcFixture                              ? 1.1 * (16.0 / 6.0)
            : i == rotatedWideAxisAtCuspReversedEllipseArcFixture                        ? 16.0 / 6.0
            : i == rotatedWideAxisOverCuspReversedEllipseArcFixture                      ? 1.1 * (16.0 / 6.0)
            : i == largeOriginParabolaFixture                                            ? 2500.0
            : i == translatedSmallParabolaFixture                                        ? 0.00025
            : i == smallLargeOriginParabolaFixture                                       ? 0.0005
            : i == rotatedSmallLargeOriginParabolaFixture                               ? 0.0005
            : i == reversedTraversalParabolaFixture                                     ? 0.25
            : i == reversedBoundsHyperbolaNearFixture                                    ? .9
            : i == reversedBoundsHyperbolaFarFixture                                     ? 3.6
            : i == translatedThinHyperbolaNearFixture                                    ? .04
            : i == translatedThinHyperbolaFarFixture                                     ? .16
            : i == 21                                                                    ? .1
            : i == 24                                                                    ? 1.9
            : i == scaledMajorSweepFixture                                               ? 2500.0
            : i == scaledCornerLargeFixture                                              ? 2500.0
            : i == scaledCornerAtLargerScaleFixture                                      ? 0.0025
            : i == scaledCornerFixture                                                   ? 0.00025
                                                                                         : .25;
        const Req::Request input{token(requestId),
                                 Req::GenerateSource{LC_OffsetSourceDefinition{sources[i], sourceDistance, 1e-4, false}, {}}};
        Receipts receipts;
        REQUIRE(owned.get().submit(input, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(completion.reply().result);
        CAPTURE(i, result.ordinary.size());
        REQUIRE(result.engineStatus);
        const auto expectedSingular = std::find(expectedSingularThinCuspFixtures.begin(), expectedSingularThinCuspFixtures.end(), i);
        if (expectedSingular != expectedSingularThinCuspFixtures.end()) {
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::SingularOffset);
            CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::None);
            CHECK(result.ordinary.empty());
            CHECK_FALSE(completion.native(attributes));
            CHECK_FALSE(completion.ordinary(attributes));
            continue;
        }
        CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        if (i == stationarySplinePointsFixture || i == multipleStationarySplinePointsFixture ||
            i == stationaryPlateauSplinePointsFixture || i == leadingStationarySplinePointsFixture ||
            i == trailingStationarySplinePointsFixture ||
            std::any_of(closedStationarySplinePointsFixtures.begin(), closedStationarySplinePointsFixtures.end(),
                        [i](const ClosedStationaryFixture& fixture) { return fixture.positive == i; }) ||
            std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
                negativeSplinePointsFixtures.end()) {
            if (std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
                negativeSplinePointsFixtures.end()) {
                REQUIRE_FALSE(result.ordinary.empty());
                for (const auto& branch : result.ordinary)
                    CHECK(((std::holds_alternative<RS_SplineData>(branch)) ||
                           (std::holds_alternative<Req::Segment>(branch))));
            }
            else {
                CHECK(result.ordinary.size() == 1);
                REQUIRE(result.ordinary.size() == 1);
                CHECK(std::holds_alternative<RS_SplineData>(result.ordinary.front()));
            }
        }
        if (i == closedControlPointsFixture) {
            REQUIRE(result.ordinary.size() == 1);
            CHECK(std::holds_alternative<RS_SplineData>(result.ordinary.front()));
        }
        const auto expectedVanished = std::find_if(expectedVanishingThinCuspFixtures.begin(), expectedVanishingThinCuspFixtures.end(),
                                                   [i](const auto& fixture) { return fixture.first == i; });
        if (expectedVanished != expectedVanishingThinCuspFixtures.end()) {
            REQUIRE(result.ordinary.size() == expectedVanished->second);
            CHECK_FALSE(completion.native(attributes));
            auto branches = completion.ordinary(attributes);
            REQUIRE(branches);
            CHECK(branches->size() == expectedVanished->second);
            continue;
        }
        if (i == 13) {
            REQUIRE(result.ordinary.size() == 1);
            const auto* cache = std::get_if<RS_SplineData>(&result.ordinary.front());
            REQUIRE(cache);
            auto directSource = sources[i].makeEntity();
            REQUIRE(directSource);
            const LC_OffsetSourceDefinition directDefinition{sources[i], .25, 1e-4, false};
            const auto directOptionsValue = LC_OffsetWorkerTolerance::directOptions(directDefinition, *directSource);
            REQUIRE(directOptionsValue);
            const auto directOptions = *directOptionsValue;
            const auto directGeometry =
                LC_CurveOffset::buildDirectBranches(*directSource, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .25),
                                                    directOptions, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(directGeometry.status == LC_CurveOffsetStatus::Ok);
            const auto directMaterialized =
                LC_CurveOffset::materializeBranches(*directSource, directGeometry, directOptions, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(directMaterialized.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(directMaterialized.entities.size() == 1);
            const auto* directSpline = dynamic_cast<const RS_Spline*>(directMaterialized.entities.front().get());
            REQUIRE(directSpline);
            const auto& directCache = directSpline->getData();
            INFO("direct controls=" << directCache.controlPoints.size() << " knots=" << directCache.knotslist.size()
                                    << " weights=" << directCache.weights.size() << " degree=" << directCache.degree
                                    << " type=" << static_cast<int>(directCache.type));
            CHECK(directSpline->validate());
            CHECK(directCache.knotslist.size() == directCache.controlPoints.size() + static_cast<std::size_t>(directCache.degree) + 1);
            CHECK(directCache.weights.size() == directCache.controlPoints.size());
            exactCache(directCache, *cache);
        }
        CHECK_FALSE(completion.native(attributes));
        auto entities = completion.ordinary(attributes);
        REQUIRE(entities);
        REQUIRE_FALSE(entities->empty());
        for (const auto& entity : *entities) {
            CHECK(entity->getParent() == &owner);
            CHECK(entity->getLayer(false) == &layer);
            CHECK((entity->rtti() == RS2::EntityLine || entity->rtti() == RS2::EntitySpline));
        }
        auto editable = completion.nativeSource(attributes);
        RS_SplineData canonicalCache;
        const bool cacheRepresentable = LC_OffsetWorkerSourceCache::combine(result.ordinary, canonicalCache);
        if (i == 13 || i == 15 || i == 20 || i == smallCircleFixture || i == largeCircleFixture || i == nearParallelParabolaFixture ||
            i == nearFullArcFixture || i == narrowSeamArcFixture || i == reversedNarrowSeamArcFixture || i == shortSeamCrossingArcFixture ||
            i == narrowShortSeamArcFixture || i == reversedNarrowShortSeamArcFixture || i == reversedBoundsHyperbolaNearFixture ||
            i == reversedBoundsHyperbolaFarFixture || i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaFarFixture ||
            i == smallLargeOriginParabolaFixture || i == rotatedSmallLargeOriginParabolaFixture ||
            i == reversedTraversalParabolaFixture ||
            i + 3 >= sources.size() || (i >= scaledLineFixtureStart && i < scaledLineFixtureEnd) ||
            multiSpanRational != multiSpanRationalFixtures.end() ||
            scaledCircle != scaledCircleFixtures.end() || thinEllipse != thinEllipseFixtures.end() ||
            thinEllipseCusp != thinEllipseCuspFixtures.end() || thinEllipseArc != thinEllipseArcFixtures.end() ||
            i == rotatedWideAxisEllipseFixture || i == rotatedWideAxisEllipseArcFixture ||
            i == rotatedWideAxisReversedEllipseArcFixture ||
            i == rotatedWideAxisNearCuspEllipseFixture ||
            i == rotatedWideAxisAtCuspEllipseFixture ||
            i == rotatedWideAxisOverCuspEllipseFixture ||
            i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
            i == rotatedWideAxisNearCuspEllipseArcFixture ||
            i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspEllipseArcFixture ||
            i == rotatedWideAxisOverCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
            i == rotatedWideAxisOverCuspReversedEllipseArcFixture)
            REQUIRE(cacheRepresentable);
        CHECK(static_cast<bool>(editable) == cacheRepresentable);
        if (cacheRepresentable) {
            if (result.ordinary.size() > 1)
                ++multiBranchCacheCount;
            REQUIRE(editable);
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK_FALSE(editable->hasEditableDefinition());
            exactCache(editable->getData(), canonicalCache);
            REQUIRE(editable->sourceDefinition());
            cacheCandidates.emplace_back(*editable->sourceDefinition(), editable->getData());
            auto toleranceSource = editable->sourceDefinition()->source.makeEntity();
            REQUIRE(toleranceSource);
            const auto expectedOptions = LC_OffsetWorkerTolerance::directOptions(*editable->sourceDefinition(), *toleranceSource);
            REQUIRE(expectedOptions);
            CHECK(editable->checkedWorldTolerance() == expectedOptions->tolerance.requestedGeometry);
            CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(std::get<Req::GenerateSource>(input.operation).definition));
            std::unique_ptr<RS_Entity> cloned{editable->clone()};
            const auto* clonedOffset = dynamic_cast<const LC_OffsetCurve*>(cloned.get());
            REQUIRE(clonedOffset);
            CHECK(clonedOffset->hasGeneralizedSourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*clonedOffset->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(*editable->sourceDefinition()));
            const auto cacheStamp = RS_Spline::geometryFingerprint(editable->getData());
            const auto sourceBeforeMove = Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source);
            CHECK(editable->setDistance(.5).refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            editable->move({2, 3});
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK(editable->sourceDefinition()->signedDistance == sourceDistance);
            const bool movedExactly = RS_Spline::geometryFingerprint(editable->getData()) != cacheStamp;
            auto movedSource = std::get<Req::GenerateSource>(input.operation).definition.source.makeEntity();
            REQUIRE(movedSource);
            movedSource->move({2, 3});
            const auto expectedSource = LC_OffsetSourceGeometry::capture(*movedSource);
            REQUIRE(expectedSource);
            if (movedExactly) {
                if (thinEllipseArc != thinEllipseArcFixtures.end() || thinEllipseCusp != thinEllipseCuspFixtures.end()) {
                    const auto* actual = std::get_if<RS_EllipseData>(&editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<RS_EllipseData>(&expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    const auto ulp = [](const double value) {
                        return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                    };
                    const auto checkCoordinate = [&](const double value, const double reference) {
                        CHECK(std::abs(value - reference) <= std::max(1e-12 * 100.0, 8.0 * ulp(reference)));
                    };
                    checkCoordinate(actual->center.x, expected->center.x);
                    checkCoordinate(actual->center.y, expected->center.y);
                    checkCoordinate(actual->majorP.x, expected->majorP.x);
                    checkCoordinate(actual->majorP.y, expected->majorP.y);
                    CHECK(actual->ratio == expected->ratio);
                    CHECK(actual->angle1 == expected->angle1);
                    CHECK(actual->angle2 == expected->angle2);
                    CHECK(actual->reversed == expected->reversed);
                }
                else if (i == transformedTangentFitPointFixture ||
                         i == negativeTransformedTangentFitPointFixture ||
                         i == reversedTangentFitPointFixture ||
                         i == negativeReversedTangentFitPointFixture ||
                         i == nonuniformTangentFitPointFixture ||
                         i == negativeNonuniformTangentFitPointFixture ||
                         i == shearedTangentFitPointFixture ||
                         i == negativeShearedTangentFitPointFixture) {
                    const auto* actual = std::get_if<LC_SplinePointsData>(
                        &editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<LC_SplinePointsData>(
                        &expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    CHECK(actual->closed == expected->closed);
                    CHECK(actual->cut == expected->cut);
                    CHECK(actual->useControlPoints == expected->useControlPoints);
                    CHECK(actual->fitTangentsConstrained == expected->fitTangentsConstrained);
                    CHECK(actual->fitTolerance == expected->fitTolerance);
                    const auto checkPoints = [](const std::vector<RS_Vector>& lhs,
                                                const std::vector<RS_Vector>& rhs) {
                        REQUIRE(lhs.size() == rhs.size());
                        for (std::size_t point = 0; point < lhs.size(); ++point) {
                            const double scale = std::max({1.0, std::abs(lhs[point].x),
                                std::abs(lhs[point].y), std::abs(rhs[point].x),
                                std::abs(rhs[point].y)});
                            CHECK(lhs[point].distanceTo(rhs[point]) <=
                                  256.0 * std::numeric_limits<double>::epsilon() * scale);
                        }
                    };
                    checkPoints(actual->splinePoints, expected->splinePoints);
                    checkPoints(actual->controlPoints, expected->controlPoints);
                    const double tangentScale = std::max({1.0,
                        actual->fitStartTangent.magnitude(),
                        actual->fitEndTangent.magnitude(),
                        expected->fitStartTangent.magnitude(),
                        expected->fitEndTangent.magnitude()});
                    const double tangentTolerance = 256.0 *
                        std::numeric_limits<double>::epsilon() * tangentScale;
                    CHECK(actual->fitStartTangent.distanceTo(expected->fitStartTangent) <=
                          tangentTolerance);
                    CHECK(actual->fitEndTangent.distanceTo(expected->fitEndTangent) <=
                          tangentTolerance);
                }
                else if (i == rotatedWideAxisEllipseFixture || i == rotatedWideAxisEllipseArcFixture ||
                         i == rotatedWideAxisReversedEllipseArcFixture ||
                         i == rotatedWideAxisNearCuspEllipseFixture ||
                         i == rotatedWideAxisAtCuspEllipseFixture ||
                         i == rotatedWideAxisOverCuspEllipseFixture ||
                         i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
                         i == rotatedWideAxisNearCuspEllipseArcFixture ||
                         i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
                         i == rotatedWideAxisAtCuspEllipseArcFixture ||
                         i == rotatedWideAxisOverCuspEllipseArcFixture ||
                         i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
                         i == rotatedWideAxisOverCuspReversedEllipseArcFixture) {
                    const auto* actual = std::get_if<RS_EllipseData>(
                        &editable->sourceDefinition()->source.value);
                    const auto* expected = std::get_if<RS_EllipseData>(
                        &expectedSource->value);
                    REQUIRE(actual);
                    REQUIRE(expected);
                    auto actualCanonical = *actual;
                    auto expectedCanonical = *expected;
                    REQUIRE(Geo::normaliseBasis(actualCanonical));
                    REQUIRE(Geo::normaliseBasis(expectedCanonical));
                    CHECK(Req::Values::encodeSourceGeometry(
                              LC_OffsetSourceGeometry{actualCanonical}) ==
                          Req::Values::encodeSourceGeometry(
                              LC_OffsetSourceGeometry{expectedCanonical}));
                }
                else {
                    CHECK(Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source) ==
                          Req::Values::encodeSourceGeometry(*expectedSource));
                }
            }
            else {
                CHECK(RS_Spline::geometryFingerprint(editable->getData()) == cacheStamp);
                CHECK(Req::Values::encodeSourceGeometry(editable->sourceDefinition()->source) == sourceBeforeMove);
            }
            const auto previousDirection = editable->sourceDefinition()->cacheReversed;
            if (result.ordinary.size() > 1) {
                Geo::WorkBudget layoutBudget;
                const auto layout = Geo::inspectCacheLayout(editable->getData(), layoutBudget);
                CHECK(layout.status == Geo::CacheLayoutStatus::Ok);
                INFO("composite layout=" << static_cast<int>(layout.status) << " controls=" << editable->getData().controlPoints.size()
                                         << " knots=" << editable->getData().knotslist.size()
                                         << " midpoint valid=" << Geo::isFinite2D(editable->getMiddlePoint()));
                auto reversedData = editable->getData();
                const double knotSum = reversedData.knotslist.front() + reversedData.knotslist.back();
                for (double& knot : reversedData.knotslist)
                    knot = knotSum - knot;
                std::reverse(reversedData.knotslist.begin(), reversedData.knotslist.end());
                std::reverse(reversedData.controlPoints.begin(), reversedData.controlPoints.end());
                std::reverse(reversedData.weights.begin(), reversedData.weights.end());
                RS_Spline reversedCheck{nullptr, reversedData};
                CHECK(reversedCheck.validate());
            }
            editable->revertDirection();
            REQUIRE(editable->hasGeneralizedSourceDefinition());
            CHECK(editable->sourceDefinition()->cacheReversed == !previousDirection);
        }
        else
            CHECK_FALSE(editable);
    }
    CHECK(multiBranchCacheCount > 0);

    // A dyadic linear spline and offset have exactly representable geometry,
    // so this case proves typed movement succeeds when the cache certificate
    // can be transported exactly rather than only testing refusal behavior.
    RS_SplineData linear;
    linear.degree = 1;
    linear.controlPoints = {{0, 0}, {2, 0}};
    linear.knotslist = {0, 0, 1, 1};
    linear.weights = {1, 1};
    const LC_OffsetSourceDefinition linearDefinition{LC_OffsetSourceGeometry{linear}, .25, 0, false};
    REQUIRE_FALSE(cacheCandidates.empty());
    qint64 nextRequestId = static_cast<qint64>(sources.size() + 1);
    std::size_t replacementsApplied = 0;
    std::vector<LC_OffsetSourceGeometry::Kind> replacementRefusals;
    for (const auto& [sourceDefinition, cache] : cacheCandidates) {
        const Req::Request validationInput{token(nextRequestId), Req::ValidateSourceCache{cache, sourceDefinition, {}}};
        Receipts validationReceipts;
        REQUIRE(owned.get().submit(validationInput, Client::Mode::Commit, validationReceipts.into(0)));
        rt.until([&] { return validationReceipts.calls[0] != 0; });
        auto& validationCompletion = completed(validationReceipts.at(0), nextRequestId, 8);
        const auto& validation = std::get<Reply::Native>(validationCompletion.reply().result);
        CHECK(validation.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validation.changed);
        auto validatedNative = validationCompletion.nativeValidatedSource(attributes);
        REQUIRE(validatedNative);
        REQUIRE(validatedNative->sourceDefinition());
        auto toleranceSource = validatedNative->sourceDefinition()->source.makeEntity();
        REQUIRE(toleranceSource);
        const auto expectedOptions = LC_OffsetWorkerTolerance::directOptions(*validatedNative->sourceDefinition(), *toleranceSource);
        REQUIRE(expectedOptions);
        CHECK(validatedNative->checkedWorldTolerance() == expectedOptions->tolerance.requestedGeometry);
        CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) ==
              Req::Values::encodeSourceDefinition(sourceDefinition));
        exactCache(validatedNative->getData(), cache);

        auto replacementDefinition = *validatedNative->sourceDefinition();
        auto replacementSource = replacementDefinition.source.makeEntity();
        REQUIRE(replacementSource);
        replacementSource->move({2, 3});
        const auto replacementGeometry = LC_OffsetSourceGeometry::capture(*replacementSource);
        REQUIRE(replacementGeometry);
        replacementDefinition.source = *replacementGeometry;
        const auto previousFingerprint = RS_Spline::geometryFingerprint(validatedNative->getData());
        const auto previousDefinition = Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition());
        auto edit = LC_OffsetWorkerEdit::prepareSourceDefinition(*validatedNative, replacementDefinition, {});
        REQUIRE(edit.generateSource());
        const qint64 replacementId = nextRequestId + 1;
        Receipts editReceipts;
        REQUIRE(owned.get().submit({token(replacementId), *edit.generateSource()}, Client::Mode::Commit,
            editReceipts.into(0)));
        rt.until([&] { return editReceipts.calls[0] != 0; });
        const auto& editCompletion = completed(editReceipts.at(0), replacementId, 7);
        const auto editOutcome = editCompletion.apply(*validatedNative);
        if (editOutcome) {
            ++replacementsApplied;
            CHECK(editOutcome.changed);
            REQUIRE(validatedNative->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) ==
                Req::Values::encodeSourceDefinition(replacementDefinition));
            CHECK(RS_Spline::geometryFingerprint(validatedNative->getData()) != previousFingerprint);
        } else {
            CAPTURE(sourceDefinition.source.kind(), editOutcome.refusal);
            CHECK(editOutcome.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            replacementRefusals.push_back(sourceDefinition.source.kind());
            CHECK(Req::Values::encodeSourceDefinition(*validatedNative->sourceDefinition()) == previousDefinition);
            CHECK(RS_Spline::geometryFingerprint(validatedNative->getData()) == previousFingerprint);
        }
        nextRequestId += 2;
    }
    CHECK(replacementsApplied + replacementRefusals.size() == cacheCandidates.size());
    CHECK(replacementsApplied == cacheCandidates.size());
    CHECK(replacementRefusals.empty());

    const std::size_t scaledCornerOppositeFixture = sources.size();
    sources.emplace_back(*scaledCornerSource);
    const std::size_t scaledCornerOppositeAtLargerScaleFixture = sources.size();
    sources.emplace_back(*scaledCornerAtLargerScaleSource);
    const std::size_t scaledCornerLargeOppositeFixture = sources.size();
    sources.emplace_back(*scaledCornerLargeSource);
    const std::size_t largeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t largeOriginParabolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t largeOriginParabolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{largeOriginParabola});
    const std::size_t translatedSmallParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t translatedSmallParabolaNearFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t translatedSmallParabolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedSmallParabola});
    const std::size_t smallLargeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{smallLargeOriginParabola});
    const std::size_t rotatedSmallLargeOriginParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{rotatedSmallLargeOriginParabola});
    const std::size_t reversedTraversalParabolaOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedTraversalParabola});
    const std::size_t reversedBoundsHyperbolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t reversedBoundsHyperbolaFarOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{reversedBoundsHyperbolaData});
    const std::size_t translatedThinHyperbolaNearOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});
    const std::size_t translatedThinHyperbolaFarOppositeFixture = sources.size();
    sources.emplace_back(LC_OffsetSourceGeometry{translatedThinLeftHyperbolaData});

    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory persistenceDirectory("offset-worker-produced-legacy-roundtrip");
    RS_Graphic persistenceGraphic;
    persistenceGraphic.initForNewDocument();
    auto* persistenceLayer = persistenceGraphic.findLayer("0");
    REQUIRE(persistenceLayer);
    struct PersistedGeometry {
        std::size_t sourceFixture;
        RS2::EntityType type;
        RS_Vector start;
        RS_Vector end;
        RS_Vector minimum;
        RS_Vector maximum;
        RS_VectorSolutions references;
        double length = 0.0;
        bool reversedArc = false;
        std::optional<RS_SplineData> splineData;
    };
    std::vector<PersistedGeometry> persistedGeometry;
    std::array<std::optional<LC_CurveOffsetSide>, 2> reversedBoundsHyperbolaResolvedSides{};
    std::array<std::optional<LC_CurveOffsetSide>, 2> translatedThinHyperbolaResolvedSides{};
    const auto persistenceGeometry = [](const RS_Entity& entity, const std::size_t sourceFixture) {
        PersistedGeometry result{sourceFixture, entity.rtti(), entity.getStartpoint(), entity.getEndpoint(),
                                 entity.getMin(), entity.getMax(), entity.getRefPoints(), entity.getLength(), false,
                                 std::nullopt};
        if (const auto* arc = dynamic_cast<const RS_Arc*>(&entity))
            result.reversedArc = arc->getData().reversed;
        if (const auto* spline = dynamic_cast<const RS_Spline*>(&entity))
            result.splineData = spline->getData();
        return result;
    };
    struct OppositeLineFixture {
        std::size_t fixture;
        std::size_t profile;
    };
    std::vector<OppositeLineFixture> oppositeLineFixtures;
    for (std::size_t profile = 0; profile < scaledLineFixtureEnd - scaledLineFixtureStart; ++profile) {
        const std::size_t fixture = sources.size();
        sources.push_back(sources[scaledLineFixtureStart + profile]);
        oppositeLineFixtures.push_back({fixture, profile});
    }
    const auto scaledLineProfile = [&](const std::size_t fixture) -> std::optional<std::size_t> {
        if (fixture >= scaledLineFixtureStart && fixture < scaledLineFixtureEnd)
            return fixture - scaledLineFixtureStart;
        const auto found = std::find_if(oppositeLineFixtures.begin(), oppositeLineFixtures.end(),
            [fixture](const OppositeLineFixture& candidate) { return candidate.fixture == fixture; });
        if (found == oppositeLineFixtures.end()) return std::nullopt;
        return found->profile;
    };
    std::vector<std::size_t> allScaledLineFixtures;
    allScaledLineFixtures.reserve((scaledLineFixtureEnd - scaledLineFixtureStart) + oppositeLineFixtures.size());
    for (std::size_t fixture = scaledLineFixtureStart; fixture < scaledLineFixtureEnd; ++fixture)
        allScaledLineFixtures.push_back(fixture);
    for (const OppositeLineFixture& fixture : oppositeLineFixtures)
        allScaledLineFixtures.push_back(fixture.fixture);
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i, sources[i].kind());
        const auto expectedVanished = std::find_if(expectedVanishingThinCuspFixtures.begin(), expectedVanishingThinCuspFixtures.end(),
                                                   [i](const auto& fixture) { return fixture.first == i; });
        auto entity = sources[i].makeEntity();
        REQUIRE(entity);
        const bool reversedBoundsHyperbolaFixture = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaFarFixture ||
            i == reversedBoundsHyperbolaNearOppositeFixture || i == reversedBoundsHyperbolaFarOppositeFixture;
        const bool reversedBoundsHyperbolaOpposite =
            i == reversedBoundsHyperbolaNearOppositeFixture || i == reversedBoundsHyperbolaFarOppositeFixture;
        const bool translatedThinHyperbolaFixture = i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaFarFixture ||
            i == translatedThinHyperbolaNearOppositeFixture || i == translatedThinHyperbolaFarOppositeFixture;
        const bool translatedThinHyperbolaOpposite =
            i == translatedThinHyperbolaNearOppositeFixture || i == translatedThinHyperbolaFarOppositeFixture;
        const auto scaledCircle =
            std::find_if(scaledCircleFixtures.begin(), scaledCircleFixtures.end(),
                         [i](const auto& fixture) { return fixture.fixture == i; });
        const auto thinEllipse =
            std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseCusp = std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                                  [i](const auto& fixture) { return fixture.first == i; });
        const auto thinEllipseArc = std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                                 [i](const auto& fixture) { return fixture.first == i; });
        const bool interiorPick = std::find(reversed100To1InteriorPickFixtures.begin(), reversed100To1InteriorPickFixtures.end(), i) !=
            reversed100To1InteriorPickFixtures.end();
        const bool exterior100To1Pick =
            std::find(reversed100To1ExteriorPickFixtures.begin(), reversed100To1ExteriorPickFixtures.end(), i) !=
            reversed100To1ExteriorPickFixtures.end();
        const bool exteriorPick = std::find(reversed1000To1ExteriorPickFixtures.begin(), reversed1000To1ExteriorPickFixtures.end(), i) !=
            reversed1000To1ExteriorPickFixtures.end();
        const bool interior1000To1Pick =
            std::find(reversed1000To1InteriorPickFixtures.begin(), reversed1000To1InteriorPickFixtures.end(), i) !=
            reversed1000To1InteriorPickFixtures.end();
        RS_OffsetData offset;
        offset.coord = {3, 2};
        offset.sideFallback = {10, 10};
        offset.distance = .25;
        if (scaledCircle != scaledCircleFixtures.end()) {
            const auto& circle = std::get<RS_CircleData>(sources[i].value);
            offset.distance = 0.2 * scaledCircle->scale;
            const double pickRadius = (scaledCircle->inward ? 1.5 : 2.5) * scaledCircle->scale;
            offset.coord = circle.center + RS_Vector{pickRadius, 0.0};
            offset.sideFallback = offset.coord;
        }
        const auto lineProfile = scaledLineProfile(i);
        const auto oppositeLine = std::find_if(oppositeLineFixtures.begin(), oppositeLineFixtures.end(),
            [i](const OppositeLineFixture& fixture) { return fixture.fixture == i; });
        if (lineProfile) {
            const auto& line = std::get<RS_LineData>(sources[i].value);
            const double scale = scaledLineScales[*lineProfile];
            const RS_Vector tangent = (line.endpoint - line.startpoint).normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            const RS_Vector midpoint = (line.startpoint + line.endpoint) * 0.5;
            const double side = oppositeLine == oppositeLineFixtures.end() ? 1.0 : -1.0;
            offset.distance = scaledLineDistances[*lineProfile];
            offset.coord = midpoint + leftNormal * (side * 4.0 * scale);
            offset.sideFallback = offset.coord;
        }
        const auto multiSpanRational = std::find_if(multiSpanRationalFixtures.begin(),
            multiSpanRationalFixtures.end(), [i](const MultiSpanRationalFixture& fixture) {
                return fixture.index == i;
            });
        const auto degreeMultiplicityCorner = std::find_if(
            degreeMultiplicityCornerFixtures.begin(), degreeMultiplicityCornerFixtures.end(),
            [i](const DegreeMultiplicityCornerFixture& fixture) { return fixture.index == i; });
        const auto degreeMinusOneMultiplicity = std::find_if(
            degreeMinusOneMultiplicityFixtures.begin(), degreeMinusOneMultiplicityFixtures.end(),
            [i](const DegreeMinusOneMultiplicityFixture& fixture) { return fixture.index == i; });
        if (multiSpanRational != multiSpanRationalFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = 0.15;
            offset.coord = jet.point + leftNormal;
            offset.sideFallback = offset.coord;
        }
        if (degreeMultiplicityCorner != degreeMultiplicityCornerFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.25, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = std::abs(degreeMultiplicityCorner->signedDistance);
            const double side = degreeMultiplicityCorner->signedDistance > 0.0 ? 1.0 : -1.0;
            offset.coord = jet.point + leftNormal * (side * 0.2);
            offset.sideFallback = offset.coord;
        }
        if (degreeMinusOneMultiplicity != degreeMinusOneMultiplicityFixtures.end()) {
            auto source = sources[i].makeEntity();
            auto* spline = dynamic_cast<RS_Spline*>(source.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(0.2, LC_CurveEvaluationSide::Interior, jet));
            const RS_Vector tangent = jet.first.normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            offset.distance = std::abs(degreeMinusOneMultiplicity->signedDistance);
            const double side = degreeMinusOneMultiplicity->signedDistance > 0.0 ? 1.0 : -1.0;
            offset.coord = jet.point + leftNormal * (side * 0.2);
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisEllipseFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const RS_Vector majorDirection = ellipse.majorP.normalized();
            offset.distance = 0.25;
            offset.coord = ellipse.center + ellipse.majorP + majorDirection * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            const double parameter = (ellipse.angle1 + ellipse.angle2) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) +
                 minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = 0.1;
            offset.coord = point + outward * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisReversedEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            const double parameter = (ellipse.angle1 + ellipse.angle2) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) +
                 minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = 0.1;
            offset.coord = point + outward * offset.distance;
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedWideAxisNearCuspEllipseFixture ||
            i == rotatedWideAxisAtCuspEllipseFixture ||
            i == rotatedWideAxisOverCuspEllipseFixture ||
            i == rotatedWideAxisOutwardNearCuspEllipseFixture ||
            i == rotatedWideAxisNearCuspEllipseArcFixture ||
            i == rotatedWideAxisReversedNearCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspEllipseArcFixture ||
            i == rotatedWideAxisOverCuspEllipseArcFixture ||
            i == rotatedWideAxisAtCuspReversedEllipseArcFixture ||
            i == rotatedWideAxisOverCuspReversedEllipseArcFixture) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            offset.distance = i == rotatedWideAxisNearCuspEllipseFixture ? 2.4
                : i == rotatedWideAxisAtCuspEllipseFixture ? 16.0 / 6.0
                : i == rotatedWideAxisOverCuspEllipseFixture ? 1.1 * (16.0 / 6.0)
                : 2.4;
            offset.coord = i == rotatedWideAxisOutwardNearCuspEllipseFixture
                ? ellipse.center + ellipse.majorP.normalized() * (ellipse.majorP.magnitude() + offset.distance)
                : ellipse.center;
            offset.sideFallback = offset.coord;
        }
        if (thinEllipse != thinEllipseFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            offset.distance = thinEllipse->second;
            offset.coord = ellipse.center + ellipse.majorP * ((major + offset.distance) / major);
            offset.sideFallback = offset.coord;
        }
        if (thinEllipseCusp != thinEllipseCuspFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            offset.distance = thinEllipseCusp->second;
            offset.coord = ellipse.center;
            if ((ellipse.reversed && ellipse.ratio == 1e-2 && !interiorPick) || exterior100To1Pick ||
                (ellipse.reversed && ellipse.ratio == 1e-3 && !interior1000To1Pick) || exteriorPick)
                offset.coord += ellipse.majorP * 2.0;
            offset.sideFallback = offset.coord;
        }
        if (thinEllipseArc != thinEllipseArcFixtures.end()) {
            const auto& ellipse = std::get<RS_EllipseData>(sources[i].value);
            const double major = ellipse.majorP.magnitude();
            double end = ellipse.angle2;
            if (!ellipse.reversed && end < ellipse.angle1)
                end += 2.0 * M_PI;
            else if (ellipse.reversed && end > ellipse.angle1)
                end -= 2.0 * M_PI;
            const double parameter = (ellipse.angle1 + end) / 2.0;
            const RS_Vector majorUnit = ellipse.majorP / major;
            const RS_Vector minorUnit{-majorUnit.y, majorUnit.x};
            const RS_Vector minorP = minorUnit * (major * ellipse.ratio);
            const RS_Vector point = ellipse.center + ellipse.majorP * std::cos(parameter) + minorP * std::sin(parameter);
            const RS_Vector outward =
                (majorUnit * (major * ellipse.ratio * std::cos(parameter)) + minorUnit * (major * std::sin(parameter))).normalized();
            offset.distance = thinEllipseArc->second;
            offset.coord = point;
            offset.sideFallback = point + outward * offset.distance;
        }
        if (i == scaledCornerFixture || i == scaledCornerAtLargerScaleFixture) {
            const double scale = i == scaledCornerFixture ? 1e-3 : 1e-2;
            offset.distance = 0.25 * scale;
            offset.coord = {10.0 + 3.0 * scale, -20.0 + 2.0 * scale};
            offset.sideFallback = offset.coord;
        }
        if (i == scaledCornerLargeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 3e4, -2e6 + 2e4};
            offset.sideFallback = offset.coord;
        }
        if (i == scaledCornerLargeOppositeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 1e4, -2e6 + 3e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 5.3e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaOppositeFixture) {
            offset.distance = 2500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 4.7e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaNearFixture) {
            offset.distance = 500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 5.07e4};
            offset.sideFallback = offset.coord;
        }
        if (i == largeOriginParabolaNearOppositeFixture) {
            offset.distance = 500.0;
            offset.coord = {1e6 + 5e4, -2e6 + 4.93e4};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaFixture) {
            offset.distance = 0.00025;
            offset.coord = {10.005, -19.9947};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaOppositeFixture) {
            offset.distance = 0.00025;
            offset.coord = {10.005, -19.9953};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaNearFixture) {
            offset.distance = 0.00005;
            offset.coord = {10.005, -19.99494};
            offset.sideFallback = offset.coord;
        }
        if (i == translatedSmallParabolaNearOppositeFixture) {
            offset.distance = 0.00005;
            offset.coord = {10.005, -19.99506};
            offset.sideFallback = offset.coord;
        }
        if (i == smallLargeOriginParabolaFixture || i == smallLargeOriginParabolaOppositeFixture) {
            offset.distance = 0.0005;
            offset.coord = {1e6 + 0.05, -2e6 + (i == smallLargeOriginParabolaFixture ? 0.053 : 0.047)};
            offset.sideFallback = offset.coord;
        }
        if (i == rotatedSmallLargeOriginParabolaFixture || i == rotatedSmallLargeOriginParabolaOppositeFixture) {
            offset.distance = 0.0005;
            const auto& data = std::get<LC_ParabolaData>(sources[i].value);
            const RS_Vector midpoint = (data.m_controlPoints[0] + data.m_controlPoints[1] * 2.0 + data.m_controlPoints[2]) * 0.25;
            const RS_Vector tangent = (data.m_controlPoints[2] - data.m_controlPoints[0]).normalized();
            const RS_Vector normal{-tangent.y, tangent.x};
            const double side = i == rotatedSmallLargeOriginParabolaFixture ? 1.0 : -1.0;
            offset.coord = midpoint + normal * (side * 0.003);
            offset.sideFallback = offset.coord;
        }
        if (i == reversedTraversalParabolaFixture || i == reversedTraversalParabolaOppositeFixture) {
            offset.distance = 0.25;
            const auto& data = std::get<LC_ParabolaData>(sources[i].value);
            const RS_Vector midpoint = (data.m_controlPoints[0] + data.m_controlPoints[1] * 2.0 + data.m_controlPoints[2]) * 0.25;
            const RS_Vector tangent = (data.m_controlPoints[2] - data.m_controlPoints[0]).normalized();
            const RS_Vector normal{-tangent.y, tangent.x};
            const double side = i == reversedTraversalParabolaFixture ? 1.0 : -1.0;
            offset.coord = midpoint + normal * (side * 1.5);
            offset.sideFallback = offset.coord;
        }
        if (reversedBoundsHyperbolaFixture || translatedThinHyperbolaFixture) {
            const auto& data = std::get<LC_HyperbolaData>(sources[i].value);
            const double a = data.majorP.magnitude();
            const double b = a * data.ratio;
            const double branchSign = data.reversed ? -1.0 : 1.0;
            const RS_Vector vertex = data.center + RS_Vector{branchSign * a, 0.0}.rotated(data.majorP.angle());
            const double traversalSign = data.angle2 >= data.angle1 ? 1.0 : -1.0;
            const RS_Vector tangent = (RS_Vector{0.0, b}.rotated(data.majorP.angle()) * traversalSign).normalized();
            const RS_Vector leftNormal{-tangent.y, tangent.x};
            const bool near = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture ||
                i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaNearOppositeFixture;
            offset.distance = (i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture) ? .9 : 3.6;
            if (translatedThinHyperbolaFixture)
                offset.distance = near ? .04 : .16;
            offset.coord = vertex +
                leftNormal * (offset.distance * ((reversedBoundsHyperbolaOpposite || translatedThinHyperbolaOpposite) ? -2.0 : 2.0));
            offset.sideFallback = offset.coord;
        }
        if (i == tangentFitPointFixture || i == negativeTangentFitPointFixture ||
            i == reversedTangentFitPointFixture ||
            i == negativeReversedTangentFitPointFixture ||
            i == transformedTangentFitPointFixture ||
            i == negativeTransformedTangentFitPointFixture ||
            i == nonuniformTangentFitPointFixture ||
            i == negativeNonuniformTangentFitPointFixture ||
            i == shearedTangentFitPointFixture ||
            i == negativeShearedTangentFitPointFixture ||
            i == startOnlyTangentFitPointFixture ||
            i == negativeStartOnlyTangentFitPointFixture ||
            i == endOnlyTangentFitPointFixture ||
            i == negativeEndOnlyTangentFitPointFixture ||
            i == threePointTangentFitPointFixture ||
            i == negativeThreePointTangentFitPointFixture ||
            i == fivePointTangentFitPointFixture ||
            i == negativeFivePointTangentFitPointFixture ||
            i == sixPointTangentFitPointFixture ||
            i == negativeSixPointTangentFitPointFixture ||
            i == sevenPointTangentFitPointFixture ||
            i == negativeSevenPointTangentFitPointFixture ||
            i == eightPointTangentFitPointFixture ||
            i == negativeEightPointTangentFitPointFixture) {
            const auto* spline = dynamic_cast<const LC_SplinePoints*>(entity.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            const double pickParameter =
                i == threePointTangentFitPointFixture ||
                i == negativeThreePointTangentFitPointFixture ? 0.5 :
                i == sixPointTangentFitPointFixture ||
                i == negativeSixPointTangentFitPointFixture ||
                i == sevenPointTangentFitPointFixture ||
                i == negativeSevenPointTangentFitPointFixture ||
                i == eightPointTangentFitPointFixture ||
                i == negativeEightPointTangentFitPointFixture ? 2.5 : 1.5;
            REQUIRE(spline->tryEvaluateJet(pickParameter,
                                           LC_CurveEvaluationSide::Interior, jet));
            const double speed = jet.first.magnitude();
            REQUIRE(speed > 0.0);
            const RS_Vector normal{-jet.first.y / speed, jet.first.x / speed};
            const double pickSide =
                i == tangentFitPointFixture || i == reversedTangentFitPointFixture ||
                i == transformedTangentFitPointFixture ||
                i == nonuniformTangentFitPointFixture || i == shearedTangentFitPointFixture ||
                i == startOnlyTangentFitPointFixture || i == endOnlyTangentFitPointFixture ||
                i == threePointTangentFitPointFixture || i == fivePointTangentFitPointFixture ||
                i == sixPointTangentFitPointFixture ||
                i == sevenPointTangentFitPointFixture ||
                i == eightPointTangentFitPointFixture
                    ? 1.0 : -1.0;
            offset.coord = jet.point + normal * (pickSide * 0.5);
            offset.sideFallback = offset.coord;
        }
        const auto closedStationaryFixture = std::find_if(
            closedStationarySplinePointsFixtures.begin(), closedStationarySplinePointsFixtures.end(),
            [i](const ClosedStationaryFixture& fixture) {
                return fixture.positive == i || fixture.negative == i;
            });
        if (closedStationaryFixture != closedStationarySplinePointsFixtures.end()) {
            const auto* spline = dynamic_cast<const LC_SplinePoints*>(entity.get());
            REQUIRE(spline);
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(closedStationaryFixture->pickParameter,
                                           LC_CurveEvaluationSide::Interior, jet));
            const double speed = jet.first.magnitude();
            REQUIRE(speed > 0.0);
            const RS_Vector normal{-jet.first.y / speed, jet.first.x / speed};
            const double pickSide = closedStationaryFixture->positive == i ? 1.0 : -1.0;
            offset.coord = jet.point + normal * (pickSide * 0.5);
            offset.sideFallback = offset.coord;
        }
            if (i == scaledCornerOppositeFixture || i == scaledCornerOppositeAtLargerScaleFixture) {
                const double scale = i == scaledCornerOppositeFixture ? 1e-3 : 1e-2;
                offset.distance = 0.25 * scale;
                offset.coord = {10.0 + scale, -20.0 + 3.0 * scale};
                offset.sideFallback = offset.coord;
            }
        if (std::find(negativeSplinePointsFixtures.begin(), negativeSplinePointsFixtures.end(), i) !=
            negativeSplinePointsFixtures.end())
            offset.distance = -0.25;
            offset.number = 1;
            offset.multipleCopies = true;
            offset.keepOriginals = true;
            LC_OffsetBatchPreparation prepared{offset, {entity.get()}, false, {}};
            LC_DocumentModificationBatch batch;
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Polyline) {
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                for (const RS_Entity* generated : batch.entitiesToAdd) {
                    REQUIRE(generated);
                    CHECK(generated->rtti() == RS2::EntityPolyline);
                    const auto geometry = persistenceGeometry(*generated, i);
                    std::unique_ptr<RS_Entity> copy{generated->clone()};
                    REQUIRE(copy);
                    copy->setLayer(persistenceLayer);
                    persistedGeometry.push_back(geometry);
                    persistenceGraphic.addEntity(copy.release());
                }
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                continue;
            }
            REQUIRE_FALSE(prepared.advance(batch));
            const qint64 requestId = nextRequestId++;
            const auto workerRequest = prepared.request(token(requestId));
            REQUIRE(workerRequest);
            REQUIRE(std::holds_alternative<Req::Produce>(workerRequest->operation));
            const auto& produce = std::get<Req::Produce>(workerRequest->operation);
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Ellipse) {
                CHECK(produce.source.index() == 0);
            }
            else if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Spline) {
                CHECK(produce.source.index() == 1);
            }
            else {
                REQUIRE(produce.source.index() == 2);
                const auto* typed = std::get_if<LC_OffsetSourceGeometry>(&produce.source);
                REQUIRE(typed);
                CHECK(typed->kind() == sources[i].kind());
            }
            CHECK(Req::admitted(*workerRequest));
            const auto sourceBefore = Req::Values::encodeSourceGeometry(sources[i]);
            REQUIRE(sourceBefore);
            Receipts producedReceipts;
            REQUIRE(owned.get().submit(*workerRequest, Client::Mode::Commit, producedReceipts.into(0)));
            rt.until([&] { return producedReceipts.calls[0] != 0; });
            const auto& produced = completed(producedReceipts.at(0), requestId, 5);
            const auto& producedReply = produced.reply();
            const auto* producedValue = std::get_if<Reply::Produced>(&producedReply.result);
            REQUIRE(producedValue);
            CAPTURE(i, producedValue->outputStatus, producedValue->source.status, producedValue->source.copiesMade,
                    producedValue->source.engineStatus, producedValue->source.detail, producedValue->outputs.size());
            INFO("worker diagnostics: " << producedReceipts.at(0).diagnostics.toStdString());
            const auto expectedSingular = std::find(expectedSingularThinCuspFixtures.begin(), expectedSingularThinCuspFixtures.end(), i);
            if (expectedSingular != expectedSingularThinCuspFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::SingularOffset);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(expectedLimitExceededProduceFixtures.begin(), expectedLimitExceededProduceFixtures.end(), i) !=
                expectedLimitExceededProduceFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::LimitExceeded);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::LimitExceeded);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(expectedAmbiguousTopologyProduceFixtures.begin(), expectedAmbiguousTopologyProduceFixtures.end(), i) !=
                expectedAmbiguousTopologyProduceFixtures.end()) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->source.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (std::find(platformDependentAmbiguousTopologyProduceFixtures.begin(),
                          platformDependentAmbiguousTopologyProduceFixtures.end(), i) !=
                    platformDependentAmbiguousTopologyProduceFixtures.end() &&
                producedValue->source.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology) {
                CHECK(producedValue->outputStatus == Reply::OrdinaryStatus::None);
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(producedValue->outputs.empty());
                REQUIRE(prepared.accept(produced));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Line) {
                REQUIRE(producedValue->outputs.size() == 1);
                CHECK(std::holds_alternative<Req::Segment>(producedValue->outputs.front()));
                if (lineProfile) {
                    const auto& line = std::get<RS_LineData>(sources[i].value);
                    const double scale = scaledLineScales[*lineProfile];
                    const RS_Vector tangent = (line.endpoint - line.startpoint).normalized();
                    const RS_Vector leftNormal{-tangent.y, tangent.x};
                    const double side = oppositeLine == oppositeLineFixtures.end() ? 1.0 : -1.0;
                    const RS_Vector displacement = leftNormal * (side * scaledLineDistances[*lineProfile]);
                    const auto* segment = std::get_if<Req::Segment>(&producedValue->outputs.front());
                    REQUIRE(segment);
                    const auto exactOffsetPoint = [scale](const RS_Vector& actual, const RS_Vector& expected) {
                        const double coordinateScale = std::max({1.0, std::abs(expected.x), std::abs(expected.y)});
                        const double tolerance = std::max(1e-12 * scale,
                            64.0 * std::numeric_limits<double>::epsilon() * coordinateScale);
                        CHECK(std::hypot(actual.x - expected.x, actual.y - expected.y) <= tolerance);
                    };
                    exactOffsetPoint(segment->start, line.startpoint + displacement);
                    exactOffsetPoint(segment->end, line.endpoint + displacement);
                }
            }
            else if (sources[i].kind() == LC_OffsetSourceGeometry::Kind::Arc ||
                     sources[i].kind() == LC_OffsetSourceGeometry::Kind::Circle ||
                     sources[i].kind() == LC_OffsetSourceGeometry::Kind::Polyline) {
                REQUIRE(producedValue->outputs.size() == 1);
                const auto* output = std::get_if<LC_OffsetSourceGeometry>(&producedValue->outputs.front());
                REQUIRE(output);
                CHECK(output->kind() == sources[i].kind());
            }
            REQUIRE(prepared.accept(produced));
            REQUIRE(prepared.advance(batch));
            REQUIRE(prepared.outcome().sources.size() == 1);
            const auto* diagnosticEllipse = std::get_if<RS_EllipseData>(&sources[i].value);
            CAPTURE(i, static_cast<int>(sources[i].kind()), diagnosticEllipse != nullptr,
                    diagnosticEllipse ? diagnosticEllipse->center.x : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->center.y : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->majorP.x : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->majorP.y : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->ratio : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->angle1 : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->angle2 : 0.0,
                    diagnosticEllipse ? diagnosticEllipse->reversed : false,
                    offset.distance, offset.coord.x, offset.coord.y,
                    offset.sideFallback.x, offset.sideFallback.y);
            if (expectedVanished != expectedVanishingThinCuspFixtures.end()) {
                CHECK(producedValue->source.status == LC_OffsetSourceStatus::Vanished);
                CHECK(producedValue->source.copiesMade == 0);
                CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::Vanished);
                CHECK_FALSE(prepared.outcome().sources.front().complete());
                CHECK(batch.entitiesToAdd.empty());
                CHECK(batch.entitiesToDelete.empty());
                continue;
            }
            CHECK(prepared.outcome().sources.front().source == entity.get());
            CHECK(prepared.outcome().sources.front().complete());
            if (reversedBoundsHyperbolaFixture || translatedThinHyperbolaFixture) {
                REQUIRE(prepared.outcome().sources.front().resolvedSide);
                const std::size_t sideSlot = i == reversedBoundsHyperbolaNearFixture || i == reversedBoundsHyperbolaNearOppositeFixture ||
                        i == translatedThinHyperbolaNearFixture || i == translatedThinHyperbolaNearOppositeFixture
                    ? 0
                    : 1;
                auto& resolvedSides =
                    translatedThinHyperbolaFixture ? translatedThinHyperbolaResolvedSides : reversedBoundsHyperbolaResolvedSides;
                auto& firstSide = resolvedSides[sideSlot];
                if (reversedBoundsHyperbolaOpposite || translatedThinHyperbolaOpposite) {
                    REQUIRE(firstSide);
                    CHECK(*prepared.outcome().sources.front().resolvedSide != *firstSide);
                }
                else {
                    firstSide = prepared.outcome().sources.front().resolvedSide;
                }
            }
            CHECK(Req::Values::encodeSourceGeometry(sources[i]) == sourceBefore);
            REQUIRE_FALSE(batch.entitiesToAdd.empty());
            RS2::EntityType expectedOutputType = RS2::EntitySpline;
            switch (sources[i].kind()) {
                case LC_OffsetSourceGeometry::Kind::Line:
                    expectedOutputType = RS2::EntityLine;
                    break;
                case LC_OffsetSourceGeometry::Kind::Arc:
                    expectedOutputType = RS2::EntityArc;
                    break;
                case LC_OffsetSourceGeometry::Kind::Circle:
                    expectedOutputType = RS2::EntityCircle;
                    break;
                case LC_OffsetSourceGeometry::Kind::Polyline:
                    expectedOutputType = RS2::EntityPolyline;
                    break;
                default:
                    break;
            }
            for (const RS_Entity* generated : batch.entitiesToAdd) {
                REQUIRE(generated);
                CAPTURE(i, sources[i].kind(), expectedOutputType, generated->rtti());
                CHECK(generated->rtti() == expectedOutputType);
                const auto geometry = persistenceGeometry(*generated, i);
                std::unique_ptr<RS_Entity> copy{generated->clone()};
                REQUIRE(copy);
                copy->setLayer(persistenceLayer);
                persistedGeometry.push_back(geometry);
                persistenceGraphic.addEntity(copy.release());
            }
            prepared.release();
            qDeleteAll(batch.entitiesToAdd);
        }

    REQUIRE_FALSE(persistedGeometry.empty());
    CHECK(reversedBoundsHyperbolaResolvedSides[0]);
    CHECK(reversedBoundsHyperbolaResolvedSides[1]);
    CHECK(translatedThinHyperbolaResolvedSides[0]);
    CHECK(translatedThinHyperbolaResolvedSides[1]);
    struct PersistenceLane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<PersistenceLane, 5> persistenceLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    for (const auto& lane : persistenceLanes) {
        CAPTURE(lane.extension);
        const auto path = persistenceDirectory.file(lane.extension);
        REQUIRE(lc::test::exportDrawing(persistenceGraphic, path, lane.format));
#ifdef DWGSUPPORT
        if (!libreDwgReader.isEmpty() &&
            (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
            QProcess reader;
            reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
            REQUIRE(reader.waitForStarted());
            REQUIRE(reader.waitForFinished(30000));
            INFO(reader.readAllStandardError().toStdString());
            REQUIRE(reader.exitStatus() == QProcess::NormalExit);
            REQUIRE(reader.exitCode() == 0);
            const QByteArray output = reader.readAllStandardOutput();
            REQUIRE_FALSE(output.isEmpty());
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
            REQUIRE(parseError.error == QJsonParseError::NoError);
            REQUIRE(document.isObject());
            const QJsonArray objects = document.object().value("OBJECTS").toArray();
            const auto ulp = [](const double value) {
                return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
            };
            for (const std::size_t fixture : allScaledLineFixtures) {
                const auto profile = scaledLineProfile(fixture);
                REQUIRE(profile);
                const PersistedGeometry* expected = nullptr;
                for (const PersistedGeometry& candidate : persistedGeometry) {
                    if (candidate.sourceFixture != fixture)
                        continue;
                    REQUIRE(candidate.type == RS2::EntityLine);
                    REQUIRE(expected == nullptr);
                    expected = &candidate;
                }
                REQUIRE(expected);
                const double scale = scaledLineScales[*profile];
                const auto matchesPoint = [&](const QJsonArray& actual, const RS_Vector& point) {
                    if (actual.size() != 3)
                        return false;
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(point.x), 64.0 * ulp(point.y), 64.0 * ulp(point.z)});
                    return std::abs(actual[0].toDouble() - point.x) <= tolerance && std::abs(actual[1].toDouble() - point.y) <= tolerance &&
                        std::abs(actual[2].toDouble() - point.z) <= tolerance;
                };
                QJsonObject externalLine;
                std::size_t matchingLines = 0;
                for (const QJsonValue& value : objects) {
                    const QJsonObject candidate = value.toObject();
                    if (candidate.value("entity").toString() != "LINE")
                        continue;
                    if (!matchesPoint(candidate.value("start").toArray(), expected->start) ||
                        !matchesPoint(candidate.value("end").toArray(), expected->end))
                        continue;
                    externalLine = candidate;
                    ++matchingLines;
                }
                CAPTURE(fixture, lane.extension, scale);
                REQUIRE(matchingLines == 1);
                const QJsonArray start = externalLine.value("start").toArray();
                const QJsonArray end = externalLine.value("end").toArray();
                const std::array<QJsonArray, 2> actualPoints{start, end};
                const std::array<RS_Vector, 2> expectedPoints{expected->start, expected->end};
                for (std::size_t pointIndex = 0; pointIndex < actualPoints.size(); ++pointIndex) {
                    const auto& expectedPoint = expectedPoints[pointIndex];
                    const std::array<double, 3> coordinates{expectedPoint.x, expectedPoint.y, expectedPoint.z};
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(expectedPoint.x),
                        64.0 * ulp(expectedPoint.y), 64.0 * ulp(expectedPoint.z)});
                    for (std::size_t coordinate = 0; coordinate < coordinates.size(); ++coordinate) {
                        CHECK(std::abs(actualPoints[pointIndex][static_cast<qsizetype>(coordinate)].toDouble() -
                                       coordinates[coordinate]) <= tolerance);
                    }
                }
            }
            std::vector<std::size_t> circleFixtures(initialCircleFixtures.begin(), initialCircleFixtures.end());
            for (const auto& fixture : scaledCircleFixtures) {
                circleFixtures.push_back(fixture.fixture);
            }
            for (const std::size_t fixture : circleFixtures) {
                const PersistedGeometry* expected = nullptr;
                for (const PersistedGeometry& candidate : persistedGeometry) {
                    if (candidate.sourceFixture != fixture) continue;
                    REQUIRE(candidate.type == RS2::EntityCircle);
                    REQUIRE(expected == nullptr);
                    expected = &candidate;
                }
                REQUIRE(expected);
                const RS_Vector center{0.5 * (expected->minimum.x + expected->maximum.x),
                                       0.5 * (expected->minimum.y + expected->maximum.y)};
                const double radius = expected->length / (2.0 * M_PI);
                const double centerTolerance = std::max({1e-12 * radius, 64.0 * ulp(center.x),
                                                         64.0 * ulp(center.y)});
                const double radiusTolerance = std::max(1e-12 * radius, 64.0 * ulp(radius));
                QJsonObject externalCircle;
                std::size_t matchingCircles = 0;
                for (const QJsonValue& value : objects) {
                    const QJsonObject candidate = value.toObject();
                    if (candidate.value("entity").toString() != "CIRCLE") continue;
                    const QJsonArray actualCenter = candidate.value("center").toArray();
                    if (actualCenter.size() != 3 ||
                        std::abs(actualCenter[0].toDouble() - center.x) > centerTolerance ||
                        std::abs(actualCenter[1].toDouble() - center.y) > centerTolerance ||
                        std::abs(candidate.value("radius").toDouble() - radius) > radiusTolerance)
                        continue;
                    externalCircle = candidate;
                    ++matchingCircles;
                }
                CAPTURE(fixture, lane.extension, center.x, center.y, radius,
                        centerTolerance, radiusTolerance);
                REQUIRE(matchingCircles == 1);
                const QJsonArray actualCenter = externalCircle.value("center").toArray();
                CHECK(std::abs(actualCenter[0].toDouble() - center.x) <= centerTolerance);
                CHECK(std::abs(actualCenter[1].toDouble() - center.y) <= centerTolerance);
                CHECK(std::abs(externalCircle.value("radius").toDouble() - radius) <= radiusTolerance);
            }
        }
#endif
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
        std::vector<PersistedGeometry> reopenedGeometry;
        for (const RS_Entity* entity : reopened) {
            if (entity->isDeleted()) continue;
            CAPTURE(entity->rtti());
            reopenedGeometry.push_back(persistenceGeometry(*entity, 0));
        }
        REQUIRE(reopenedGeometry.size() == persistedGeometry.size());
        for (std::size_t i = 0; i < persistedGeometry.size(); ++i) {
            CAPTURE(i, persistedGeometry[i].sourceFixture, persistedGeometry[i].type, reopenedGeometry[i].type);
            CHECK(reopenedGeometry[i].type == persistedGeometry[i].type);
            // Bulge-derived coordinates can accumulate a small extra rounding delta on text DXF round-trips.
            const double coordinateTolerance = persistedGeometry[i].type == RS2::EntityPolyline ? 1.1e-8 : 1e-8;
            const bool canonicalArcOrder = persistedGeometry[i].reversedArc &&
                persistedGeometry[i].type == RS2::EntityArc;
            const auto checkVector = [coordinateTolerance](const RS_Vector& actual, const RS_Vector& expected,
                                                            const char* field) {
                INFO("geometry field=" << field);
                const double scale = std::max({1.0, std::abs(expected.x), std::abs(expected.y)});
                CHECK(std::abs(actual.x - expected.x) <= coordinateTolerance * scale);
                CHECK(std::abs(actual.y - expected.y) <= coordinateTolerance * scale);
            };
            // DXF/DWG ARC has canonical CCW endpoint order; reversed LibreCAD arcs
            // round-trip with the same locus but swapped start/end references.
            checkVector(reopenedGeometry[i].start,
                        canonicalArcOrder ? persistedGeometry[i].end : persistedGeometry[i].start, "start");
            checkVector(reopenedGeometry[i].end,
                        canonicalArcOrder ? persistedGeometry[i].start : persistedGeometry[i].end, "end");
            if (persistedGeometry[i].type != RS2::EntitySpline) {
                checkVector(reopenedGeometry[i].minimum, persistedGeometry[i].minimum, "minimum");
                checkVector(reopenedGeometry[i].maximum, persistedGeometry[i].maximum, "maximum");
            }
            REQUIRE(reopenedGeometry[i].references.size() == persistedGeometry[i].references.size());
            for (std::size_t point = 0; point < persistedGeometry[i].references.size(); ++point) {
                std::size_t expectedPoint = point;
                if (canonicalArcOrder && point == 0) expectedPoint = persistedGeometry[i].references.size() - 1;
                else if (canonicalArcOrder && point + 1 == persistedGeometry[i].references.size()) expectedPoint = 0;
                checkVector(reopenedGeometry[i].references[point], persistedGeometry[i].references[expectedPoint], "reference");
            }
            const double lengthScale = std::max(1.0, std::abs(persistedGeometry[i].length));
            CHECK(std::abs(reopenedGeometry[i].length - persistedGeometry[i].length) <= 1e-8 * lengthScale);
            REQUIRE(reopenedGeometry[i].splineData.has_value() == persistedGeometry[i].splineData.has_value());
            if (persistedGeometry[i].splineData) {
                const auto& expected = *persistedGeometry[i].splineData;
                const auto& actual = *reopenedGeometry[i].splineData;
                CAPTURE(expected.degree, expected.type, expected.controlPoints.size(), expected.knotslist.size(),
                        expected.weights.size(), actual.degree, actual.type, actual.controlPoints.size(),
                        actual.knotslist.size(), actual.weights.size());
                CHECK(actual.degree == expected.degree);
                CHECK(actual.type == expected.type);
                CHECK(actual.fitTolerance == expected.fitTolerance);
                CHECK(actual.fitTangentsConstrained == expected.fitTangentsConstrained);
                checkVector(actual.fitStartTangent, expected.fitStartTangent, "fit start tangent");
                checkVector(actual.fitEndTangent, expected.fitEndTangent, "fit end tangent");
                REQUIRE(actual.controlPoints.size() == expected.controlPoints.size());
                REQUIRE(actual.knotslist.size() == expected.knotslist.size());
                REQUIRE(actual.weights.size() == expected.weights.size());
                REQUIRE(actual.fitPoints.size() == expected.fitPoints.size());
                for (std::size_t point = 0; point < expected.controlPoints.size(); ++point)
                    checkVector(actual.controlPoints[point], expected.controlPoints[point], "spline control");
                for (std::size_t point = 0; point < expected.fitPoints.size(); ++point)
                    checkVector(actual.fitPoints[point], expected.fitPoints[point], "spline fit point");
                for (std::size_t knot = 0; knot < expected.knotslist.size(); ++knot)
                    CHECK(std::abs(actual.knotslist[knot] - expected.knotslist[knot]) <=
                          1e-8 * std::max(1.0, std::abs(expected.knotslist[knot])));
                for (std::size_t weight = 0; weight < expected.weights.size(); ++weight)
                    CHECK(std::abs(actual.weights[weight] - expected.weights[weight]) <=
                          1e-8 * std::max(1.0, std::abs(expected.weights[weight])));
                const auto thinEllipse = std::find_if(thinEllipseFixtures.begin(), thinEllipseFixtures.end(), [&](const auto& fixture) {
                    return fixture.first == persistedGeometry[i].sourceFixture;
                });
                const auto thinEllipseCusp =
                    std::find_if(thinEllipseCuspFixtures.begin(), thinEllipseCuspFixtures.end(),
                                 [&](const auto& fixture) { return fixture.first == persistedGeometry[i].sourceFixture; });
                const auto thinEllipseArc =
                    std::find_if(thinEllipseArcFixtures.begin(), thinEllipseArcFixtures.end(),
                                 [&](const auto& fixture) { return fixture.first == persistedGeometry[i].sourceFixture; });
                if (thinEllipse != thinEllipseFixtures.end() || thinEllipseCusp != thinEllipseCuspFixtures.end() ||
                    thinEllipseArc != thinEllipseArcFixtures.end()) {
                    double distance = 0.0;
                    if (thinEllipseCusp != thinEllipseCuspFixtures.end()) {
                        distance = thinEllipseCusp->second;
                    }
                    else if (thinEllipse != thinEllipseFixtures.end()) {
                        distance = thinEllipse->second;
                    }
                    else {
                        REQUIRE(thinEllipseArc != thinEllipseArcFixtures.end());
                        distance = thinEllipseArc->second;
                    }
                    const double major = 1000.0 * std::abs(distance);
                    const auto ulp = [](const double value) {
                        return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                    };
                    const auto checkLocalPoint = [&](const RS_Vector& actualPoint, const RS_Vector& expectedPoint) {
                        const double tolerance = std::max({1e-9 * major, 64.0 * ulp(expectedPoint.x), 64.0 * ulp(expectedPoint.y)});
                        CHECK(std::abs(actualPoint.x - expectedPoint.x) <= tolerance);
                        CHECK(std::abs(actualPoint.y - expectedPoint.y) <= tolerance);
                    };
                    for (std::size_t point = 0; point < expected.controlPoints.size(); ++point)
                        checkLocalPoint(actual.controlPoints[point], expected.controlPoints[point]);
                    for (std::size_t point = 0; point < expected.fitPoints.size(); ++point)
                        checkLocalPoint(actual.fitPoints[point], expected.fitPoints[point]);
                }
            }
            const auto lineProfile = scaledLineProfile(persistedGeometry[i].sourceFixture);
            if (lineProfile) {
                REQUIRE(persistedGeometry[i].type == RS2::EntityLine);
                const double scale = scaledLineScales[*lineProfile];
                const auto ulp = [](const double value) {
                    return std::nextafter(std::abs(value), std::numeric_limits<double>::infinity()) - std::abs(value);
                };
                const auto checkScaledLineVector = [&](const RS_Vector& actual, const RS_Vector& expected) {
                    const double tolerance = std::max({1e-12 * scale, 64.0 * ulp(expected.x), 64.0 * ulp(expected.y)});
                    CHECK(std::abs(actual.x - expected.x) <= tolerance);
                    CHECK(std::abs(actual.y - expected.y) <= tolerance);
                };
                checkScaledLineVector(reopenedGeometry[i].start, persistedGeometry[i].start);
                checkScaledLineVector(reopenedGeometry[i].end, persistedGeometry[i].end);
            }
        }
    }

    const qint64 linearRequestId = nextRequestId;
    Receipts linearReceipts;
    REQUIRE(owned.get().submit({token(linearRequestId), Req::GenerateSource{linearDefinition, {}}}, Client::Mode::Commit,
                               linearReceipts.into(0)));
    rt.until([&] { return linearReceipts.calls[0] != 0; });
    auto& linearCompletion = completed(linearReceipts.at(0), linearRequestId, 7);
    auto linearEditable = linearCompletion.nativeSource(attributes);
    REQUIRE(linearEditable);
    REQUIRE(linearEditable->hasGeneralizedSourceDefinition());
    auto linearToleranceSource = linearDefinition.source.makeEntity();
    REQUIRE(linearToleranceSource);
    const auto linearOptions = LC_OffsetWorkerTolerance::directOptions(
        linearDefinition, *linearToleranceSource);
    REQUIRE(linearOptions);
    CHECK(linearEditable->checkedWorldTolerance() ==
          linearOptions->tolerance.requestedGeometry);
    const auto linearCacheStamp = RS_Spline::geometryFingerprint(linearEditable->getData());
    linearEditable->move({2, 3});
    REQUIRE(linearEditable->hasGeneralizedSourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(linearEditable->getData()) != linearCacheStamp);
    auto movedLinearSource = linearDefinition.source.makeEntity();
    REQUIRE(movedLinearSource);
    movedLinearSource->move({2, 3});
    const auto expectedLinearSource = LC_OffsetSourceGeometry::capture(*movedLinearSource);
    REQUIRE(expectedLinearSource);
    CHECK(Req::Values::encodeSourceGeometry(linearEditable->sourceDefinition()->source) ==
        Req::Values::encodeSourceGeometry(*expectedLinearSource));
    CHECK(owned.get().healthyAndIdle());
    }

TEST_CASE("Worker preserves signed line offsets across scale and translation", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const std::array<std::pair<RS_Vector, RS_Vector>, 3> profiles{{
        {{0, 0}, {10, 0}},
        {{0, 0}, {6, 8}},
        {{6, 8}, {0, 0}},
    }};
    qint64 requestId = 1;
    for (const double scale : {1e-8, 1.0, 1e8}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (const auto& [rawStart, rawEnd] : profiles) {
                const RS_Vector start = rawStart * scale + translation;
                const RS_Vector end = rawEnd * scale + translation;
                const RS_Vector direction = (end - start).normalized();
                const RS_Vector leftNormal{-direction.y, direction.x};
                const LC_OffsetSourceGeometry source{RS_LineData{start, end}};
                for (const double sign : {1.0, -1.0}) {
                    const double signedDistance = sign * 0.02 * scale;
                    CAPTURE(scale, translationRatio, rawStart, rawEnd, signedDistance);
                    const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
                    Receipts receipts;
                    REQUIRE(owned.get().submit(
                        {token(requestId), Req::GenerateSource{definition, {}}},
                        Client::Mode::Commit, receipts.into(0)));
                    rt.until([&] { return receipts.calls[0] != 0; });
                    const auto& completion = completed(receipts.at(0), requestId, 7);
                    const auto& result = std::get<Reply::Native>(completion.reply().result);
                    REQUIRE(result.engineStatus);
                    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
                    REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                    REQUIRE(result.ordinary.size() == 1);
                    const auto* segment = std::get_if<Req::Segment>(&result.ordinary.front());
                    REQUIRE(segment);
                    const RS_Vector expectedStart = start + leftNormal * signedDistance;
                    const RS_Vector expectedEnd = end + leftNormal * signedDistance;
                    const auto withinRounding = [scale](const RS_Vector& actual, const RS_Vector& expected) {
                        const double tolerance = std::max({1e-12 * scale,
                            64.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(expected.x)),
                            64.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(expected.y))});
                        return std::hypot(actual.x - expected.x, actual.y - expected.y) <= tolerance;
                    };
                    CHECK(withinRounding(segment->start, expectedStart));
                    CHECK(withinRounding(segment->end, expectedEnd));
                    const auto editable = completion.nativeSource(attributes);
                    REQUIRE(editable);
                    REQUIRE(editable->sourceDefinition());
                    CHECK(editable->sourceDefinition()->signedDistance == signedDistance);
                    CHECK(owned.get().healthyAndIdle());
                    ++requestId;
                }
            }
        }
    }
}

TEST_CASE("Worker joined op8 validates a typed native source cache before materialization", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};

    Receipts generatedReceipts;
    REQUIRE(owned.get().submit({token(1), Req::GenerateSource{definition, {}}},
        Client::Mode::Commit, generatedReceipts.into(0)));
    rt.until([&] { return generatedReceipts.calls[0] != 0; });
    const auto& generated = completed(generatedReceipts.at(0), 1, 7);
    const auto& generatedResult = std::get<Reply::Native>(generated.reply().result);
    REQUIRE(generatedResult.ordinary.size() == 1);
    RS_SplineData cache;
    if (const auto* spline = std::get_if<RS_SplineData>(&generatedResult.ordinary.front())) cache = *spline;
    else {
        const auto& line = std::get<Req::Segment>(generatedResult.ordinary.front());
        cache.degree = 1; cache.controlPoints = {line.start, line.end};
        cache.knotslist = {0, 0, 1, 1}; cache.weights = {1, 1};
    }

    Receipts validatedReceipts;
    const Req::ValidateSourceCache validation{cache, definition, {}};
    REQUIRE(owned.get().submit({token(2), validation}, Client::Mode::Commit, validatedReceipts.into(0)));
    rt.until([&] { return validatedReceipts.calls[0] != 0; });
    const auto& validated = completed(validatedReceipts.at(0), 2, 8);
    auto native = validated.nativeValidatedSource(attributes);
    REQUIRE(native);
    CHECK(native->hasGeneralizedSourceDefinition());
    REQUIRE(native->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
        Req::Values::encodeSourceDefinition(definition));

    auto altered = validation;
    altered.cache.controlPoints.back().y += 1;
    Receipts rejectedReceipts;
    REQUIRE(owned.get().submit({token(3), altered}, Client::Mode::Commit, rejectedReceipts.into(0)));
    rt.until([&] { return rejectedReceipts.calls[0] != 0; });
    const auto& rejected = completed(rejectedReceipts.at(0), 3, 8);
    CHECK_FALSE(rejected.nativeValidatedSource(attributes));
    CHECK(std::get<Reply::Native>(rejected.reply().result).refusal ==
        LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Repeated fit-point sources generate and admit typed worker caches",
          "[lc-offsetcurve][worker-client][fit-points][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    std::array<LC_SplinePointsData, 8> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}};
    for (std::size_t i = 0; i < 2; ++i) {
        profiles[i + 2] = profiles[i];
        const double angle = 37.0 * std::acos(-1.0) / 180.0;
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        for (RS_Vector& point : profiles[i + 2].splinePoints) {
            point = {1e6 + point.x * cosine - point.y * sine,
                     -2e6 + point.x * sine + point.y * cosine};
        }
    }
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, 0}};
    profiles[5] = LC_SplinePointsData{false, false};
    profiles[5].splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].splinePoints = {{0, 0}, {10, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].splinePoints = {{0, 0}, {10, 0}, {10.001, 0}, {13, 8}, {4, 13}, {-3, 8}};
    for (auto& profile : profiles) profile.fitTolerance = 1e-8;
    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_OffsetSourceGeometry source{profiles[profileIndex]};
        const std::array<double, 4> signedDistances = profileIndex == 5
            ? std::array<double, 4>{0.02, -0.02, 0.05, -0.05}
            : std::array<double, 4>{0.2, -0.2, 0.5, -0.5};
        for (const double signedDistance : signedDistances) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());

            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
            auto native = generated.nativeSource(attributes);
            REQUIRE(native);
            REQUIRE(native->hasGeneralizedSourceDefinition());
            REQUIRE_FALSE(native->hasEditableDefinition());
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(native->getData(), cache);

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->hasGeneralizedSourceDefinition());
            REQUIRE(admitted->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(admitted->getData(), cache);

            auto altered = validation;
            altered.cache.controlPoints.back().y += 1.0;
            Receipts rejectedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 2), altered}, Client::Mode::Commit,
                rejectedReceipts.into(0)));
            rt.until([&] { return rejectedReceipts.calls[0] != 0; });
            const auto& rejected = completed(rejectedReceipts.at(0), requestId + 2, 8);
            CHECK_FALSE(rejected.nativeValidatedSource(attributes));
            CHECK(std::get<Reply::Native>(rejected.reply().result).refusal ==
                  LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK(owned.get().healthyAndIdle());
            requestId += 3;
        }
    }
}

TEST_CASE("Fit-point conditioning survives worker generation and cache admission under similarities",
          "[lc-offsetcurve][worker-client][fit-points][conditioning][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const std::array<double, 3> scales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> origins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    qint64 requestId = 1;

    for (const bool closed : {false, true}) {
        for (std::size_t transformIndex = 0; transformIndex < scales.size(); ++transformIndex) {
            const double scale = scales[transformIndex];
            const double gap = closed ? 5.1e-4 : 5.1e-5;
            const bool reflected = transformIndex == 2;
            LC_SplinePointsData data{closed, false};
            data.fitTolerance = 1e-8 * scale;
            if (closed)
                data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
            else
                data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
            const RS_Vector origin = origins[transformIndex] * scale;
            for (RS_Vector& point : data.splinePoints) {
                point.x = origin.x + scale * point.x;
                point.y = origin.y + scale * (reflected ? -point.y : point.y);
            }

            CAPTURE(closed, scale, origin.x, origin.y, reflected);
            const LC_OffsetSourceGeometry source{data};
            REQUIRE(source.isWellFormed());
            const double distance = (closed ? 0.2 : 0.02) * scale;
            for (const double signedDistance : {distance, -distance}) {
                CAPTURE(signedDistance);
                const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4 * scale, false};
                Receipts generatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
                    generatedReceipts.into(0)));
                rt.until([&] { return generatedReceipts.calls[0] != 0; });
                const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
                const auto& result = std::get<Reply::Native>(generated.reply().result);
                REQUIRE(result.engineStatus);
                CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                REQUIRE_FALSE(result.ordinary.empty());

                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
                const Req::ValidateSourceCache validation{cache, definition, {}};
                Receipts validatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId + 1), validation}, Client::Mode::Commit,
                    validatedReceipts.into(0)));
                rt.until([&] { return validatedReceipts.calls[0] != 0; });
                const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
                auto admitted = validated.nativeValidatedSource(attributes);
                REQUIRE(admitted);
                REQUIRE(admitted->sourceDefinition());
                CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                      Req::Values::encodeSourceDefinition(definition));
                exactCache(admitted->getData(), cache);
                CHECK(owned.get().healthyAndIdle());
                requestId += 2;
            }
        }
    }
}

TEST_CASE("Worker cache admission preserves near-coincident chord placement variants",
          "[lc-offsetcurve][worker-client][fit-points][conditioning][placement][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const double openGap = 2e-4;
    const double closedGap = 2e-3;
    std::array<LC_SplinePointsData, 8> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {openGap, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1 + openGap, 1 + openGap}, {2, 0}, {3, 1}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + openGap, 1}};
    profiles[3] = profiles[1];
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].splinePoints = {{0, 0}, {closedGap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[5] = LC_SplinePointsData{true, false};
    profiles[5].splinePoints = {{0, 0}, {10, 0}, {10 + closedGap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + closedGap, 8}, {4, 13}, {-3, 8}};
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, closedGap}};
    for (auto& profile : profiles) profile.fitTolerance = 1e-8;
    std::reverse(profiles[3].splinePoints.begin(), profiles[3].splinePoints.end());

    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_OffsetSourceGeometry source{profiles[profileIndex]};
        REQUIRE(source.isWellFormed());
        const double distance = 10.0 * (profileIndex < 4 ? openGap : closedGap);
        for (const double signedDistance : {distance, -distance}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit,
                generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            const auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*admitted->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(admitted->getData(), cache);
            requestId += 2;
        }
    }
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Endpoint repeated fit-point sources normalize and admit worker caches",
          "[lc-offsetcurve][worker-client][fit-points][cache-admission]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    std::array<LC_SplinePointsData, 3> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    qint64 requestId = 1;
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        for (const double signedDistance : {-.5, -.2, .2, .5}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{profiles[profileIndex]}, signedDistance, 1e-4, false};
            Receipts receipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& completion = completed(receipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(completion.reply().result);
            CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
            CHECK_FALSE(result.changed);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            REQUIRE_FALSE(result.ordinary.empty());
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));

            const Req::ValidateSourceCache validation{cache, definition, {}};
            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), validation}, Client::Mode::Commit,
                validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto native = validated.nativeValidatedSource(attributes);
            REQUIRE(native);
            REQUIRE(native->sourceDefinition());
            CHECK(Req::Values::encodeSourceDefinition(*native->sourceDefinition()) ==
                  Req::Values::encodeSourceDefinition(definition));
            exactCache(native->getData(), cache);
            requestId += 2;
        }
    }
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Worker-generated repeated fit-point caches round-trip through DXF and DWG",
          "[lc-offsetcurve][worker-client][fit-points][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-repeated-fit-points");
    auto& rt = runtime();
    OwnedClient owned{rt};
    std::vector<LC_SplinePointsData> profiles(13);
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {2, 0}, {3, 1}};
    profiles[3] = LC_SplinePointsData{false, false};
    profiles[3].splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 2}, {4, 0}, {4, 0}, {5, 1}};
    profiles[4] = profiles[3];
    std::reverse(profiles[4].splinePoints.begin(), profiles[4].splinePoints.end());
    profiles[5] = profiles[0];
    profiles[6] = profiles[3];
    profiles[7] = profiles[4];
    profiles[8] = LC_SplinePointsData{false, false};
    profiles[8].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {1, 1}, {3, 2}, {4, 0}};
    profiles[9] = profiles[8];
    std::reverse(profiles[9].splinePoints.begin(), profiles[9].splinePoints.end());
    profiles[10] = profiles[8];
    profiles[11] = profiles[9];
    profiles[12] = LC_SplinePointsData{false, false};
    profiles[12].splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    const double angle = 37.0 * std::acos(-1.0) / 180.0;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    for (RS_Vector& point : profiles[5].splinePoints) {
        point = {1e6 + point.x * cosine - point.y * sine, -2e6 + point.x * sine + point.y * cosine};
    }
    for (RS_Vector& point : profiles[6].splinePoints) {
        point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                 -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
    }
    for (RS_Vector& point : profiles[7].splinePoints) {
        point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                 -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
    }
    for (std::size_t profileIndex : {10U, 11U}) {
        for (RS_Vector& point : profiles[profileIndex].splinePoints) {
            point = {1e6 + 1e-3 * (point.x * cosine - point.y * sine),
                     -2e6 + 1e-3 * (point.x * sine + point.y * cosine)};
        }
    }

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDWG2007, "r2007.dwg"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_SplinePointsData& sourceData = profiles[profileIndex];
        const std::array<double, 4> distances{-.5, -.2, .2, .5};
        const double distanceScale = profileIndex == 6 || profileIndex == 7 ||
                                     profileIndex == 10 || profileIndex == 11
                                         ? 1e-3 : profileIndex == 12 ? 0.1 : 1.0;
        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            const double signedDistance = distances[distanceIndex] * distanceScale;
            CAPTURE(distanceIndex, signedDistance);
            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{sourceData}, signedDistance, 1e-4, false};
            const qint64 requestId = static_cast<qint64>(profileIndex * distances.size() + distanceIndex + 1);
            Receipts receipts;
            REQUIRE(owned.get().submit({token(requestId), Req::GenerateSource{definition, {}}}, Client::Mode::Commit, receipts.into(0)));
            rt.until([&] { return receipts.calls[0] != 0; });
            const auto& generated = completed(receipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            REQUIRE(result.engineStatus);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            RS_SplineData expected;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, expected));

            RS_Graphic graphic;
            graphic.initForNewDocument();
            auto* sourceLayer = new RS_Layer("Fit source");
            auto* offsetLayer = new RS_Layer("Offset");
            graphic.addLayer(sourceLayer);
            graphic.addLayer(offsetLayer);
            auto* sourceEntity = new LC_SplinePoints(&graphic, sourceData);
            graphic.addEntity(sourceEntity);
            sourceEntity->setLayer(sourceLayer);
            auto* offsetEntity = new RS_Spline(&graphic, expected);
            graphic.addEntity(offsetEntity);
            offsetEntity->setLayer(offsetLayer);

            for (const Lane& lane : lanes) {
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2007 || lane.format == RS2::FormatDWG2018)
                    continue;
#endif
                CAPTURE(lane.extension);
                const auto path = directory.file(std::to_string(profileIndex) + "-" + std::to_string(distanceIndex) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() &&
                    (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2007 || lane.format == RS2::FormatDWG2018)) {
                    QProcess reader;
                    reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                    REQUIRE(reader.waitForStarted());
                    REQUIRE(reader.waitForFinished(30000));
                    INFO(reader.readAllStandardError().toStdString());
                    REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                    REQUIRE(reader.exitCode() == 0);
                    const QByteArray output = reader.readAllStandardOutput();
                    REQUIRE_FALSE(output.isEmpty());
                    QJsonParseError parseError;
                    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
                    REQUIRE(parseError.error == QJsonParseError::NoError);
                    REQUIRE(document.isObject());
                    bool foundExpectedSpline = false;
                    for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() != "SPLINE" || object.value("degree").toInt() != expected.degree)
                            continue;
                        const QJsonArray knots = object.value("knots").toArray();
                        const QJsonArray controls = object.value("ctrl_pts").toArray();
                        if (knots.size() != static_cast<qsizetype>(expected.knotslist.size()) ||
                            controls.size() != static_cast<qsizetype>(expected.controlPoints.size()))
                            continue;
                        bool sameGeometry = true;
                        for (qsizetype i = 0; i < knots.size() && sameGeometry; ++i) {
                            sameGeometry = std::abs(knots[i].toDouble() - expected.knotslist[static_cast<std::size_t>(i)]) <= 1e-11;
                        }
                        for (qsizetype i = 0; i < controls.size() && sameGeometry; ++i) {
                            const auto index = static_cast<std::size_t>(i);
                            const QJsonObject point = controls[i].toObject();
                            const RS_Vector& wanted = expected.controlPoints[index];
                            const double weight = expected.weights.empty() ? 1.0 : expected.weights[index];
                            sameGeometry = std::abs(point.value("x").toDouble() - wanted.x) <= 1e-10 &&
                                std::abs(point.value("y").toDouble() - wanted.y) <= 1e-10 &&
                                std::abs(point.value("z").toDouble() - wanted.z) <= 1e-10 &&
                                std::abs(point.value("w").toDouble(1.0) - weight) <= 1e-10;
                        }
                        foundExpectedSpline = foundExpectedSpline || sameGeometry;
                    }
                    CHECK(foundExpectedSpline);
                }
#endif
                RS_Graphic reloaded;
                REQUIRE(lc::test::importDrawing(reloaded, path, lane.format));
                std::vector<RS_Spline*> offsets;
                for (RS_Entity* entity : reloaded) {
                    if (!entity->getLayer() || entity->getLayer()->getName() != "Offset")
                        continue;
                    auto* spline = dynamic_cast<RS_Spline*>(entity);
                    REQUIRE(spline);
                    offsets.push_back(spline);
                }
                REQUIRE(offsets.size() == 1);
                const RS_SplineData& actual = offsets.front()->getData();
                CHECK(actual.degree == expected.degree);
                CHECK(actual.knotslist == expected.knotslist);
                CHECK(actual.weights == expected.weights);
                REQUIRE(actual.controlPoints.size() == expected.controlPoints.size());
                for (std::size_t i = 0; i < expected.controlPoints.size(); ++i)
                    CHECK(actual.controlPoints[i].distanceTo(expected.controlPoints[i]) < 1e-10);
                CHECK(actual.fitPoints.empty());
            }
        }
    }
}

TEST_CASE("Worker typed-source edit replaces cache and definition atomically", "[lc-offsetcurve][worker-client][typed-source-edit]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const LC_OffsetSourceDefinition originalDefinition{
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {4, 0}}}, .5, 1e-4, false};
    Receipts initialReceipts;
    REQUIRE(owned.get().submit({token(1), Req::GenerateSource{originalDefinition, {}}},
        Client::Mode::Commit, initialReceipts.into(0)));
    rt.until([&] { return initialReceipts.calls[0] != 0; });
    const auto& initialCompletion = completed(initialReceipts.at(0), 1, 7);
    auto editable = initialCompletion.nativeSource(attributes);
    REQUIRE(editable);

    auto replacementDefinition = originalDefinition;
    replacementDefinition.signedDistance = .75;
    auto preparation = LC_OffsetWorkerEdit::prepareSourceDefinition(*editable, replacementDefinition, {});
    REQUIRE(preparation.generateSource());
    CHECK_FALSE(preparation.result());
    Receipts editReceipts;
    REQUIRE(owned.get().submit({token(2), *preparation.generateSource()}, Client::Mode::Commit,
        editReceipts.into(0)));
    rt.until([&] { return editReceipts.calls[0] != 0; });
    const auto& editCompletion = completed(editReceipts.at(0), 2, 7);
    const auto oldCache = RS_Spline::geometryFingerprint(editable->getData());
    const auto outcome = editCompletion.apply(*editable);
    REQUIRE(outcome);
    CHECK(outcome.changed);
    REQUIRE(editable->sourceDefinition());
    CHECK(Req::Values::encodeSourceDefinition(*editable->sourceDefinition()) ==
        Req::Values::encodeSourceDefinition(replacementDefinition));
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) != oldCache);
    CHECK(editable->hasGeneralizedSourceDefinition());
    CHECK(owned.get().healthyAndIdle());
}

TEST_CASE("Worker Produce completions materialize ordered native copies without publication authority", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_EntityContainer owner; RS_Layer layer{QStringLiteral("produce local")};
    RS_Ellipse attributes{&owner, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    attributes.setLayer(&layer); attributes.setSourceHandle(91); attributes.setXDictHandle(92);
    attributes.setReactorHandles({93}); attributes.setOwnerLineage(94);
    attributes.setUserDefVar(QStringLiteral("produce-local"), QStringLiteral("retained"));
    const LC_OffsetCurveXData::XData foreign{
        std::make_shared<DRW_Variant>(1001, std::string("PRODUCE_FOREIGN")),
        std::make_shared<DRW_Variant>(1000, std::string("keep exactly"))};
    auto stale = LC_OffsetCurveXData::forExport(foreign,
        LC_OffsetCurveXData::Definition{definition(), 0x10, {{1000, QStringLiteral("stale tail")}}});
    REQUIRE(stale); attributes.setDrwExtData(*stale);
    Req::Produce op; op.source = attributes.getData(); op.minimum = attributes.getMin(); op.maximum = attributes.getMax();
    op.context.topLevel = true; op.coordinate = {3, 2}; op.distance = .25;
    op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    CHECK_FALSE(completion.native(attributes)); CHECK_FALSE(completion.ordinary(attributes));
    auto materialized = completion.produced(attributes); REQUIRE(materialized);
    const auto& receipt = std::get<Reply::Produced>(completion.reply().result);
    const auto& outcome = materialized->outcome;
    REQUIRE(outcome.succeeded()); CHECK(outcome.complete()); CHECK_FALSE(outcome.source);
    CHECK_FALSE(outcome.sourceRemoved); CHECK(outcome.createdEntities.empty());
    CHECK(outcome.copyOutputCounts == std::vector<std::size_t>{1, 1});
    CHECK(outcome.cacheEngineRuns == 2); CHECK(outcome.adoptionAttempts == 2);
    CHECK(outcome.adoptionCheckWork.vertices == receipt.source.adoptionCheckWork.vertices);
    CHECK(outcome.adoptionCheckWork.vertices > 0);
    REQUIRE(materialized->entities.size() == 2);
    std::size_t actualDeep = 0;
    for (std::size_t i = 0; i < materialized->entities.size(); ++i) {
        const auto* curve = dynamic_cast<const LC_OffsetCurve*>(materialized->entities[i].get()); REQUIRE(curve);
        CHECK(curve->getParent() == nullptr); CHECK(curve->getLayer(false) == &layer);
        CHECK(curve->getPen(false) == attributes.getPen(false));
        CHECK(curve->getUserDefVar("produce-local") == "retained");
        CHECK(curve->sourceHandle() == 0); CHECK(curve->xDictHandle() == 0);
        CHECK(curve->reactorHandles().empty()); CHECK(curve->ownerLineage() == 0);
        CHECK(curve->lineage() != attributes.lineage()); CHECK(curve->getId() != attributes.getId());
        CHECK(curve->unknownOwnedFlags() == 0); CHECK(curve->unknownOwnedTail().empty());
        auto stripped = LC_OffsetCurveXData::parseAndStrip(curve->getDrwExtData());
        REQUIRE(stripped.remaining); CHECK(stripped.knownCandidates == 0);
        REQUIRE(stripped.remaining->size() >= 2);
        CHECK((*stripped.remaining)[0] == foreign[0]); CHECK((*stripped.remaining)[1] == foreign[1]);
        CHECK(curve->definition().distance == double(i + 1) * op.distance);
        const auto& value = std::get<Reply::Curve>(receipt.outputs[i]);
        exactCache(curve->getData(), value.cache);
        const auto checked = Geo::checkCache(curve->getData(), curve->definition(), curve->checkedWorldTolerance());
        REQUIRE(checked); // Independent test proof, not parent materialization.
        const auto cost = measureOffsetOutput({curve}, makeDefaultOffsetSourceBudget().maxDeepEntities);
        REQUIRE(cost.status == LC_OffsetTreeStatus::Ok); actualDeep += cost.deepEntities;
    }
    CHECK(outcome.usage.deepEntities == actualDeep);
    CHECK(owner.count() == 0);
    CHECK(attributes.sourceHandle() == 91);
    CHECK(LC_OffsetCurveXData::parseAndStrip(attributes.getDrwExtData())
              .knownCandidates == 1);
    auto again = completion.produced(attributes);
    REQUIRE(again);
    CHECK(again->entities[0]->getId() != materialized->entities[0]->getId());
    CHECK(outcome.cacheEngineRuns == receipt.source.cacheEngineRuns);
}

TEST_CASE("Worker Produce plain and preview copies retain only their original "
          "drawing attributes",
          Tags) {
  auto &rt = runtime();
  OwnedClient owned{rt};
  Receipts receipts;
  RS_Layer layer{QStringLiteral("plain produce")};
  RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
  source.setLayer(&layer);
  source.setUserDefVar("not ordinary", "not copied");
  source.setSourceHandle(67);
  for (int mode = 0; mode < 2; ++mode) {
    Req::Produce op;
    op.source = source.getData();
    op.minimum = source.getMin();
    op.maximum = source.getMax();
    op.context.topLevel = true;
    op.coordinate = {3, 2};
    op.distance = .25;
    op.asOffsetCurve = mode == 1;
    op.preview = mode == 1;
    REQUIRE(owned.get().submit({token(mode + 1), op}, Client::Mode::Commit,
                               receipts.into(std::size_t(mode))));
    rt.until([&] { return receipts.calls[std::size_t(mode)] != 0; });
    const auto &completion =
        completed(receipts.at(std::size_t(mode)), mode + 1, 5);
    auto made = completion.produced(source);
    REQUIRE(made);
    REQUIRE(made->outcome.succeeded());
    CHECK(made->outcome.adoptionAttempts == 0);
    REQUIRE(made->entities.size() == 1);
    const auto &entity = *made->entities[0];
    CHECK_FALSE(dynamic_cast<const LC_OffsetCurve *>(&entity));
    CHECK(entity.getParent() == nullptr);
    CHECK(entity.getLayer(false) == &layer);
    CHECK(entity.getPen(false) == source.getPen(false));
    CHECK(entity.getDrwExtData().empty());
    CHECK(entity.getUserDefVar("not ordinary").isEmpty());
    CHECK(entity.sourceHandle() == 0);
    const auto &value =
        std::get<Reply::Produced>(completion.reply().result).outputs[0];
    if (const auto *spline = std::get_if<RS_SplineData>(&value))
      exactCache(static_cast<const RS_Spline &>(entity).getData(), *spline);
    else {
      const auto &line = std::get<Req::Segment>(value);
      CHECK(exact(entity.getStartpoint(), line.start));
      CHECK(exact(entity.getEndpoint(), line.end));
    }
  }
}

TEST_CASE("Worker Produce typed refusals materialize no prefix and cannot create native entities", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    Req::Produce op; op.source = source.getData(); op.context.topLevel = true;
    op.coordinate = {3, 2}; op.distance = 0; op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 5);
    auto refused = completion.produced(source); REQUIRE(refused);
    CHECK_FALSE(refused->outcome.succeeded()); CHECK(refused->entities.empty());
    CHECK(refused->outcome.copyOutputCounts.empty()); CHECK(refused->outcome.cacheEngineRuns == 0);
    CHECK(refused->outcome.detail == LC_OffsetFailureDetail::InvalidDistance);
    CHECK_FALSE(completion.native(source)); CHECK_FALSE(completion.ordinary(source));
}

TEST_CASE("Worker Produce refuses highly rational periodic spline atomically at the self-noding cap", Tags) {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Spline periodic{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15}, RS_Vector{55, -5}, RS_Vector{70, 20}, RS_Vector{50, 45},
                                   RS_Vector{15, 50}, RS_Vector{-15, 25}})
        periodic.addControlPoint(point);
    periodic.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    periodic.setClosed(true);
    auto sourceData = periodic.getData();
    const std::vector<double> independentWeights{1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6};
    sourceData.weights = independentWeights;
    sourceData.weights.insert(sourceData.weights.end(), independentWeights.begin(), independentWeights.begin() + sourceData.degree);
    RS_Spline source{nullptr, sourceData};
    const auto original = Req::Values::encodeSourceGeometry(LC_OffsetSourceGeometry{source.getData()});
    REQUIRE(original);

    LC_CurveJet jet;
    REQUIRE(source.tryEvaluateJet(2.25, LC_CurveEvaluationSide::Interior, jet));
    const RS_Vector tangent = jet.first / jet.first.magnitude();
    RS_OffsetData offset;
    offset.coord = jet.point + RS_Vector{-tangent.y, tangent.x} * .01;
    offset.distance = .005;
    offset.number = 1;
    offset.multipleCopies = true;
    offset.keepOriginals = true;
    LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
    LC_DocumentModificationBatch batch;
    REQUIRE_FALSE(prepared.advance(batch));
    const auto request = prepared.request(token(1));
    REQUIRE(request);
    REQUIRE(Req::admitted(*request));
    Receipts producedReceipts;
    REQUIRE(owned.get().submit(*request, Client::Mode::Commit, producedReceipts.into(0)));
    rt.until([&] { return producedReceipts.calls[0] != 0; });

    const auto& completion = completed(producedReceipts.at(0), 1, 5);
    const auto& reply = std::get<Reply::Produced>(completion.reply().result);
    CHECK(reply.source.status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(reply.source.engineStatus == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(reply.source.intersectionPairAllowance == LC_CurveOffset::kDefaultMaxIntersectionPairs);
    CHECK(reply.source.sampleUnits > 0);
    CHECK(reply.outputs.empty());
    auto materialized = completion.produced(source);
    REQUIRE(materialized);
    CHECK_FALSE(materialized->outcome.succeeded());
    CHECK(materialized->entities.empty());
    CHECK(materialized->outcome.copyOutputCounts.empty());

    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch));
    REQUIRE(prepared.outcome().sources.size() == 1);
    CHECK(prepared.outcome().sources.front().source == &source);
    CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK_FALSE(prepared.outcome().sources.front().complete());
    CHECK(Req::Values::encodeSourceGeometry(LC_OffsetSourceGeometry{source.getData()}) == original);
    CHECK(batch.entitiesToAdd.empty());
    CHECK(batch.entitiesToDelete.empty());
}

TEST_CASE("Moved worker completions cannot materialize vacated successful receipts", Tags) {
    auto& rt = runtime(); OwnedClient owned{rt}; Receipts receipts;
    RS_Ellipse attributes{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    Req::Produce op; op.source = attributes.getData(); op.minimum = attributes.getMin(); op.maximum = attributes.getMax();
    op.context.topLevel = true; op.coordinate = {3, 2}; op.distance = .25;
    op.copies = 2; op.asOffsetCurve = true;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& original = completed(receipts.at(0), 1, 5);
    CHECK(original.isJoined());
    REQUIRE(original.produced(attributes));
    Completion moved{std::move(*receipts.outcomes[0]->completed)};
    CHECK_FALSE(original.isJoined()); CHECK(moved.isJoined());
    const auto stale = original.produced(attributes);
    CHECK_FALSE(stale.has_value());
    if (stale) { CHECK_FALSE(stale->outcome.succeeded()); CHECK_FALSE(stale->outcome.complete()); }
    auto valid = moved.produced(attributes); REQUIRE(valid); REQUIRE(valid->outcome.complete());
    REQUIRE(valid->entities.size() == 2);

    auto ordinary = generate(2); std::get<Req::Generate>(ordinary.operation).limits.checkLimits.maxVertices = 1;
    REQUIRE(owned.get().submit(ordinary, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    const auto& source = completed(receipts.at(1), 2, 0);
    const auto before = source.ordinary(attributes); REQUIRE(before); REQUIRE_FALSE(before->empty());
    Completion transferred{std::move(*receipts.outcomes[1]->completed)};
    CHECK_FALSE(source.isJoined()); CHECK(transferred.isJoined());
    CHECK_FALSE(source.ordinary(attributes));
    CHECK_FALSE(source.native(attributes)); CHECK_FALSE(source.produced(attributes));
    CHECK_FALSE(transferred.produced(attributes));
    const auto retained = transferred.ordinary(attributes); REQUIRE(retained); CHECK(retained->size() == before->size());
    moved = std::move(transferred);
    CHECK(moved.isJoined()); CHECK_FALSE(transferred.isJoined());
    CHECK_FALSE(transferred.ordinary(attributes)); CHECK_FALSE(transferred.produced(attributes));
    REQUIRE(moved.ordinary(attributes));
}

TEST_CASE("Worker membership receipts acknowledge only their unchanged raw native cache", Tags) {
    auto& rt = runtime(); Receipts receipts; OwnedClient owned(rt);
    REQUIRE(owned.get().submit(validate(1), Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& validation = completed(receipts.at(0), 1, 1);
    RS_Line attributes{nullptr, {0, 0}, {1, 0}};
    auto curve = validation.native(attributes); REQUIRE(curve);
    const auto raw = curve->getData();
    Req::Request request{token(2), Req::CheckThrough{raw, curve->definition(), curve->checkedWorldTolerance(),
        raw.controlPoints.front(), {}}};
    REQUIRE(owned.get().submit(request, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    const auto& membership = completed(receipts.at(1), 2, 4);
    const auto& result = std::get<Reply::Native>(membership.reply().result);
    REQUIRE(result); CHECK_FALSE(result.changed); CHECK_FALSE(result.curve);
    CHECK(result.engineRuns == 0); CHECK_FALSE(result.engineStatus); CHECK_FALSE(result.checkReason);
    CHECK(result.checkWork.vertices == 0); CHECK(result.throughWork.vertices > 0);
    CHECK_FALSE(membership.native(attributes));
    curve->setUserDefVar("membership", "retained");
    const auto applied = membership.apply(*curve);
    REQUIRE(applied); CHECK_FALSE(applied.changed); exactCache(curve->getData(), raw);
    CHECK(curve->getUserDefVar("membership") == "retained");
    CHECK(curve->hasEditableDefinition());
    curve->revertDirection(); REQUIRE(curve->hasEditableDefinition());
    const auto stale = membership.apply(*curve);
    CHECK_FALSE(stale); CHECK(stale.refusal == LC_OffsetCurveRefusal::Inconsistent);
    CHECK_FALSE(stale.changed); CHECK(stale.throughWork.vertices == applied.throughWork.vertices);
}

TEST_CASE("Worker client keeps one active job and replaces its single queued job", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    REQUIRE(client.submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    REQUIRE(client.submit(generate(3), Client::Mode::Preview, receipts.into(2)));
    CHECK(client.busy());
    CHECK(receipts.calls[0] == 0);
    CHECK(receipts.calls[1] == 0);
    CHECK(receipts.calls[2] == 0);
    rt.until([&] { return receipts.calls[0] && receipts.calls[1] && receipts.calls[2]; });
    CHECK_FALSE(client.busy());
    stopped(receipts.at(0), Client::Status::Superseded);
    stopped(receipts.at(1), Client::Status::Superseded);
    const auto& completion = completed(receipts.at(2), 3, 0);
    REQUIRE(std::holds_alternative<Reply::Native>(completion.reply().result));
    CHECK(std::get<Reply::Native>(completion.reply().result).refusal == LC_OffsetCurveRefusal::None);
    rt.settle();
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[1] == 1);
    CHECK(receipts.calls[2] == 1);
}

TEST_CASE("Worker client batch completes every request from one helper process", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    CHECK_FALSE(client.submitBatch({}, Client::Mode::Commit, receipts.into(3)));
    CHECK_FALSE(client.submitBatch({generate(2), generate(2)}, Client::Mode::Commit, receipts.into(3)));
    CHECK_FALSE(client.submitBatch(std::vector<Req::Request>(LC_OffsetWorkerWire::MaximumBatchFrames + 1, generate(1)),
        Client::Mode::Commit, receipts.into(3)));
    REQUIRE(client.submitBatch({generate(1), validate(2), generate(3)}, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& outcome = receipts.at(0);
    INFO("client status=" << int(outcome.status) << " diagnostics=" << outcome.diagnostics.toStdString());
    REQUIRE(outcome.status == Client::Status::Completed);
    CHECK_FALSE(outcome.completed); CHECK(outcome.exactGeometryWorkKnown); CHECK(outcome.reaped);
    REQUIRE(outcome.batch.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        REQUIRE(outcome.batch[i]);
        CHECK(outcome.batch[i]->request().token.requestId == qint64(i + 1));
        CHECK(outcome.batch[i]->reply().token.requestId == qint64(i + 1));
        CHECK(outcome.batch[i]->reply().operation == (i == 1 ? 1u : 0u));
        CHECK(outcome.batch[i]->reply().failure == Reply::Failure::None);
    }
    // A cancelled batch delivers none of its completions; IDs keep increasing.
    REQUIRE(client.submitBatch({generate(4), generate(5)}, Client::Mode::Commit, receipts.into(1)));
    client.cancel();
    rt.until([&] { return receipts.calls[1] != 0; });
    stopped(receipts.at(1), Client::Status::Cancelled);
    CHECK(receipts.at(1).batch.empty());
    REQUIRE(client.submit(generate(6), Client::Mode::Preview, receipts.into(2)));
    rt.until([&] { return receipts.calls[2] != 0; });
    completed(receipts.at(2), 6, 0);
    CHECK(receipts.at(2).batch.empty());
    rt.settle();
    CHECK(receipts.calls[3] == 0);
}

TEST_CASE("Worker client cancels a real child and recovers without resetting request IDs", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    REQUIRE(client.submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
    client.cancel();
    CHECK(receipts.calls[0] == 0);
    rt.until([&] { return receipts.calls[0] != 0; });
    stopped(receipts.at(0), Client::Status::Cancelled);
    CHECK_FALSE(client.busy());
    CHECK_FALSE(client.submit(generate(1), Client::Mode::Preview, receipts.into(3)));
    client.cancel();
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 0);
    rt.settle();
    CHECK(receipts.calls[0] == 1);
    CHECK(receipts.calls[3] == 0);
}

TEST_CASE("Worker client cancellation suppresses an already completed deferred delivery", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    CancelBeforeDelivery filter(client);
    REQUIRE(client.submit(generate(1), Client::Mode::Preview, receipts.into(0)));
    CHECK(receipts.calls[0] == 0);
    rt.until([&] { return receipts.calls[0] != 0; });
    REQUIRE(filter.intercepted);
    // Suppressed delivery discards its work record too: keep the reservation,
    // rather than advertise a precise total that is no longer returned.
    stopped(receipts.at(0), Client::Status::Cancelled);
    CHECK(receipts.at(0).transportWork.payloadBytes > 0);
    client.removeEventFilter(&filter);
    REQUIRE(client.submit(generate(2), Client::Mode::Preview, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 0);
}

TEST_CASE("Worker client lowered deadlines time out real children and then recover", Tags) {
    auto& rt = runtime();
    Receipts receipts;
    OwnedClient owned(rt);
    auto& client = owned.get();
    std::size_t slot = 0;
    for (const auto mode : {Client::Mode::Preview, Client::Mode::Commit}) {
        CAPTURE(mode);
        const auto request = heavyValidate(qint64(slot + 1));
        {
            LowerDeadlines lower(client);
            REQUIRE(client.submit(request, mode, receipts.into(slot)));
            rt.until([&] { return receipts.calls[slot] != 0; });
            stopped(receipts.at(slot), Client::Status::TimedOut);
            CHECK(receipts.at(slot).elapsedMilliseconds >= 1);
        }
        // A 1 ms deadline may expire before geometry starts. This does not qualify
        // termination of a hung geometry kernel or justify raising any work cap.
        CHECK_FALSE(client.busy());
        ++slot;
        REQUIRE(client.submit(generate(qint64(slot + 1)), mode, receipts.into(slot)));
        rt.until([&] { return receipts.calls[slot] != 0; });
        completed(receipts.at(slot), qint64(slot + 1), 0);
        ++slot;
    }
}

TEST_CASE("Worker client owner destruction drops active queued and deferred callbacks", Tags) {
    auto& rt = runtime();
    rt.helperAvailable();
    Receipts receipts;
    {
        auto owner = std::make_unique<QObject>();
        auto* client = new Client(owner.get());
        REQUIRE(client->submit(heavyValidate(1), Client::Mode::Preview, receipts.into(0)));
        REQUIRE(client->submit(generate(2), Client::Mode::Preview, receipts.into(1)));
        owner.reset();
    }
    rt.settle();
    CHECK(receipts.calls[0] == 0);
    CHECK(receipts.calls[1] == 0);
    {
        auto owner = std::make_unique<QObject>();
        auto* client = new Client(owner.get());
        DestroyBeforeDelivery filter(*client, owner);
        REQUIRE(client->submit(generate(1), Client::Mode::Preview, receipts.into(2)));
        rt.until([&] { return filter.intercepted; });
        CHECK_FALSE(owner);
        rt.settle();
        CHECK(receipts.calls[2] == 0);
    }
}

TEST_CASE("Joined cached Produce completions update only current caches and revoke moved-from authority",
          "[lc-offsetcurve][worker-client][preview-portable]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    source.setSourceHandle(91);
    source.setUserDefVar("cached-local", "retained");
    LC_OffsetPreviewCache parent;
    Req::CachedProduce op;
    op.produce.source = source.getData();
    op.produce.minimum = source.getMin();
    op.produce.maximum = source.getMax();
    op.produce.context.topLevel = true;
    op.produce.coordinate = {3, 2};
    op.produce.distance = .25;
    op.produce.copies = 2;
    op.produce.preview = true;
    op.produce.asOffsetCurve = true;
    auto snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    op.cache = *snapshot;
    REQUIRE(owned.get().submit({token(1), op}, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& first = completed(receipts.at(0), 1, 6);
    REQUIRE(first.updatePreviewCache(parent, &source));
    CHECK_FALSE(first.updatePreviewCache(parent, &source)); // Its original revision is stale now.
    snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    REQUIRE(snapshot->entries.size() == 2);
    op.cache = *snapshot;
    op.produce.preview = false;
    op.produce.limits.maxSamples = 1;
    op.produce.limits.maxIntersectionPairs = 1;
    REQUIRE(owned.get().submit({token(2), op}, Client::Mode::Commit, receipts.into(1)));
    rt.until([&] { return receipts.calls[1] != 0; });
    completed(receipts.at(1), 2, 6);
    auto& original = *receipts.outcomes[1]->completed;
    Completion moved{std::move(original)};
    CHECK_FALSE(original.updatePreviewCache(parent, &source));
    CHECK_FALSE(original.produced(source));
    auto prepared = moved.produced(source);
    REQUIRE(prepared);
    REQUIRE(prepared->outcome.complete());
    CHECK(prepared->outcome.cacheEngineRuns == 0);
    CHECK(prepared->outcome.sampleUnits == 0);
    CHECK(prepared->outcome.reusedCacheCopies == 2);
    CHECK(prepared->outcome.reusedCopies.size() == 2);
    CHECK(prepared->outcome.adoptionAttempts == 2);
    CHECK(prepared->outcome.adoptionCheckWork.vertices > 0);
    for (const auto& entity : prepared->entities) {
        const auto* curve = dynamic_cast<const LC_OffsetCurve*>(entity.get());
        REQUIRE(curve);
        CHECK(curve->getParent() == nullptr);
        CHECK(curve->sourceHandle() == 0);
        CHECK(curve->getUserDefVar("cached-local") == "retained");
        REQUIRE(Geo::checkCache(curve->getData(), curve->definition(), curve->checkedWorldTolerance()));
    }
    RS_Line other;
    LC_CurveOffsetMaterializationResult refused;
    refused.status = LC_CurveOffsetStatus::SingularOffset;
    parent.keep(&other, LC_CurveOffsetSide::Left, 1, makeDefaultOffsetSourceBudget(), refused);
    CHECK_FALSE(moved.updatePreviewCache(parent, &source));
    CHECK(parent.snapshot(&source)->otherEntries == 1);
    CHECK(source.sourceHandle() == 91);
}

TEST_CASE("Cached Produce carries action-wide eviction across a fresh helper process",
          "[lc-offsetcurve][worker-client][preview-portable]") {
    auto& rt = runtime();
    OwnedClient owned{rt};
    Receipts receipts;
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    LC_OffsetPreviewCache parent;
    const auto budget = makeDefaultOffsetSourceBudget();
    LC_CurveOffsetMaterializationResult refused;
    refused.status = LC_CurveOffsetStatus::SingularOffset;
    parent.keep(&source, LC_CurveOffsetSide::Left, 10, budget, refused);
    std::vector<std::unique_ptr<RS_Line>> otherSources;
    otherSources.reserve(255);
    for (int i = 1; i <= 255; ++i) {
        otherSources.push_back(std::make_unique<RS_Line>(nullptr, RS_Vector{0, double(i)}, RS_Vector{1, double(i)}));
        parent.keep(otherSources.back().get(), LC_CurveOffsetSide::Left, 1, budget, refused);
    }

    auto snapshot = parent.snapshot(&source);
    REQUIRE(snapshot);
    REQUIRE(snapshot->entries.size() == 1);
    CHECK(snapshot->otherEntries == 255);
    Req::Produce produce;
    produce.source = source.getData();
    produce.minimum = source.getMin();
    produce.maximum = source.getMax();
    produce.context.topLevel = true;
    produce.coordinate = {3, 2};
    produce.distance = .25;
    produce.copies = 1;
    produce.preview = true;
    Req::CachedProduce cached{std::move(produce), *snapshot};
    REQUIRE(owned.get().submit({token(1), std::move(cached)}, Client::Mode::Preview, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 6);
    REQUIRE(completion.updatePreviewCache(parent, &source));

    const auto after = parent.snapshot(&source);
    REQUIRE(after);
    CHECK(after->cleared);
    CHECK(after->otherEntries == 0);
    REQUIRE(after->entries.size() == 1);
    LC_CurveOffsetMaterializationResult found;
    CHECK_FALSE(parent.find(otherSources.front().get(), LC_CurveOffsetSide::Left, 1, budget, found));
    CHECK(parent.find(&source, after->entries.front().side, after->entries.front().magnitude, budget, found));
    CHECK(found.status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Ordered mixed offset batches retain numeric prefixes and bind exact helper requests",
          "[lc-offsetcurve][worker-client][ordered-preparation]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    Receipts receipts;
    class CountedLine final : public RS_Line {
    public:
        using RS_Line::RS_Line;
        mutable unsigned calls = 0;
        std::vector<RS_Entity*> createOffset(const RS_Vector& point, const double& distance) const override {
            ++calls; return RS_Line::createOffset(point, distance);
        }
    };
    CountedLine line{nullptr, {0, 0}, {2, 0}}, last{nullptr, {0, 4}, {2, 4}};
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    RS_OffsetData data; data.coord = {3, 2}; data.distance = .25; data.number = 2;
    data.multipleCopies = true; data.keepOriginals = false; data.asOffsetCurve = true;
    LC_OffsetBatchLimits limits;
    LC_OffsetPreviewCache cache;
    LC_OffsetBatchPreparation prepared{data, {&line, &source, &last}, false, limits};
    LC_DocumentModificationBatch batch;
    REQUIRE_FALSE(prepared.advance(batch, &cache)); CHECK(batch.entitiesToAdd.empty());
    CHECK(line.calls == 2); CHECK(last.calls == 0); CHECK(prepared.pendingSource() == &source);
    auto request = prepared.request(token(1), &cache); REQUIRE(request);
    REQUIRE(std::holds_alternative<Req::CachedProduce>(request->operation));
    const auto& op = std::get<Req::CachedProduce>(request->operation).produce;
    CHECK(op.limits.maxDeepEntitiesPerRequest == limits.maxDeepEntitiesPerRequest - 2);
    REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
    rt.until([&] { return receipts.calls[0] != 0; });
    const auto& completion = completed(receipts.at(0), 1, 6);
    auto otherToken = prepared.request(token(2), &cache); REQUIRE(otherToken);
    CHECK_FALSE(prepared.accept(completion));
    request = prepared.request(token(1), &cache); REQUIRE(request);
    REQUIRE(prepared.accept(completion));
    REQUIRE(prepared.advance(batch, &cache)); CHECK_FALSE(prepared.pendingSource());
    REQUIRE(prepared.outcome().sources.size() == 3);
    CHECK(prepared.outcome().sources[0].source == &line);
    CHECK(prepared.outcome().sources[1].source == &source);
    CHECK(prepared.outcome().sources[2].source == &last);
    CHECK(batch.entitiesToAdd.size() == 6); CHECK(batch.entitiesToDelete.size() == 3);
    CHECK(line.calls == 2); CHECK(last.calls == 2);
    const auto outputs = batch.entitiesToAdd;
    REQUIRE(prepared.advance(batch, &cache)); CHECK(batch.entitiesToAdd == outputs);
    CHECK(line.calls == 2); CHECK(last.calls == 2);
    CHECK_FALSE(source.isDeleted()); CHECK_FALSE(line.isDeleted()); CHECK_FALSE(last.isDeleted());
}

TEST_CASE("Typed parabola sources use bounded worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][parabola]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::array<LC_Parabola, 5> sources{{
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{4, -3}, RS_Vector{15, 3}, RS_Vector{19, -5}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{7, -2}, RS_Vector{5, 7.25}, RS_Vector{-5, 0.5}}}},
        LC_Parabola{nullptr, LC_ParabolaData::FromEndPointsTangents(
            {{{0.0, 0.0}, {10.0, 0.0}}}, {{{1.0, 1e-14}, {1.0, -1e-14}}})}
    }};
    const std::array<double, 2> distances{{.5, 2.75}};
    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        LC_Parabola& source = sources[sourceIndex];
        LC_CurveJet midpoint;
        REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Interior, midpoint));
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        REQUIRE(normal.magnitude() > 0.0);
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};
        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            const double distance = distances[distanceIndex];
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(sourceIndex, distance, side);
                const std::size_t requestId = 1 + sourceIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distance; data.number = 1;
                data.multipleCopies = true; data.keepOriginals = true;
                LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
                LC_DocumentModificationBatch batch;

                REQUIRE_FALSE(prepared.advance(batch));
                CHECK(prepared.pendingSource() == &source);
                auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& operation = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &source);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                for (const RS_Entity* entity : batch.entitiesToAdd)
                    CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(entity));
                CHECK_FALSE(source.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}

TEST_CASE("From-four-points parabola offsets retain worker caches across file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-from-four-points");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-6;
    constexpr double angle = 0.37;
    const RS_Vector translation{10.0, -20.0};
    const auto transform = [&](const RS_Vector& point) {
        RS_Vector mapped = point * scale;
        mapped.rotate(angle);
        return mapped + translation;
    };
    std::array<RS_Vector, 3> expectedControls;
    std::transform(controls.begin(), controls.end(), expectedControls.begin(), transform);
    const auto sampleAt = [&](const double t) {
        const double mt = 1.0 - t;
        return transform(controls[0] * (mt * mt) +
                         controls[1] * (2.0 * mt * t) +
                         controls[2] * (t * t));
    };
    std::vector<RS_Vector> samples;
    for (const double t : {0.0, 0.3, 0.7, 1.0})
        samples.push_back(sampleAt(t));
    const std::array<RS_Vector, 3> independentSamples{{
        sampleAt(0.15), sampleAt(0.5), sampleAt(0.85)}};
    const auto candidates = LC_ParabolaData::From4Points(samples);
    REQUIRE_FALSE(candidates.empty());
    const double fitTolerance = 1e-8 * scale;
    const auto candidate = std::find_if(candidates.begin(), candidates.end(), [&](const auto& value) {
        const auto matches = [&](const RS_Vector& sample) {
            return value.fromX(value.findX(sample)).distanceTo(sample) <= fitTolerance;
        };
        if (!value.isValid() || !std::all_of(samples.begin(), samples.end(), matches) ||
            !std::all_of(independentSamples.begin(), independentSamples.end(), matches))
            return false;
        const bool forwardControls = std::equal(value.m_controlPoints.begin(), value.m_controlPoints.end(),
            expectedControls.begin(), [fitTolerance](const RS_Vector& actual, const RS_Vector& expected) {
                return actual.distanceTo(expected) <= fitTolerance;
            });
        const bool reversedControls = std::equal(value.m_controlPoints.begin(), value.m_controlPoints.end(),
            expectedControls.rbegin(), [fitTolerance](const RS_Vector& actual, const RS_Vector& expected) {
                return actual.distanceTo(expected) <= fitTolerance;
            });
        return forwardControls || reversedControls;
    });
    REQUIRE(candidate != candidates.end());

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDXFRW2018, "r2018.dxf"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    qint64 requestId = 1;
    for (const double signedDistance : {5e-6, -5e-6}) {
        CAPTURE(signedDistance);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts generatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, generatedReceipts.into(0)));
        rt.until([&] { return generatedReceipts.calls[0] != 0; });
        const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
        const auto& result = std::get<Reply::Native>(generated.reply().result);
        REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
        auto generatedNative = generated.nativeSource(attributes);
        REQUIRE(generatedNative);
        REQUIRE(generatedNative->sourceDefinition());
        CHECK(generatedNative->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(generatedNative->getData(), cache);

        const Req::ValidateSourceCache validation{cache, definition, {}};
        Receipts validatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId + 1), validation}, Client::Mode::Commit,
            validatedReceipts.into(0)));
        rt.until([&] { return validatedReceipts.calls[0] != 0; });
        const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
        auto admitted = validated.nativeValidatedSource(attributes);
        REQUIRE(admitted);
        REQUIRE(admitted->sourceDefinition());
        CHECK(admitted->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(admitted->getData(), cache);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        auto* layer = new RS_Layer("Offset");
        graphic.addLayer(layer);
        admitted->setLayer(layer);
        graphic.addEntity(admitted.release());
        const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
        for (std::size_t laneIndex = 0; laneIndex < lanes.size(); ++laneIndex) {
            const Lane& lane = lanes[laneIndex];
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                continue;
#endif
            const auto path = directory.file(
                std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
            if (!libreDwgReader.isEmpty() &&
                (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                const QJsonArray objects = document.object().value("OBJECTS").toArray();
                CHECK(std::any_of(objects.begin(), objects.end(), [](const QJsonValue& object) {
                    return object.toObject().value("entity").toString() == "SPLINE";
                }));
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            LC_OffsetCurve* reopenedOffset = nullptr;
            for (RS_Entity* entity : reopened) {
                if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                    continue;
                REQUIRE(reopenedOffset == nullptr);
                reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            REQUIRE(reopenedOffset);
            REQUIRE(reopenedOffset->sourceDefinition());
            CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) == expectedFingerprint);
            const auto* reopenedParabola = std::get_if<LC_ParabolaData>(
                &reopenedOffset->sourceDefinition()->source.value);
            REQUIRE(reopenedParabola);
            for (std::size_t point = 0; point < candidate->m_controlPoints.size(); ++point)
                CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                          candidate->m_controlPoints[point]) <= fitTolerance);
        }
        requestId += 2;
    }
}

TEST_CASE("Near-parallel endpoint-tangent parabola retains its worker cache across file lanes",
          "[lc-offsetcurve][worker-client][parabola][tangent][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    const QString requestedProfile =
        qEnvironmentVariable("LC_OFFSET_CLIENT_PROFILE");
    const QString retainedOutputPath =
        qEnvironmentVariable("LC_OFFSET_ODA_OUTPUT_DIR");
    const std::filesystem::path retainedOutputDirectory =
        retainedOutputPath.isEmpty()
            ? std::filesystem::path{}
            : std::filesystem::path{retainedOutputPath.toStdString()};
    if (!retainedOutputDirectory.empty()) {
        std::error_code error;
        std::filesystem::create_directories(retainedOutputDirectory, error);
        REQUIRE_FALSE(error);
    }
    lc::test::OutputDirectory directory("offset-parabola-near-parallel-tangents");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
    const RS_Vector frameTranslation{37.0, -19.0};

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDXFRW2018, "r2018.dxf"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    qint64 requestId = 1;
    const auto rotate = [](const RS_Vector& point) {
        constexpr double angle = 0.41;
        return RS_Vector{std::cos(angle) * point.x - std::sin(angle) * point.y,
                         std::sin(angle) * point.x + std::cos(angle) * point.y};
    };
    struct Profile {
        std::string name;
        LC_ParabolaData source;
        double scale = 1.0;
        double curvatureRatio = 0.0;
    };
    std::vector<Profile> profiles;
    const std::array<std::pair<const char*, double>, 10> slopeProfiles{{
        {"0.2", 0.2}, {"1e-4", 1e-4}, {"1e-6", 1e-6}, {"1e-8", 1e-8},
        {"1e-9", 1e-9}, {"1e-10", 1e-10}, {"1e-11", 1e-11},
        {"1e-12", 1e-12}, {"1e-13", 1e-13}, {"1e-14", 1e-14}}};
    for (const auto& [name, tangentSlope] : slopeProfiles) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + frameTranslation,
              rotate({10.0, 0.0}) + frameTranslation}},
            {{rotate({1.0, tangentSlope}), rotate({1.0, -tangentSlope})}})});
    }
    const RS_Vector highOrigin{1e9, -2e9};
    const std::array<std::pair<const char*, double>, 14> highOriginSlopeProfiles{{
        {"high-origin-1e-4", 1e-4},
        {"high-origin-1e-5", 1e-5},
        {"high-origin-1e-6", 1e-6},
        {"high-origin-1e-7", 1e-7},
        {"high-origin-1e-8", 1e-8},
        {"high-origin-5e-9", 5e-9},
        {"high-origin-2e-9", 2e-9},
        {"high-origin-1.5e-9", 1.5e-9},
        {"high-origin-1.25e-9", 1.25e-9},
        {"high-origin-1.125e-9", 1.125e-9},
        {"high-origin-1.10625e-9", 1.10625e-9},
        {"high-origin-1.1046875e-9", 1.1046875e-9},
        {"high-origin-1.1044921875e-9", 1.1044921875e-9},
        {"high-origin-1.1044677734375e-9", 1.1044677734375e-9}}};
    for (const auto& [name, tangentSlope] : highOriginSlopeProfiles) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + highOrigin,
              rotate({10.0, 0.0}) + highOrigin}},
            {{rotate({1.0, tangentSlope}), rotate({1.0, -tangentSlope})}})});
    }
    const std::array<std::pair<const char*, RS_Vector>, 2> translatedOrigins{{
        {"origin-1e6", {1e6, -2e6}}, {"origin-1e8", {1e8, -2e8}}}};
    for (const auto& [name, origin] : translatedOrigins) {
        profiles.push_back({name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin, rotate({10.0, 0.0}) + origin}},
            {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}})});
    }
    profiles.push_back({"large-scale-origin-1e12",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.8, 0.6}), rotate({0.6, -0.8})}}), 1e3});
    profiles.push_back({"steep-asymmetric-backtracking-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({-0.6, 0.8}),
             rotate({0.9, -0.4358898943540673})}}), 1e3});
    profiles.push_back({"mirrored-steep-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.8, -0.6}), rotate({0.6, 0.8})}}), 1e3});
    profiles.push_back({"near-vertical-opposing-origin-1e12-large",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
              rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
            {{rotate({0.2, 0.9797958971132712}),
             rotate({0.2, -0.9797958971132712})}}), 1e3});
    const std::array<std::pair<const char*, std::array<RS_Vector, 2>>, 6>
        additionalHighOriginLayouts{{
            {"unequal-steep", {{{0.2, 0.9797958971132712},
                                 {0.9, -0.4358898943540673}}}},
            {"oblique", {{{0.6, 0.8}, {0.9, -0.4358898943540673}}}},
            {"shallow-bend", {{{1.0, 0.2}, {0.7, -0.35}}}},
            {"opposite-bend", {{{1.0, -0.4}, {0.8, 0.25}}}},
            {"backtracking-start", {{{-0.2, 0.9797958971132712},
                                      {0.9, -0.4358898943540673}}}},
            {"backtracking-end", {{{0.9, 0.4358898943540673},
                                    {-0.2, -0.9797958971132712}}}},
        }};
    for (const auto& [name, tangents] : additionalHighOriginLayouts) {
        profiles.push_back({std::string{name} + "-origin-1e12-large",
            LC_ParabolaData::FromEndPointsTangents(
                {{rotate({0.0, 0.0}) + RS_Vector{1e12, -2e12},
                  rotate({1e4, 0.0}) + RS_Vector{1e12, -2e12}}},
                {{rotate(tangents[0]), rotate(tangents[1])}}), 1e3});
    }
    profiles.push_back({"small-scale-translated-origin",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + RS_Vector{1e3, -2e3},
              rotate({1e-3, 0.0}) + RS_Vector{1e3, -2e3}}},
            {{rotate({1.0, 1e-6}), rotate({1.0, -1e-6})}}), 1e-3});
    profiles.push_back({"large-scale-large-origin",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + highOrigin,
              rotate({1e5, 0.0}) + highOrigin}},
            {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}}), 1e3});
    profiles.push_back({"small-scale-1e-8", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({0.0, 0.0}) + frameTranslation,
          rotate({1e-3, 0.0}) + frameTranslation}},
        {{rotate({1.0, 1e-8}), rotate({1.0, -1e-8})}}), 1e-4});
    profiles.push_back({"large-scale-1e-14", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({0.0, 0.0}) + frameTranslation,
          rotate({1e5, 0.0}) + frameTranslation}},
        {{rotate({1.0, 1e-14}), rotate({1.0, -1e-14})}}), 1e4});
    profiles.push_back({"asymmetric-tangents", LC_ParabolaData::FromEndPointsTangents(
        {{rotate({7.0, -2.0}) + frameTranslation,
          rotate({-5.0, 0.5}) + frameTranslation}},
        {{rotate({-2.0, 9.25}), rotate({-10.0, -6.75})}})});
    profiles.push_back({"asymmetric-tangents-reversed",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({-5.0, 0.5}) + frameTranslation,
              rotate({7.0, -2.0}) + frameTranslation}},
            {{rotate({10.0, 6.75}), rotate({2.0, -9.25})}})});
    const auto steepAsymmetricProfile = [&](const char* name, const double scale,
                                            const RS_Vector& origin) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin,
              rotate({10.0 * scale, 0.0}) + origin}},
            {{rotate({0.8, 0.6}), rotate({0.6, -0.8})}}), scale};
    };
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-small-scale",
                                               1e-3, {1e3, -2e3}));
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-unit-scale",
                                               1.0, frameTranslation));
    profiles.push_back(steepAsymmetricProfile("steep-asymmetric-large-scale",
                                               1e3, highOrigin));
    const auto reversedSteepProfile = [&](const char* name, const double scale,
                                          const RS_Vector& origin,
                                          const RS_Vector& firstTangent,
                                          const RS_Vector& secondTangent) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({10.0 * scale, 0.0}) + origin,
              rotate({0.0, 0.0}) + origin}},
            {{rotate(secondTangent) * -1.0, rotate(firstTangent) * -1.0}}), scale};
    };
    for (const auto& [name, scale, origin] : std::array{
             std::tuple{"steep-asymmetric-mirror-reversed-small", 1e-3, RS_Vector{1e3, -2e3}},
             std::tuple{"steep-asymmetric-mirror-reversed-unit", 1.0, frameTranslation},
             std::tuple{"steep-asymmetric-mirror-reversed-large", 1e3, highOrigin}}) {
        profiles.push_back(reversedSteepProfile(
            name, scale, origin, {0.8, -0.6}, {0.6, 0.8}));
    }
    for (const auto& [name, scale, origin] : std::array{
             std::tuple{"steep-asymmetric-unequal-reversed-small", 1e-3, RS_Vector{1e3, -2e3}},
             std::tuple{"steep-asymmetric-unequal-reversed-unit", 1.0, frameTranslation},
             std::tuple{"steep-asymmetric-unequal-reversed-large", 1e3, highOrigin}}) {
        profiles.push_back(reversedSteepProfile(
            name, scale, origin, {0.2, 0.9797958971132712},
            {0.9, -0.4358898943540673}));
    }
    const auto extremeMagnitudeProfile = [&](const char* name, const double scale,
                                             const RS_Vector& origin) {
        return Profile{name, LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin,
              rotate({10.0 * scale, 0.0}) + origin}},
            {{rotate({8e-151, 6e-151}), rotate({6e149, -8e149})}}), scale};
    };
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-small", 1e-3,
        {1e3, -2e3}));
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-unit", 1.0,
        frameTranslation));
    profiles.push_back(extremeMagnitudeProfile(
        "steep-asymmetric-extreme-tangent-magnitudes-large", 1e3,
        highOrigin));
    const auto addCurvatureProfiles = [&](
        const char* layoutName, const RS_Vector& firstTangent,
        const RS_Vector& secondTangent,
        const std::initializer_list<double>& ratios = {0.1, 0.5, 0.9}) {
        struct CurvatureFrame {
            const char* name;
            double scale;
            RS_Vector origin;
        };
        const std::array<CurvatureFrame, 3> curvatureFrames{{
            {"small", 1e-3, {1e3, -2e3}},
            {"unit", 1.0, frameTranslation},
            {"large", 1e3, highOrigin}}};
        for (const CurvatureFrame& frame : curvatureFrames) {
            const std::array<LC_ParabolaData, 2> sources{{
                LC_ParabolaData::FromEndPointsTangents(
                    {{rotate({0.0, 0.0}) + frame.origin,
                      rotate({10.0 * frame.scale, 0.0}) + frame.origin}},
                    {{rotate(firstTangent), rotate(secondTangent)}}),
                LC_ParabolaData::FromEndPointsTangents(
                    {{rotate({10.0 * frame.scale, 0.0}) + frame.origin,
                      rotate({0.0, 0.0}) + frame.origin}},
                    {{rotate(secondTangent) * -1.0,
                      rotate(firstTangent) * -1.0}})}};
            for (const auto& [traversal, source] : std::array{
                     std::pair{"forward", sources[0]},
                     std::pair{"reversed", sources[1]}}) {
                REQUIRE(source.isValid());
                const double vertexRadius =
                    2.0 * source.m_focus.distanceTo(source.m_vertex);
                REQUIRE(std::isfinite(vertexRadius));
                REQUIRE(vertexRadius > 0.0);
                for (const double curvatureRatio : ratios) {
                    const std::string name = std::string{"curvature-"} +
                        traversal + "-" + layoutName + "-" + frame.name +
                        "-ratio-" + std::to_string(curvatureRatio);
                    profiles.push_back({name, source, frame.scale, curvatureRatio});
                }
            }
        }
    };
    addCurvatureProfiles("steep", {0.8, 0.6}, {0.6, -0.8});
    addCurvatureProfiles("mirror", {0.8, -0.6}, {0.6, 0.8});
    addCurvatureProfiles("unequal", {0.2, 0.9797958971132712},
                         {0.9, -0.4358898943540673});
    addCurvatureProfiles("oblique", {0.6, 0.8},
                         {0.9, -0.4358898943540673});
    addCurvatureProfiles("shallow-bend", {1.0, 0.2}, {0.7, -0.35});
    addCurvatureProfiles("near-vertical",
                         {0.2, 0.9797958971132712},
                         {0.2, -0.9797958971132712});
    addCurvatureProfiles("opposite-bend", {1.0, -0.4}, {0.8, 0.25});
    addCurvatureProfiles("backtracking-start",
                         {-0.2, 0.9797958971132712},
                         {0.9, -0.4358898943540673},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("strong-backtracking-start", {-0.6, 0.8},
                         {0.9, -0.4358898943540673},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("backtracking-end", {0.9, 0.4358898943540673},
                         {-0.2, -0.9797958971132712},
                         {0.1, 0.5, 0.9, 1.0, 1.02});
    addCurvatureProfiles("magnitude-ratio", {8e-151, 6e-151},
                         {6e149, -8e149});
    profiles.push_back({"mirrored-tangents",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + frameTranslation,
              rotate({10.0, 0.0}) + frameTranslation}},
            {{rotate({1.0, -0.2}), rotate({1.0, 0.2})}})});
    profiles.push_back({"tiny-tangent-vectors",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e-150, 9.25e-150}),
              rotate({-10e-150, -6.75e-150})}})});
    profiles.push_back({"huge-tangent-vectors",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e150, 9.25e150}),
              rotate({-10e150, -6.75e150})}})});
    profiles.push_back({"first-tangent-tiny-second-huge",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e-150, 9.25e-150}),
              rotate({-10e150, -6.75e150})}})});
    profiles.push_back({"first-tangent-huge-second-tiny",
        LC_ParabolaData::FromEndPointsTangents(
            {{rotate({7.0, -2.0}) + frameTranslation,
              rotate({-5.0, 0.5}) + frameTranslation}},
            {{rotate({-2e150, 9.25e150}),
              rotate({-10e-150, -6.75e-150})}})});
    std::size_t executedProfiles = 0;
    for (const Profile& profile : profiles) {
        if (!requestedProfile.isEmpty() &&
            QString::fromStdString(profile.name) != requestedProfile)
            continue;
        ++executedProfiles;
        CAPTURE(profile.name);
        const LC_ParabolaData& source = profile.source;
        REQUIRE(source.isValid());
        for (const double signedUnitDistance : {0.5, -0.5}) {
            const double signedDistance = profile.curvatureRatio > 0.0
                ? (signedUnitDistance > 0.0 ? 1.0 : -1.0) *
                      profile.curvatureRatio *
                      2.0 * source.m_focus.distanceTo(source.m_vertex)
                : signedUnitDistance * profile.scale;
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{
                LC_OffsetSourceGeometry{source}, signedDistance,
                1e-4 * profile.scale, false};
            Receipts generatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId), Req::GenerateSource{definition, {}}},
                Client::Mode::Commit, generatedReceipts.into(0)));
            rt.until([&] { return generatedReceipts.calls[0] != 0; });
            const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
            const auto& result = std::get<Reply::Native>(generated.reply().result);
            INFO("engineStatus=" << (result.engineStatus
                                         ? static_cast<int>(*result.engineStatus)
                                         : -1)
                 << " refusal=" << static_cast<int>(result.refusal)
                 << " ordinaryStatus=" << static_cast<int>(result.ordinaryStatus)
                 << " samples=" << result.sampleUnits
                 << " attemptedPieces=" << result.attemptedOutputUsage.cubicPieces
                 << " attemptedEntities=" << result.attemptedOutputUsage.outputEntities
                 << " attemptedDeep=" << result.attemptedOutputUsage.deepEntities);
            REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
            auto generatedNative = generated.nativeSource(attributes);
            REQUIRE(generatedNative);
            REQUIRE(generatedNative->sourceDefinition());
            CHECK(generatedNative->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            exactCache(generatedNative->getData(), cache);
            if (profile.name.rfind("steep-asymmetric-", 0) == 0 ||
                profile.name.rfind("curvature-", 0) == 0) {
                const std::array<RS_Vector, 2> endpoints{
                    source.m_controlPoints.front(), source.m_controlPoints.back()};
                const std::array<RS_Vector, 2> tangents{
                    source.m_controlPoints[1] - source.m_controlPoints[0],
                    source.m_controlPoints[2] - source.m_controlPoints[1]};
                std::array<RS_Vector, 2> expectedOffsetEndpoints;
                for (std::size_t i = 0; i < endpoints.size(); ++i) {
                    const RS_Vector unitTangent = tangents[i].normalized();
                    const RS_Vector leftNormal{-unitTangent.y, unitTangent.x};
                    expectedOffsetEndpoints[i] = endpoints[i] +
                        leftNormal * signedDistance;
                }
                const std::array<RS_Vector, 2> actualOffsetEndpoints{
                    generatedNative->getStartpoint(), generatedNative->getEndpoint()};
                const double coordinateMagnitude = std::max({
                    std::abs(endpoints[0].x), std::abs(endpoints[0].y),
                    std::abs(endpoints[1].x), std::abs(endpoints[1].y),
                    std::abs(signedDistance), 1.0});
                const double endpointTolerance = std::max(
                    1e-4 * profile.scale,
                    128.0 * std::numeric_limits<double>::epsilon() * coordinateMagnitude);
                const double forwardError =
                    actualOffsetEndpoints[0].distanceTo(expectedOffsetEndpoints[0]) +
                    actualOffsetEndpoints[1].distanceTo(expectedOffsetEndpoints[1]);
                const double reverseError =
                    actualOffsetEndpoints[0].distanceTo(expectedOffsetEndpoints[1]) +
                    actualOffsetEndpoints[1].distanceTo(expectedOffsetEndpoints[0]);
                CHECK(std::min(forwardError, reverseError) <= 2.0 * endpointTolerance);
            }

            Receipts validatedReceipts;
            REQUIRE(owned.get().submit(
                {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
                Client::Mode::Commit, validatedReceipts.into(0)));
            rt.until([&] { return validatedReceipts.calls[0] != 0; });
            const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
            auto admitted = validated.nativeValidatedSource(attributes);
            REQUIRE(admitted);
            REQUIRE(admitted->sourceDefinition());
            CHECK(admitted->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::Parabola);
            exactCache(admitted->getData(), cache);

            RS_Graphic drawing;
            drawing.initForNewDocument();
            auto* layer = new RS_Layer("Offset");
            drawing.addLayer(layer);
            admitted->setLayer(layer);
            drawing.addEntity(admitted.release());
            const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
            for (const Lane& lane : lanes) {
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                    continue;
#endif
                CAPTURE(lane.extension);
                const auto path = directory.file(
                    std::to_string(requestId) + "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(drawing, path, lane.format));
                if (!retainedOutputDirectory.empty() &&
                    (lane.format == RS2::FormatDWG ||
                     lane.format == RS2::FormatDWG2018)) {
                    std::error_code error;
                    std::filesystem::copy_file(
                        path, retainedOutputDirectory / path.filename(),
                        std::filesystem::copy_options::overwrite_existing, error);
                    REQUIRE_FALSE(error);
                }
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() &&
                    (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
                    QProcess reader;
                    reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                    REQUIRE(reader.waitForStarted());
                    REQUIRE(reader.waitForFinished(30000));
                    INFO(reader.readAllStandardError().toStdString());
                    REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                    REQUIRE(reader.exitCode() == 0);
                    const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                    REQUIRE(document.isObject());
                    const QJsonArray objects = document.object().value("OBJECTS").toArray();
                    const bool hasTypedSourceEed = std::any_of(
                        objects.begin(), objects.end(), [](const QJsonValue& objectValue) {
                            const QJsonObject object = objectValue.toObject();
                            if (object.value("entity").toString() != "SPLINE") return false;
                            bool hasOffsetApp = false;
                            bool hasTypedSourceTag = false;
                            const QJsonArray eed = object.value("eed").toArray();
                            for (const QJsonValue& recordValue : eed) {
                                const QString value = recordValue.toObject().value("value").toString();
                                hasOffsetApp = hasOffsetApp || value == "LC_OFFSET_CURVE";
                                hasTypedSourceTag = hasTypedSourceTag || value == "TYPED_SOURCE";
                            }
                            return hasOffsetApp && hasTypedSourceTag;
                        });
                    CHECK(hasTypedSourceEed);
                }
#endif
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                LC_OffsetCurve* reopenedOffset = nullptr;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                }
                REQUIRE(reopenedOffset);
                REQUIRE(reopenedOffset->sourceDefinition());
                CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
                CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                      expectedFingerprint);
                const auto* reopenedSource = std::get_if<LC_ParabolaData>(
                    &reopenedOffset->sourceDefinition()->source.value);
                REQUIRE(reopenedSource);
                double sourceMagnitude = 1.0;
                for (const RS_Vector& point : source.m_controlPoints)
                    sourceMagnitude = std::max({sourceMagnitude, std::abs(point.x), std::abs(point.y)});
                const double sourceTolerance = std::max(
                    2e-14, 8.0 * std::numeric_limits<double>::epsilon() * sourceMagnitude);
                for (std::size_t i = 0; i < source.m_controlPoints.size(); ++i)
                    CHECK(reopenedSource->m_controlPoints[i].distanceTo(
                              source.m_controlPoints[i]) < sourceTolerance);
            }
            requestId += 2;
        }
    }
    if (!requestedProfile.isEmpty()) CHECK(executedProfiles == 1);
}

TEST_CASE("Every balanced parabola sample permutation survives worker cache validation",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][permutation][persistence][parabola-permutation-persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-permutation-persistence");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr std::array<std::array<double, 4>, 4> layouts{{
        {{0.1, 0.3, 0.7, 0.9}},
        {{0.05, 0.2, 0.65, 0.95}},
        {{0.02, 0.31, 0.68, 0.98}},
        {{0.1, 0.45, 0.46, 0.9}},
    }};
    constexpr std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
    constexpr double scale = 1e-1;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e6, -2e6};
    const auto mapPoint = [&](RS_Vector point) {
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        return mapPoint(controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                        controls[2] * (t * t));
    };
    std::array<RS_Vector, 3> independent;
    std::transform(independentParameters.begin(), independentParameters.end(),
                   independent.begin(), pointAt);
    const double worldMagnitude = std::max(std::abs(translation.x), std::abs(translation.y));
    const double fitTolerance = std::max(
        scale * 1e-7,
        256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDXFRW2018, "r2018.dxf"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    qint64 requestId = 1;
    for (const auto& parameters : layouts) {
        CAPTURE(parameters);
        std::array<RS_Vector, 4> samples;
        std::transform(parameters.begin(), parameters.end(), samples.begin(), pointAt);
        std::array<std::size_t, 4> order{{0, 1, 2, 3}};
        do {
            CAPTURE(order, angle, translation);
            std::vector<RS_Vector> orderedSamples;
            for (const std::size_t index : order)
                orderedSamples.push_back(samples[index]);
            const auto candidates = LC_ParabolaData::From4Points(orderedSamples);
            const auto candidate = std::find_if(
                candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData &value) {
                  if (!value.isValid())
                    return false;
                  const auto fits = [&](const RS_Vector &point) {
                    return value.fromX(value.findX(point)).distanceTo(point) <=
                           fitTolerance;
                  };
                  return std::all_of(samples.begin(), samples.end(), fits) &&
                         std::all_of(independent.begin(), independent.end(),
                                     fits);
                });
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
              CAPTURE(signedDistance);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4,
                  false};
              Receipts generatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generatedReceipts.into(0)));
              rt.until([&] { return generatedReceipts.calls[0] != 0; });
              const auto &generated =
                  completed(generatedReceipts.at(0), requestId, 7);
              const auto &result =
                  std::get<Reply::Native>(generated.reply().result);
              REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
              RS_SplineData cache;
              REQUIRE(
                  LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
              auto native = generated.nativeSource(attributes);
              REQUIRE(native);
              REQUIRE(native->sourceDefinition());
              CHECK(native->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(native->getData(), cache);

              Receipts validatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId + 1),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validatedReceipts.into(0)));
              rt.until([&] { return validatedReceipts.calls[0] != 0; });
              const auto &validated =
                  completed(validatedReceipts.at(0), requestId + 1, 8);
              auto admitted = validated.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());
              CHECK(admitted->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(admitted->getData(), cache);

              RS_Graphic graphic;
              graphic.initForNewDocument();
              auto *layer = new RS_Layer("Offset");
              graphic.addLayer(layer);
              admitted->setLayer(layer);
              graphic.addEntity(admitted.release());
              const auto expectedFingerprint =
                  RS_Spline::geometryFingerprint(cache);
              for (const Lane &lane : lanes) {
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG ||
                    lane.format == RS2::FormatDWG2018)
                  continue;
#endif
                const auto path = directory.file(std::to_string(requestId) +
                                                 "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                for (int pass = 0; pass < 2; ++pass) {
                  RS_Graphic reopened;
                  REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                  LC_OffsetCurve *reopenedOffset = nullptr;
                  for (RS_Entity *entity : reopened) {
                    if (entity->isDeleted() ||
                        entity->rtti() != RS2::EntityOffsetCurve)
                      continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
                  }
                  REQUIRE(reopenedOffset);
                  REQUIRE(reopenedOffset->sourceDefinition());
                  CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                        LC_OffsetSourceGeometry::Kind::Parabola);
                  CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                        signedDistance);
                  CHECK(RS_Spline::geometryFingerprint(
                            reopenedOffset->getData()) == expectedFingerprint);
                  const auto *reopenedParabola = std::get_if<LC_ParabolaData>(
                      &reopenedOffset->sourceDefinition()->source.value);
                  REQUIRE(reopenedParabola);
                  for (std::size_t point = 0;
                       point < candidate->m_controlPoints.size(); ++point)
                    CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                              candidate->m_controlPoints[point]) <=
                          fitTolerance);
                  if (pass == 0)
                    REQUIRE(
                        lc::test::exportDrawing(reopened, path, lane.format));
                }
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() &&
                    (lane.format == RS2::FormatDWG ||
                     lane.format == RS2::FormatDWG2018)) {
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
                  const QJsonArray objects =
                      document.object().value("OBJECTS").toArray();
                  CHECK(std::any_of(
                      objects.begin(), objects.end(),
                      [](const QJsonValue &objectValue) {
                        const QJsonObject object = objectValue.toObject();
                        if (object.value("entity").toString() != "SPLINE")
                          return false;
                        bool hasOffsetApp = false;
                        bool hasTypedSourceTag = false;
                        for (const QJsonValue &recordValue :
                             object.value("eed").toArray()) {
                          const QString value =
                              recordValue.toObject().value("value").toString();
                          hasOffsetApp =
                              hasOffsetApp || value == "LC_OFFSET_CURVE";
                          hasTypedSourceTag =
                              hasTypedSourceTag || value == "TYPED_SOURCE";
                        }
                        return hasOffsetApp && hasTypedSourceTag;
                      }));
                }
#endif
              }
              requestId += 2;
            }
        } while (std::next_permutation(order.begin(), order.end()));
    }
}

TEST_CASE("Every interior parabola sample permutation survives the worker "
          "profile and scale matrix",
          "[lc-offsetcurve][worker-client][parabola][from-four-points]["
          "permutation][matrix][parabola-profile-matrix]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  auto &rt = runtime();
  OwnedClient owned{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

  const std::array<std::array<RS_Vector, 3>, 3> controlProfiles{{
      {{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}},
      {{{-80.0, 40.0}, {15.0, -35.0}, {110.0, 75.0}}},
      {{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}},
  }};
  constexpr std::array<std::array<double, 4>, 4> layouts{{
      {{0.1, 0.3, 0.7, 0.9}},
      {{0.05, 0.2, 0.65, 0.95}},
      {{0.02, 0.31, 0.68, 0.98}},
      {{0.1, 0.45, 0.46, 0.9}},
  }};
  constexpr std::array<double, 4> scales{{1e-3, 1e-2, 1e-1, 1.0}};
  constexpr std::array<double, 3> independentParameters{{0.15, 0.5, 0.85}};
  constexpr double angle = 0.6435011087932844;
  const std::array<RS_Vector, 2> translations{{{1e6, -2e6}, {1e9, -2e9}}};

  qint64 requestId = 100000;
  for (std::size_t translationIndex = 0; translationIndex < translations.size();
       ++translationIndex) {
    const RS_Vector translation = translations[translationIndex];
    const auto mapPoint = [&](RS_Vector point, const double scale) {
      point *= scale;
      point.rotate(angle);
      return point + translation;
    };
    for (std::size_t profileIndex = 0; profileIndex < controlProfiles.size();
         ++profileIndex) {
      const auto &controls = controlProfiles[profileIndex];
      for (const double scale : scales) {
        CAPTURE(profileIndex, scale, angle, translation);
        const auto pointAt = [&](const double t) {
          const double mt = 1.0 - t;
          return mapPoint(controls[0] * (mt * mt) +
                              controls[1] * (2.0 * mt * t) +
                              controls[2] * (t * t),
                          scale);
        };
        std::array<RS_Vector, 3> independent;
        std::transform(independentParameters.begin(),
                       independentParameters.end(), independent.begin(),
                       pointAt);
        const double worldMagnitude =
            std::max(std::abs(translation.x), std::abs(translation.y));
        const double fitTolerance = std::max(
            scale * 1e-7,
            256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);

        for (std::size_t layoutIndex = 0; layoutIndex < layouts.size();
             ++layoutIndex) {
          const auto &parameters = layouts[layoutIndex];
          CAPTURE(parameters);
          std::array<RS_Vector, 4> samples;
          std::transform(parameters.begin(), parameters.end(), samples.begin(),
                         pointAt);
          std::array<std::size_t, 4> order{{0, 1, 2, 3}};
          const bool allPermutations =
              translationIndex == 0 ||
              (profileIndex == 2 && scale == 1.0 && layoutIndex == 0);
          do {
            CAPTURE(order);
            std::vector<RS_Vector> orderedSamples;
            for (const std::size_t index : order)
              orderedSamples.push_back(samples[index]);
            const auto candidates =
                LC_ParabolaData::From4Points(orderedSamples);
            const auto candidate = std::find_if(
                candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData &value) {
                  if (!value.isValid())
                    return false;
                  const auto fits = [&](const RS_Vector &point) {
                    return value.fromX(value.findX(point)).distanceTo(point) <=
                           fitTolerance;
                  };
                  return std::all_of(samples.begin(), samples.end(), fits) &&
                         std::all_of(independent.begin(), independent.end(),
                                     fits);
                });
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
              CAPTURE(signedDistance);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4,
                  false};
              Receipts generatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generatedReceipts.into(0)));
              rt.until([&] { return generatedReceipts.calls[0] != 0; });
              const auto &generated =
                  completed(generatedReceipts.at(0), requestId, 7);
              const auto &result =
                  std::get<Reply::Native>(generated.reply().result);
              REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
              RS_SplineData cache;
              REQUIRE(
                  LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
              CAPTURE(result.refusal, result.ordinaryStatus, result.engineRuns);
              auto native = generated.nativeSource(attributes);
              if (!native) {
                CHECK(translationIndex == 1);
                CHECK(result.refusal ==
                      LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                CHECK(result.engineRuns == 1);
                requestId += 2;
                continue;
              }
              REQUIRE(native);
              REQUIRE(native->sourceDefinition());
              CHECK(native->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(native->getData(), cache);

              Receipts validatedReceipts;
              REQUIRE(owned.get().submit(
                  {token(requestId + 1),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validatedReceipts.into(0)));
              rt.until([&] { return validatedReceipts.calls[0] != 0; });
              const auto &validated =
                  completed(validatedReceipts.at(0), requestId + 1, 8);
              auto admitted = validated.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());
              CHECK(admitted->sourceDefinition()->source.kind() ==
                    LC_OffsetSourceGeometry::Kind::Parabola);
              exactCache(admitted->getData(), cache);
              requestId += 2;
            }
          } while (allPermutations &&
                   std::next_permutation(order.begin(), order.end()));
        }
      }
    }
  }
}

TEST_CASE("Four-point parabola reconstruction matrix survives worker cache validation",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][matrix]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<std::array<RS_Vector, 3>, 3> controlProfiles{{
        {{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}},
        {{{-80.0, 40.0}, {15.0, -35.0}, {110.0, 75.0}}},
        {{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}},
    }};
    const std::array<std::array<double, 4>, 3> layouts{{
        {{0.0, 0.001, 0.02, 1.0}},
        {{0.0, 0.9, 0.99, 1.0}},
        {{0.0, 0.98, 0.999, 1.0}},
    }};
    qint64 requestId = 1;
    for (const auto& frame : fourPointParabolaFrames()) {
        const std::size_t profileIndex = frame.profile;
        const double scale = frame.scale;
        CAPTURE(profileIndex, scale, frame.angle, frame.translation);
        const auto& controls = controlProfiles[profileIndex];
        const auto transform = [&](const RS_Vector& point) {
            RS_Vector mapped = point * scale;
            mapped.rotate(frame.angle);
            return mapped + frame.translation;
        };
        const auto pointAt = [&](const double t) {
            const double mt = 1.0 - t;
            return transform(controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                             controls[2] * (t * t));
        };
        const std::array<RS_Vector, 3> independent{{pointAt(0.15), pointAt(0.5), pointAt(0.85)}};
        const double worldMagnitude = std::max({std::abs(frame.translation.x),
                                                std::abs(frame.translation.y), scale});
        const double fitTolerance = std::max(
            scale * 1e-7, 256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
        auto frameLayouts = std::vector<std::array<double, 4>>(layouts.begin(), layouts.end());
        if (frame.denseEndLayoutOnly)
            frameLayouts = {frame.clusteredLayout};
        if (frame.denseEndLayoutOnly && frame.clusteredLayout[1] == 0.98) {
            frameLayouts.push_back({{0.05, 0.2, 0.65, 0.95}});
            frameLayouts.push_back({{0.1, 0.3, 0.7, 0.9}});
            frameLayouts.push_back({{0.02, 0.31, 0.68, 0.98}});
            frameLayouts.push_back({{0.1, 0.45, 0.46, 0.9}});
        }
        if (scale == 1e-6 || scale == 1.0 || scale == 1e6)
            if (!frame.denseEndLayoutOnly)
                frameLayouts.push_back({{0.0, 0.95, 0.995, 1.0}});
        for (const auto& layout : frameLayouts) {
            CAPTURE(layout);
            std::vector<RS_Vector> samples;
            for (const double t : layout)
                samples.push_back(pointAt(t));
            if (layout[0] == 0.1 && layout[1] == 0.3 &&
                layout[2] == 0.7 && layout[3] == 0.9)
                std::reverse(samples.begin(), samples.end());
            const auto candidates = LC_ParabolaData::From4Points(samples);
            auto candidate = std::find_if(candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData& value) {
                    if (!value.isValid())
                        return false;
                    const auto matches = [&](const RS_Vector& point) {
                        return value.fromX(value.findX(point)).distanceTo(point) <= fitTolerance;
                    };
                    return std::all_of(samples.begin(), samples.end(), matches) &&
                           std::all_of(independent.begin(), independent.end(), matches);
                });
            if (candidate == candidates.end() &&
                frame.angle == 0.6435011087932844 &&
                frame.translation.x == 1e6 && frame.translation.y == -2e6 &&
                layout[1] >= 0.95) {
                CHECK(candidate == candidates.end());
                candidate = std::find_if(candidates.begin(), candidates.end(),
                    [&](const LC_ParabolaData& value) {
                        if (!value.isValid())
                            return false;
                        return std::all_of(samples.begin(), samples.end(),
                            [&](const RS_Vector& point) {
                                return value.fromX(value.findX(point)).distanceTo(point) <=
                                       fitTolerance;
                            });
                    });
            }
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
                CAPTURE(signedDistance);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
                Receipts generatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId), Req::GenerateSource{definition, {}}},
                    Client::Mode::Commit, generatedReceipts.into(0)));
                rt.until([&] { return generatedReceipts.calls[0] != 0; });
                const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
                const auto& result = std::get<Reply::Native>(generated.reply().result);
                REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
                auto native = generated.nativeSource(attributes);
                REQUIRE(native);
                REQUIRE(native->sourceDefinition());
                CHECK(native->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                exactCache(native->getData(), cache);

                Receipts validatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
                    Client::Mode::Commit, validatedReceipts.into(0)));
                rt.until([&] { return validatedReceipts.calls[0] != 0; });
                const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
                auto admitted = validated.nativeValidatedSource(attributes);
                REQUIRE(admitted);
                REQUIRE(admitted->sourceDefinition());
                CHECK(admitted->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                exactCache(admitted->getData(), cache);
                requestId += 2;
            }
        }
    }
}

TEST_CASE("High-origin small-scale four-point parabola survives worker and file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][high-origin][small-scale][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-high-origin-small-scale");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-3;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e6, -2e6};
    const double worldMagnitude = std::max(std::abs(translation.x),
                                           std::abs(translation.y));
    const double fitTolerance = std::max(scale * 1e-7,
        256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
    const double independentTolerance = 2.0 * fitTolerance;
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        RS_Vector point = controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                          controls[2] * (t * t);
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const std::array<double, 4> sampleParameters{{0.05, 0.2, 0.65, 0.95}};
    std::vector<RS_Vector> samples;
    for (const double t : sampleParameters)
        samples.push_back(pointAt(t));
    const std::array<RS_Vector, 3> independent{{pointAt(0.15), pointAt(0.5), pointAt(0.85)}};
    const auto candidates = LC_ParabolaData::From4Points(samples);
    const auto candidate = std::find_if(
        candidates.cbegin(), candidates.cend(), [&](const LC_ParabolaData& value) {
            if (!value.isValid())
                return false;
            const auto errorAt = [&](const RS_Vector& point) {
                return value.fromX(value.findX(point)).distanceTo(point);
            };
            return std::all_of(samples.cbegin(), samples.cend(), [&](const RS_Vector& point) {
                       return errorAt(point) <= fitTolerance;
                   }) &&
                   std::all_of(independent.cbegin(), independent.cend(),
                       [&](const RS_Vector& point) {
                           return errorAt(point) <= independentTolerance;
                       });
        });
    REQUIRE(candidate != candidates.cend());

    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDXFRW2018, "r2018.dxf"},
        {RS2::FormatDWG2018, "r2018.dwg"},
    }};
    qint64 requestId = 1;
    for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
        CAPTURE(signedDistance, fitTolerance);
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts generatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, generatedReceipts.into(0)));
        rt.until([&] { return generatedReceipts.calls[0] != 0; });
        const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
        const auto& generatedResult = std::get<Reply::Native>(generated.reply().result);
        REQUIRE(generatedResult.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generatedResult.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generatedResult.ordinary, cache));
        auto native = generated.nativeSource(attributes);
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(native->getData(), cache);

        Receipts validatedReceipts;
        REQUIRE(owned.get().submit(
            {token(requestId + 1), Req::ValidateSourceCache{cache, definition, {}}},
            Client::Mode::Commit, validatedReceipts.into(0)));
        rt.until([&] { return validatedReceipts.calls[0] != 0; });
        const auto& validated = completed(validatedReceipts.at(0), requestId + 1, 8);
        auto admitted = validated.nativeValidatedSource(attributes);
        REQUIRE(admitted);
        REQUIRE(admitted->sourceDefinition());
        CHECK(admitted->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Parabola);
        exactCache(admitted->getData(), cache);

        RS_Graphic graphic;
        graphic.initForNewDocument();
        admitted->setLayer(graphic.getActiveLayer());
        graphic.addEntity(admitted.release());
        const auto fingerprint = RS_Spline::geometryFingerprint(cache);
        for (const Lane& lane : lanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                continue;
#endif
            const auto path = directory.file(
                std::to_string(requestId) + "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            for (int pass = 0; pass < 2; ++pass) {
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                LC_OffsetCurve* reopenedOffset = nullptr;
                for (RS_Entity* entity : reopened) {
                    if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                }
                REQUIRE(reopenedOffset);
                REQUIRE(reopenedOffset->sourceDefinition());
                const auto& reopenedDefinition = *reopenedOffset->sourceDefinition();
                CHECK(reopenedDefinition.source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                CHECK(reopenedDefinition.signedDistance == signedDistance);
                CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) == fingerprint);
                const auto* reopenedParabola =
                    std::get_if<LC_ParabolaData>(&reopenedDefinition.source.value);
                REQUIRE(reopenedParabola);
                for (std::size_t i = 0; i < candidate->m_controlPoints.size(); ++i)
                    CHECK(reopenedParabola->m_controlPoints[i].distanceTo(
                              candidate->m_controlPoints[i]) <= independentTolerance);
                if (pass == 0)
                    REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
            }
        }
        requestId += 2;
    }
}

TEST_CASE("High-origin small-scale parabola worker refuses cache promotion",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][high-origin][cache-refusal]") {
    lc::test::QuietLog quiet;
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<RS_Vector, 3> controls{{
        {-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}};
    constexpr double scale = 1e-3;
    constexpr double angle = 0.6435011087932844;
    const RS_Vector translation{1e12, -2e12};
    const auto pointAt = [&](const double t) {
        const double mt = 1.0 - t;
        RS_Vector point = controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                          controls[2] * (t * t);
        point *= scale;
        point.rotate(angle);
        return point + translation;
    };
    const std::array<double, 4> sampleParameters{{0.05, 0.2, 0.65, 0.95}};
    std::vector<RS_Vector> samples;
    for (const double t : sampleParameters)
        samples.push_back(pointAt(t));
    const auto candidates = LC_ParabolaData::From4Points(samples);
    const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
        [&](const LC_ParabolaData& value) {
            if (!value.isValid()) return false;
            return std::all_of(samples.cbegin(), samples.cend(), [&](const RS_Vector& point) {
                return value.fromX(value.findX(point)).distanceTo(point) < 0.01;
            });
        });
    REQUIRE(candidate != candidates.cend());

    qint64 requestId = 1;
    for (const double signedDistance : {0.005, -0.005}) {
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
        Receipts receipts;
        REQUIRE(owned.get().submit(
            {token(requestId), Req::GenerateSource{definition, {}}},
            Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), requestId, 7);
        const auto& generated = std::get<Reply::Native>(completion.reply().result);
        CHECK(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        CHECK(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
        CHECK(generated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
        CHECK_FALSE(generated.curve);
        CHECK_FALSE(generated.changed);
        REQUIRE_FALSE(generated.ordinary.empty());
        RS_SplineData cache;
        CHECK(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        RS_Spline checked{nullptr, cache};
        CHECK(checked.validate());
        auto sourceEntity = definition.source.makeEntity();
        REQUIRE(sourceEntity);
        CHECK_FALSE(LC_OffsetWorkerTolerance::directOptions(definition, *sourceEntity).has_value());
        const auto* worldParabola = std::get_if<LC_ParabolaData>(&definition.source.value);
        REQUIRE(worldParabola);
        auto localPoints = worldParabola->m_controlPoints;
        const RS_Vector localOrigin = localPoints.front();
        for (RS_Vector& point : localPoints) point -= localOrigin;
        const LC_ParabolaData localParabolaData{localPoints};
        LC_Parabola localParabola{nullptr, localParabolaData};
        const LC_OffsetSourceDefinition localDefinition{
            LC_OffsetSourceGeometry{localParabolaData}, signedDistance, 1e-4, false};
        CHECK(LC_OffsetWorkerTolerance::directOptions(localDefinition, localParabola).has_value());
        CHECK_FALSE(completion.nativeSource(attributes));
        requestId++;
    }
}

TEST_CASE("Four-point parabola matrix retains typed sources across file lanes",
          "[lc-offsetcurve][worker-client][parabola][from-four-points][matrix][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-parabola-matrix-persistence");
    auto& rt = runtime();
    OwnedClient owned{rt};
    RS_EntityContainer owner;
    RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};

    const std::array<std::array<RS_Vector, 3>, 3> controlProfiles{{
        {{{-100.0, 50.0}, {0.0, -50.0}, {100.0, 50.0}}},
        {{{-80.0, 40.0}, {15.0, -35.0}, {110.0, 75.0}}},
        {{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}},
    }};
    const std::array<std::array<double, 4>, 3> layouts{{
        {{0.0, 0.001, 0.02, 1.0}},
        {{0.0, 0.9, 0.99, 1.0}},
        {{0.0, 0.98, 0.999, 1.0}},
    }};
    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDXFRW2018, "r2018.dxf"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    qint64 requestId = 1;
    for (const auto& frame : fourPointParabolaFrames()) {
        if (!frame.includePersistence)
            continue;
        const std::size_t profileIndex = frame.profile;
        const double scale = frame.scale;
        CAPTURE(profileIndex, scale, frame.angle, frame.translation);
        const auto& controls = controlProfiles[profileIndex];
        const auto transform = [&](const RS_Vector& point) {
            RS_Vector mapped = point * scale;
            mapped.rotate(frame.angle);
            return mapped + frame.translation;
        };
        const auto pointAt = [&](const double t) {
            const double mt = 1.0 - t;
            return transform(controls[0] * (mt * mt) + controls[1] * (2.0 * mt * t) +
                             controls[2] * (t * t));
        };
        const std::array<RS_Vector, 3> independent{{pointAt(0.15), pointAt(0.5), pointAt(0.85)}};
        const double worldMagnitude = std::max({std::abs(frame.translation.x),
                                                std::abs(frame.translation.y), scale});
        const double fitTolerance = std::max(
            scale * 1e-7, 256.0 * std::numeric_limits<double>::epsilon() * worldMagnitude);
        auto frameLayouts = std::vector<std::array<double, 4>>(layouts.begin(), layouts.end());
        if (frame.denseEndLayoutOnly)
            frameLayouts = {frame.clusteredLayout};
        if (frame.denseEndLayoutOnly && frame.clusteredLayout[1] == 0.98) {
            frameLayouts.push_back({{0.05, 0.2, 0.65, 0.95}});
            frameLayouts.push_back({{0.1, 0.3, 0.7, 0.9}});
        }
        if (scale == 1e-6 || scale == 1.0 || scale == 1e6)
            if (!frame.denseEndLayoutOnly)
                frameLayouts.push_back({{0.0, 0.95, 0.995, 1.0}});
        for (const auto& layout : frameLayouts) {
            CAPTURE(layout);
            std::vector<RS_Vector> samples;
            for (const double t : layout)
                samples.push_back(pointAt(t));
            if (layout[0] == 0.1 && layout[1] == 0.3 &&
                layout[2] == 0.7 && layout[3] == 0.9)
                std::reverse(samples.begin(), samples.end());
            const auto candidates = LC_ParabolaData::From4Points(samples);
            auto candidate = std::find_if(candidates.begin(), candidates.end(),
                [&](const LC_ParabolaData& value) {
                    if (!value.isValid())
                        return false;
                    const auto matches = [&](const RS_Vector& point) {
                        return value.fromX(value.findX(point)).distanceTo(point) <= fitTolerance;
                    };
                    return std::all_of(samples.begin(), samples.end(), matches) &&
                           std::all_of(independent.begin(), independent.end(), matches);
                });
            if (candidate == candidates.end() &&
                frame.angle == 0.6435011087932844 &&
                frame.translation.x == 1e6 && frame.translation.y == -2e6 &&
                layout[1] >= 0.95) {
                CHECK(candidate == candidates.end());
                candidate = std::find_if(candidates.begin(), candidates.end(),
                    [&](const LC_ParabolaData& value) {
                        if (!value.isValid())
                            return false;
                        return std::all_of(samples.begin(), samples.end(),
                            [&](const RS_Vector& point) {
                                return value.fromX(value.findX(point)).distanceTo(point) <=
                                       fitTolerance;
                            });
                    });
            }
            REQUIRE(candidate != candidates.end());

            for (const double signedDistance : {5.0 * scale, -5.0 * scale}) {
                CAPTURE(signedDistance);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{*candidate}, signedDistance, 1e-4, false};
                Receipts generatedReceipts;
                REQUIRE(owned.get().submit(
                    {token(requestId), Req::GenerateSource{definition, {}}},
                    Client::Mode::Commit, generatedReceipts.into(0)));
                rt.until([&] { return generatedReceipts.calls[0] != 0; });
                const auto& generated = completed(generatedReceipts.at(0), requestId, 7);
                const auto& result = std::get<Reply::Native>(generated.reply().result);
                REQUIRE(result.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.ordinaryStatus == Reply::OrdinaryStatus::Complete);
                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(result.ordinary, cache));
                auto native = generated.nativeSource(attributes);
                REQUIRE(native);
                REQUIRE(native->sourceDefinition());
                CHECK(native->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::Parabola);
                exactCache(native->getData(), cache);

                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                native->setLayer(layer);
                graphic.addEntity(native.release());
                const auto expectedFingerprint = RS_Spline::geometryFingerprint(cache);
                for (std::size_t laneIndex = 0; laneIndex < lanes.size(); ++laneIndex) {
                    const Lane& lane = lanes[laneIndex];
                    CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                    if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                        continue;
#endif
                    const auto path = directory.file(
                        std::to_string(requestId) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                    for (int pass = 0; pass < 2; ++pass) {
                        RS_Graphic reopened;
                        REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                        LC_OffsetCurve* reopenedOffset = nullptr;
                        for (RS_Entity* entity : reopened) {
                            if (entity->isDeleted() || entity->rtti() != RS2::EntityOffsetCurve)
                                continue;
                            REQUIRE(reopenedOffset == nullptr);
                            reopenedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
                        }
                        REQUIRE(reopenedOffset);
                        REQUIRE(reopenedOffset->sourceDefinition());
                        CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                              LC_OffsetSourceGeometry::Kind::Parabola);
                        CHECK(reopenedOffset->sourceDefinition()->signedDistance == signedDistance);
                        CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                              expectedFingerprint);
                        const auto* reopenedParabola = std::get_if<LC_ParabolaData>(
                            &reopenedOffset->sourceDefinition()->source.value);
                        REQUIRE(reopenedParabola);
                        for (std::size_t point = 0; point < candidate->m_controlPoints.size(); ++point)
                            CHECK(reopenedParabola->m_controlPoints[point].distanceTo(
                                      candidate->m_controlPoints[point]) <= fitTolerance);
                        if (pass == 0)
                            REQUIRE(lc::test::exportDrawing(reopened, path, lane.format));
                    }
#ifdef DWGSUPPORT
                    if (!libreDwgReader.isEmpty() &&
                        (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
                        QProcess reader;
                        reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                        REQUIRE(reader.waitForStarted());
                        REQUIRE(reader.waitForFinished(30000));
                        INFO(reader.readAllStandardError().toStdString());
                        REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                        REQUIRE(reader.exitCode() == 0);
                        const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                        REQUIRE(document.isObject());
                        const QJsonArray objects = document.object().value("OBJECTS").toArray();
                        CHECK(std::any_of(objects.begin(), objects.end(), [](const QJsonValue& object) {
                            return object.toObject().value("entity").toString() == "SPLINE";
                        }));
                    }
#endif
                }
                requestId += 2;
            }
        }
    }
}

TEST_CASE("Bounded hyperbola trim runs through worker preparation on both sides",
          "[lc-offsetcurve][worker-client][ordered-preparation][hyperbola][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::size_t requestId = 1;
    for (const auto& profile : {std::array<double, 2>{1.0, 1.5}, std::array<double, 2>{0.05, .4},
                                std::array<double, 2>{0.2, .4}}) {
        const double ratio = profile[0];
        const double parameterExtent = profile[1];
        const bool thin = ratio < 1.0;
        for (const bool oppositeBranch : {false, true}) {
            if (!thin && oppositeBranch) continue;
            for (const bool reverseBounds : {false, true}) {
                if (!thin && reverseBounds) continue;
                constexpr double semiMajor = 10.0;
                const LC_HyperbolaData hyperbolaData{{23, -17}, {semiMajor * std::cos(.37), semiMajor * std::sin(.37)},
                    ratio, reverseBounds ? parameterExtent : -parameterExtent,
                    reverseBounds ? -parameterExtent : parameterExtent, oppositeBranch};
                LC_Hyperbola source{nullptr, hyperbolaData};
                REQUIRE(source.isValid());
                const RS_Vector tangent = source.getTangentDirectionParam(0.0);
                REQUIRE(tangent.magnitude() > 0.0);
                RS_Vector normal{-tangent.y, tangent.x};
                normal = normal / normal.magnitude() * 8.0;
                const RS_Vector midpoint = source.getPoint(0.0, false);
                const std::array<RS_Vector, 2> sidePicks{{midpoint + normal, midpoint - normal}};
                const double vertexRadius = semiMajor * ratio * ratio;
                const std::array<double, 3> thinDistances{{.5 * vertexRadius, vertexRadius, 1.5 * vertexRadius}};
                const std::array<double, 2> thickDistances{{1.0, 4.0}};
                const std::size_t distanceCount = thin ? thinDistances.size() : thickDistances.size();

                for (std::size_t distanceIndex = 0; distanceIndex < distanceCount; ++distanceIndex) {
                    const double distance = thin ? thinDistances[distanceIndex] : thickDistances[distanceIndex];
                    for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                        CAPTURE(ratio, oppositeBranch, reverseBounds, distanceIndex, distance, side);
                        const std::size_t currentRequestId = requestId++;
                        Receipts receipts;
                        RS_OffsetData data;
                        data.coord = sidePicks[side]; data.distance = distance; data.number = 1;
                        data.multipleCopies = true; data.keepOriginals = true;
                        LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
                        LC_DocumentModificationBatch batch;

                        REQUIRE_FALSE(prepared.advance(batch));
                        CHECK(prepared.pendingSource() == &source);
                        auto request = prepared.request(token(currentRequestId));
                        REQUIRE(request);
                        REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                        const auto& operation = std::get<Req::Produce>(request->operation);
                        REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                        CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                              LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                        rt.until([&] { return receipts.calls[0] != 0; });
                        const auto& completion = completed(receipts.at(0), currentRequestId, 5);
                        REQUIRE(prepared.accept(completion));
                        REQUIRE(prepared.advance(batch));

                        REQUIRE(prepared.outcome().sources.size() == 1);
                        CHECK(prepared.outcome().sources.front().source == &source);
                        CHECK(prepared.outcome().sources.front().complete());
                        REQUIRE_FALSE(batch.entitiesToAdd.empty());
                        CHECK_FALSE(source.isDeleted());
                        prepared.release();
                        qDeleteAll(batch.entitiesToAdd);
                        batch.entitiesToAdd.clear();
                    }
                }
            }
        }
    }
}

TEST_CASE(
    "Thin bounded hyperbola cusp-boundary profiles cross the worker protocol",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][variants]") {
  auto &rt = runtime();
  OwnedClient client{rt};
  std::size_t requestId = 1;
  std::size_t cacheAdmissions = 0;
  std::size_t multiBranchRefusals = 0;

  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> intervalHalfWidths{{0.4, 0.8}};
  for (const double ratio : ratios) {
    constexpr double semiMajor = 10.0;
    const double vertexRadius = semiMajor * ratio * ratio;
    for (const bool oppositeBranch : {false, true}) {
      for (const bool reverseBounds : {false, true}) {
        for (const double halfWidth : intervalHalfWidths) {
          const LC_HyperbolaData data{
              RS_Vector{23.0, -17.0},
              RS_Vector{semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
              ratio,
              reverseBounds ? halfWidth : -halfWidth,
              reverseBounds ? -halfWidth : halfWidth,
              oppositeBranch};
          for (const double fraction : {0.5, 1.0, 1.5}) {
            for (const double sign : {-1.0, 1.0}) {
              CAPTURE(ratio, halfWidth, oppositeBranch, reverseBounds, fraction,
                      sign);
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{data}, sign * fraction * vertexRadius,
                  1e-4, false};
              const qint64 generationId = static_cast<qint64>(requestId++);
              Receipts generationReceipts;
              REQUIRE(client.get().submit(
                  {token(generationId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generationReceipts.into(0)));
              rt.until([&] { return generationReceipts.calls[0] != 0; });
              const auto &generatedCompletion =
                  completed(generationReceipts.at(0), generationId, 7);
              const auto &generated =
                  std::get<Reply::Native>(generatedCompletion.reply().result);
              REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
              REQUIRE(generated.ordinaryStatus ==
                      Reply::OrdinaryStatus::Complete);
              REQUIRE_FALSE(generated.ordinary.empty());
              for (const auto &output : generated.ordinary)
                CHECK(std::holds_alternative<RS_SplineData>(output));
              const auto &cache =
                  std::get<RS_SplineData>(generated.ordinary.front());

              const qint64 validationId = static_cast<qint64>(requestId++);
              Receipts validationReceipts;
              REQUIRE(client.get().submit(
                  {token(validationId),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validationReceipts.into(0)));
              rt.until([&] { return validationReceipts.calls[0] != 0; });
              const auto &validationCompletion =
                  completed(validationReceipts.at(0), validationId, 8);
              const auto &validated =
                  std::get<Reply::Native>(validationCompletion.reply().result);
              if (generated.ordinary.size() == 1) {
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
                ++cacheAdmissions;
              } else {
                CHECK(validated.refusal ==
                      LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
                ++multiBranchRefusals;
              }
            }
          }
        }
      }
    }
  }
  CHECK(cacheAdmissions + multiBranchRefusals ==
        ratios.size() * intervalHalfWidths.size() * 2 * 2 * 3 * 2);
  CHECK(cacheAdmissions > 0);
}

TEST_CASE(
    "Bounded hyperbola cusp profiles persist typed sources across file lanes",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][persistence][hyperbola-cusp-persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-hyperbola-cusp-persistence");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> intervalHalfWidths{{0.4, 0.8}};
  constexpr std::array<double, 3> curvatureFractions{{0.5, 1.0, 1.5}};
  struct Lane {
    RS2::FormatType format;
    const char *extension;
  };
  const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                   {RS2::FormatDXFRW2000, "r2000.dxf"},
                                   {RS2::FormatDWG, "r2000.dwg"},
                                   {RS2::FormatDXFRW2018, "r2018.dxf"},
                                   {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
  QString libreDwgReader = qEnvironmentVariable("DWGREAD");
  if (libreDwgReader.isEmpty())
    libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

  qint64 requestId = 200000;
  std::size_t generatedRows = 0;
  std::size_t persistedRows = 0;
  std::size_t nativeCacheRefusals = 0;
  std::size_t persistedFallbackRows = 0;
  std::size_t persistedMultiBranchRows = 0;
  std::size_t highOriginGeneratedRows = 0;
  std::array<std::size_t, 3> highOriginFallbackRows{};
  auto persistOrdinaryFallback = [&](const auto &outputs, qint64 generationId,
                                     std::size_t originIndex) {
    REQUIRE_FALSE(outputs.empty());
    RS_Graphic ordinaryGraphic;
    ordinaryGraphic.initForNewDocument();
    auto *ordinaryLayer = new RS_Layer("OrdinaryOffset");
    ordinaryGraphic.addLayer(ordinaryLayer);
    std::vector<std::uint64_t> expectedSplineFragments;
    std::vector<RS_LineData> expectedLines;
    std::size_t expectedLineCount = 0;
    std::size_t expectedSplineCount = 0;
    const auto coordinateUlp = [](const double value) {
      return std::max(
          std::abs(std::nextafter(value,
                                  std::numeric_limits<double>::infinity()) -
                   value),
          std::abs(value -
                   std::nextafter(value,
                                  -std::numeric_limits<double>::infinity())));
    };
    const auto endpointTolerance = [&coordinateUlp](const RS_Vector &first,
                                                     const RS_Vector &second) {
      const double ulpX = std::max(coordinateUlp(first.x),
                                   coordinateUlp(second.x));
      const double ulpY = std::max(coordinateUlp(first.y),
                                   coordinateUlp(second.y));
      return std::max(1e-4, 4.0 * std::hypot(ulpX, ulpY));
    };
    for (const auto &output : outputs) {
      const auto *splineData = std::get_if<RS_SplineData>(&output);
      if (splineData) {
        RS_Spline spline{nullptr, *splineData};
        REQUIRE(spline.validate());
        auto *entity = new RS_Spline(&ordinaryGraphic, *splineData);
        entity->setLayer(ordinaryLayer);
        ordinaryGraphic.addEntity(entity);
        expectedSplineFragments.push_back(
            RS_Spline::geometryFingerprint(*splineData));
        ++expectedSplineCount;
        continue;
      }
      const auto *segment = std::get_if<Req::Segment>(&output);
      REQUIRE(segment);
      const RS_LineData lineData{segment->start, segment->end};
      auto *entity = new RS_Line(&ordinaryGraphic, lineData);
      entity->setLayer(ordinaryLayer);
      ordinaryGraphic.addEntity(entity);
      expectedLines.push_back(lineData);
      ++expectedLineCount;
    }
    REQUIRE(expectedSplineFragments.size() + expectedLines.size() ==
            outputs.size());

    for (const Lane &lane : lanes) {
      CAPTURE(lane.extension);
#ifndef DWGSUPPORT
      if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
        continue;
#endif
      const auto path = directory.file(std::to_string(generationId) +
                                       "-ordinary-" + lane.extension);
      REQUIRE(lc::test::exportDrawing(ordinaryGraphic, path, lane.format));
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
      std::vector<std::uint64_t> actualSplineFragments;
      std::vector<RS_LineData> actualLines;
      for (RS_Entity *entity : reopened) {
        if (entity->isDeleted())
          continue;
        if (entity->rtti() == RS2::EntitySpline) {
          const auto *spline = dynamic_cast<const RS_Spline *>(entity);
          REQUIRE(spline);
          actualSplineFragments.push_back(
              RS_Spline::geometryFingerprint(spline->getData()));
        } else if (entity->rtti() == RS2::EntityLine) {
          const auto *line = dynamic_cast<const RS_Line *>(entity);
          REQUIRE(line);
          actualLines.push_back(line->getData());
        }
      }
      std::sort(actualSplineFragments.begin(), actualSplineFragments.end());
      std::sort(expectedSplineFragments.begin(), expectedSplineFragments.end());
      CHECK(actualSplineFragments == expectedSplineFragments);
      REQUIRE(actualLines.size() == expectedLines.size());
      for (const RS_LineData &expectedLine : expectedLines) {
        const auto match = std::find_if(
            actualLines.begin(), actualLines.end(),
            [&](const RS_LineData &actualLine) {
              return (actualLine.startpoint.distanceTo(expectedLine.startpoint) <=
                          endpointTolerance(actualLine.startpoint,
                                            expectedLine.startpoint) &&
                      actualLine.endpoint.distanceTo(expectedLine.endpoint) <=
                          endpointTolerance(actualLine.endpoint,
                                            expectedLine.endpoint)) ||
                     (actualLine.startpoint.distanceTo(expectedLine.endpoint) <=
                          endpointTolerance(actualLine.startpoint,
                                            expectedLine.endpoint) &&
                      actualLine.endpoint.distanceTo(expectedLine.startpoint) <=
                          endpointTolerance(actualLine.endpoint,
                                            expectedLine.startpoint));
            });
        REQUIRE(match != actualLines.end());
        actualLines.erase(match);
      }
    }
#ifdef DWGSUPPORT
    if (!libreDwgReader.isEmpty()) {
      for (const Lane &lane : lanes) {
        if (lane.format != RS2::FormatDWG && lane.format != RS2::FormatDWG2018)
          continue;
        const auto path = directory.file(std::to_string(generationId) +
                                         "-ordinary-" + lane.extension);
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
        const QJsonArray objects = document.object().value("OBJECTS").toArray();
        std::size_t lineCount = 0;
        std::size_t splineCount = 0;
        for (const QJsonValue &objectValue : objects) {
          const QJsonObject object = objectValue.toObject();
          const QString entityType = object.value("entity").toString();
          if (entityType == "LINE") {
            ++lineCount;
            continue;
          }
          if (entityType != "SPLINE")
            continue;
          ++splineCount;
          const int degree = object.value("degree").toInt(-1);
          const QJsonArray knots = object.value("knots").toArray();
          const QJsonArray controls = object.value("ctrl_pts").toArray();
          CHECK(degree >= 1);
          CHECK(controls.size() >= degree + 1);
          CHECK(knots.size() == controls.size() + degree + 1);
        }
        CHECK(lineCount == expectedLineCount);
        CHECK(splineCount == expectedSplineCount);
      }
    }
#endif
    ++persistedFallbackRows;
    if (originIndex != 0)
      ++highOriginFallbackRows[originIndex - 1];
    if (outputs.size() > 1)
      ++persistedMultiBranchRows;
  };
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
  bool persistenceShardIsValid = false;
  const int persistenceShard = qEnvironmentVariableIntValue(
      "LC_OFFSET_CLIENT_HYPERBOLA_CUSP_SHARD", &persistenceShardIsValid);
  if (persistenceShardIsValid)
    REQUIRE((persistenceShard >= 0 &&
             persistenceShard < static_cast<int>(origins.size() * ratios.size())));
  for (std::size_t originIndex = 0; originIndex < origins.size();
       ++originIndex) {
    const RS_Vector &origin = origins[originIndex];
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    for (std::size_t ratioIndex = 0; ratioIndex < ratios.size(); ++ratioIndex) {
      if (persistenceShardIsValid &&
          persistenceShard != static_cast<int>(originIndex * ratios.size() + ratioIndex))
        continue;
      const double ratio = ratios[ratioIndex];
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const bool reverseBounds : {false, true}) {
          for (std::size_t widthIndex = 0;
               widthIndex < intervalHalfWidths.size(); ++widthIndex) {
            const double halfWidth = intervalHalfWidths[widthIndex];
            const LC_HyperbolaData data{origin,
                                        RS_Vector{semiMajor * std::cos(0.37),
                                                  semiMajor * std::sin(0.37)},
                                        ratio,
                                        reverseBounds ? halfWidth : -halfWidth,
                                        reverseBounds ? -halfWidth : halfWidth,
                                        oppositeBranch};
            for (const double fraction : curvatureFractions) {
              for (const double sign : {-1.0, 1.0}) {
                CAPTURE(origin.x, origin.y, ratio, halfWidth, oppositeBranch,
                        reverseBounds, fraction, sign);
                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{data},
                    sign * fraction * vertexRadius, 1e-4, false};
                const qint64 generationId = requestId++;
                Receipts generationReceipts;
                REQUIRE(client.get().submit(
                    {token(generationId), Req::GenerateSource{definition, {}}},
                    Client::Mode::Commit, generationReceipts.into(0)));
                rt.until([&] { return generationReceipts.calls[0] != 0; });
                const auto &generatedCompletion =
                    completed(generationReceipts.at(0), generationId, 7);
                const auto &generated =
                    std::get<Reply::Native>(generatedCompletion.reply().result);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus ==
                        Reply::OrdinaryStatus::Complete);
                REQUIRE_FALSE(generated.ordinary.empty());
                ++generatedRows;
                const bool highOriginProfile = originIndex != 0;
                if (highOriginProfile)
                  ++highOriginGeneratedRows;
                if (generated.ordinary.size() != 1) {
                  ++nativeCacheRefusals;
                  persistOrdinaryFallback(generated.ordinary, generationId,
                                          originIndex);
                  continue;
                }

                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                            cache));
                const qint64 validationId = requestId++;
                Receipts validationReceipts;
                REQUIRE(client.get().submit(
                    {token(validationId),
                     Req::ValidateSourceCache{cache, definition, {}}},
                    Client::Mode::Commit, validationReceipts.into(0)));
                rt.until([&] { return validationReceipts.calls[0] != 0; });
                const auto &validationCompletion =
                    completed(validationReceipts.at(0), validationId, 8);
                const auto &validated = std::get<Reply::Native>(
                    validationCompletion.reply().result);
                if (validated.refusal != LC_OffsetCurveRefusal::None ||
                    !validated.changed) {
                  ++nativeCacheRefusals;
                  persistOrdinaryFallback(generated.ordinary, generationId,
                                          originIndex);
                  continue;
                }

                auto admitted =
                    validationCompletion.nativeValidatedSource(attributes);
                REQUIRE(admitted);
                REQUIRE(admitted->sourceDefinition());
                CHECK(admitted->sourceDefinition()->source.kind() ==
                      LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                exactCache(admitted->getData(), cache);
                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto *layer = new RS_Layer("Offset");
                graphic.addLayer(layer);
                admitted->setLayer(layer);
                graphic.addEntity(admitted.release());
                const auto fingerprint = RS_Spline::geometryFingerprint(cache);

                for (const Lane &lane : lanes) {
                  CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                  if (lane.format == RS2::FormatDWG ||
                      lane.format == RS2::FormatDWG2018)
                    continue;
#endif
                  const auto path = directory.file(
                      std::to_string(generationId) + "-" + lane.extension);
                  REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                  for (int pass = 0; pass < 2; ++pass) {
                    RS_Graphic reopened;
                    REQUIRE(
                        lc::test::importDrawing(reopened, path, lane.format));
                    LC_OffsetCurve *reopenedOffset = nullptr;
                    for (RS_Entity *entity : reopened) {
                      if (entity->isDeleted() ||
                          entity->rtti() != RS2::EntityOffsetCurve)
                        continue;
                      REQUIRE(reopenedOffset == nullptr);
                      reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
                    }
                    REQUIRE(reopenedOffset);
                    REQUIRE(reopenedOffset->sourceDefinition());
                    CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                          LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
                    CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                          definition.signedDistance);
                    CHECK(RS_Spline::geometryFingerprint(
                              reopenedOffset->getData()) == fingerprint);
                    const auto *reopenedData = std::get_if<LC_HyperbolaData>(
                        &reopenedOffset->sourceDefinition()->source.value);
                    REQUIRE(reopenedData);
                    CHECK(reopenedData->center.distanceTo(data.center) < 1e-9);
                    CHECK(reopenedData->majorP.distanceTo(data.majorP) < 1e-9);
                    CHECK(reopenedData->ratio == data.ratio);
                    CHECK(reopenedData->angle1 == data.angle1);
                    CHECK(reopenedData->angle2 == data.angle2);
                    CHECK(reopenedData->reversed == data.reversed);
                    if (pass == 0)
                      REQUIRE(
                          lc::test::exportDrawing(reopened, path, lane.format));
                  }
#ifdef DWGSUPPORT
                  if (!libreDwgReader.isEmpty() &&
                      (lane.format == RS2::FormatDWG ||
                       lane.format == RS2::FormatDWG2018)) {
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
                    const QJsonArray objects =
                        document.object().value("OBJECTS").toArray();
                    CHECK(std::any_of(
                        objects.begin(), objects.end(),
                        [](const QJsonValue &objectValue) {
                          const QJsonObject object = objectValue.toObject();
                          if (object.value("entity").toString() != "SPLINE")
                            return false;
                          bool offsetApp = false;
                          bool typedSource = false;
                          for (const QJsonValue &record :
                               object.value("eed").toArray()) {
                            const QString value =
                                record.toObject().value("value").toString();
                            offsetApp = offsetApp || value == "LC_OFFSET_CURVE";
                            typedSource =
                                typedSource || value == "TYPED_SOURCE";
                          }
                          return offsetApp && typedSource;
                        }));
                  }
#endif
                }
                ++persistedRows;
              }
            }
          }
        }
      }
    }
  }
  const std::size_t baseOriginRows = ratios.size() * intervalHalfWidths.size() *
                                     2 * 2 * curvatureFractions.size() * 2;
  const std::size_t highOriginRows =
      (origins.size() - 1) * ratios.size() * 2 * 2 * intervalHalfWidths.size() *
      curvatureFractions.size() * 2;
  if (persistenceShardIsValid) {
    const std::size_t rowsPerRatio =
        2 * 2 * intervalHalfWidths.size() * curvatureFractions.size() * 2;
    const std::size_t originIndex =
        static_cast<std::size_t>(persistenceShard) / ratios.size();
    CHECK(generatedRows == rowsPerRatio);
    CHECK(highOriginGeneratedRows == (originIndex == 0 ? 0 : rowsPerRatio));
    if (originIndex > 0)
      CHECK(highOriginFallbackRows[originIndex - 1] > 0);
  } else {
    CHECK(generatedRows == baseOriginRows + highOriginRows);
    CHECK(highOriginGeneratedRows == highOriginRows);
    CHECK(highOriginFallbackRows[0] > 0);
    CHECK(highOriginFallbackRows[1] > 0);
    CHECK(highOriginFallbackRows[2] > 0);
  }
  CHECK(persistedRows > 0);
  CHECK(persistedFallbackRows > 0);
  CHECK(persistedMultiBranchRows > 0);
  CHECK(persistedRows + nativeCacheRefusals == generatedRows);
}

TEST_CASE("asymmetric hyperbola intervals persist across DXF and DWG lanes",
          "[lc-offsetcurve][worker-client][hyperbola][cusp][asymmetric]["
          "persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory(
      "offset-hyperbola-asymmetric-persistence");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  constexpr std::array<std::pair<double, double>, 4> intervals{
      {{-0.4, 0.8}, {-0.8, 0.4}, {0.0, 0.8}, {-0.8, 0.0}}};
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
  struct Lane {
    RS2::FormatType format;
    const char *extension;
  };
  const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                   {RS2::FormatDXFRW2000, "r2000.dxf"},
                                   {RS2::FormatDWG, "r2000.dwg"},
                                   {RS2::FormatDXFRW2018, "r2018.dxf"},
                                   {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
  QString libreDwgReader = qEnvironmentVariable("DWGREAD");
  if (libreDwgReader.isEmpty())
    libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
  qint64 requestId = 250000;
  std::size_t persistedRows = 0;
  for (std::size_t originIndex = 0; originIndex < origins.size();
       ++originIndex) {
    const RS_Vector &origin = origins[originIndex];
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    constexpr double ratio = 0.2;
    const double vertexRadius = semiMajor * ratio * ratio;
    const std::size_t intervalCount = intervals.size();
    for (std::size_t intervalIndex = 0; intervalIndex < intervalCount;
         ++intervalIndex) {
      const auto [intervalStart, intervalEnd] = intervals[intervalIndex];
      for (const bool reverseBounds : {false, true}) {
        for (const bool oppositeBranch : {false, true}) {
          for (const double sign : {-1.0, 1.0}) {
            const LC_HyperbolaData data{
                origin,
                RS_Vector{semiMajor * std::cos(0.37),
                          semiMajor * std::sin(0.37)},
                ratio,
                reverseBounds ? intervalEnd : intervalStart,
                reverseBounds ? intervalStart : intervalEnd,
                oppositeBranch};
            const double tolerance = veryHighOrigin ? 0.05 : 1e-4;
            const std::array<double, 2> fractions{{0.25, 1.0}};
            const std::size_t fractionCount = veryHighOrigin ? 2 : 1;
            for (std::size_t fractionIndex = 0; fractionIndex < fractionCount;
                 ++fractionIndex) {
              const double fraction = fractions[fractionIndex];
              const LC_OffsetSourceDefinition definition{
                  LC_OffsetSourceGeometry{data}, sign * vertexRadius * fraction,
                  tolerance, false};
              CAPTURE(originIndex, intervalStart, intervalEnd, reverseBounds,
                      oppositeBranch, sign, fraction);

              const qint64 generationId = requestId++;
              Receipts generationReceipts;
              REQUIRE(client.get().submit(
                  {token(generationId), Req::GenerateSource{definition, {}}},
                  Client::Mode::Commit, generationReceipts.into(0)));
              rt.until([&] { return generationReceipts.calls[0] != 0; });
              const auto &generationCompletion =
                  completed(generationReceipts.at(0), generationId, 7);
              const auto &generated =
                  std::get<Reply::Native>(generationCompletion.reply().result);
              REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
              REQUIRE(generated.ordinaryStatus ==
                      Reply::OrdinaryStatus::Complete);
              REQUIRE(generated.ordinary.size() == 1);
              RS_SplineData cache;
              REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary,
                                                          cache));

              const qint64 validationId = requestId++;
              Receipts validationReceipts;
              REQUIRE(client.get().submit(
                  {token(validationId),
                   Req::ValidateSourceCache{cache, definition, {}}},
                  Client::Mode::Commit, validationReceipts.into(0)));
              rt.until([&] { return validationReceipts.calls[0] != 0; });
              const auto &validationCompletion =
                  completed(validationReceipts.at(0), validationId, 8);
              const auto &validated =
                  std::get<Reply::Native>(validationCompletion.reply().result);
              REQUIRE(validated.refusal == LC_OffsetCurveRefusal::None);
              REQUIRE(validated.changed);
              auto admitted =
                  validationCompletion.nativeValidatedSource(attributes);
              REQUIRE(admitted);
              REQUIRE(admitted->sourceDefinition());

              RS_Graphic graphic;
              graphic.initForNewDocument();
              auto *layer = new RS_Layer("Offset");
              graphic.addLayer(layer);
              admitted->setLayer(layer);
              graphic.addEntity(admitted.release());
              const auto fingerprint = RS_Spline::geometryFingerprint(cache);
              for (const Lane &lane : lanes) {
                CAPTURE(lane.extension);
#ifndef DWGSUPPORT
                if (lane.format == RS2::FormatDWG ||
                    lane.format == RS2::FormatDWG2018)
                  continue;
#endif
                const auto path = directory.file(std::to_string(generationId) +
                                                 "-" + lane.extension);
                REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
                for (int pass = 0; pass < 2; ++pass) {
                  RS_Graphic reopened;
                  REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                  LC_OffsetCurve *reopenedOffset = nullptr;
                  for (RS_Entity *entity : reopened) {
                    if (entity->isDeleted() ||
                        entity->rtti() != RS2::EntityOffsetCurve)
                      continue;
                    REQUIRE(reopenedOffset == nullptr);
                    reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
                  }
                  REQUIRE(reopenedOffset);
                  REQUIRE(reopenedOffset->sourceDefinition());
                  CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                        definition.signedDistance);
                  CHECK(RS_Spline::geometryFingerprint(
                            reopenedOffset->getData()) == fingerprint);
                  const auto *reopenedData = std::get_if<LC_HyperbolaData>(
                      &reopenedOffset->sourceDefinition()->source.value);
                  REQUIRE(reopenedData);
                  CHECK(reopenedData->center.distanceTo(data.center) < 1e-9);
                  CHECK(reopenedData->majorP.distanceTo(data.majorP) < 1e-9);
                  CHECK(reopenedData->ratio == data.ratio);
                  CHECK(reopenedData->angle1 == data.angle1);
                  CHECK(reopenedData->angle2 == data.angle2);
                  CHECK(reopenedData->reversed == data.reversed);
                  CHECK(reopenedData->reversed == data.reversed);
                  if (pass == 0)
                    REQUIRE(
                        lc::test::exportDrawing(reopened, path, lane.format));
                }
#ifdef DWGSUPPORT
                if (!libreDwgReader.isEmpty() &&
                    (lane.format == RS2::FormatDWG ||
                     lane.format == RS2::FormatDWG2018)) {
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
                  const QJsonArray objects =
                      document.object().value("OBJECTS").toArray();
                  CHECK(std::any_of(
                      objects.begin(), objects.end(),
                      [](const QJsonValue &value) {
                        const QJsonObject object = value.toObject();
                        if (object.value("entity").toString() != "SPLINE")
                          return false;
                        bool offsetApp = false;
                        bool typedSource = false;
                        for (const QJsonValue &record :
                             object.value("eed").toArray()) {
                          const QString entry =
                              record.toObject().value("value").toString();
                          offsetApp = offsetApp || entry == "LC_OFFSET_CURVE";
                          typedSource = typedSource || entry == "TYPED_SOURCE";
                        }
                        return offsetApp && typedSource;
                      }));
                }
#endif
              }
              ++persistedRows;
            }
          }
        }
      }
    }
  }
  CHECK(persistedRows == origins.size() * intervals.size() * 2 * 2 * 2 +
                             intervals.size() * 2 * 2 * 2);
}

TEST_CASE(
    "high-origin bounded hyperbola cusp results persist across file lanes",
    "[lc-offsetcurve][worker-client][hyperbola][cusp][large-origin]["
    "persistence]") {
  REQUIRE(lc::test::ensureSettings());
  lc::test::QuietLog quiet;
  lc::test::OutputDirectory directory("offset-hyperbola-high-origin");
  auto &rt = runtime();
  OwnedClient client{rt};
  RS_EntityContainer owner;
  RS_Line attributes{&owner, RS_LineData{{0, 0}, {1, 0}}};
  const std::array<RS_Vector, 3> origins{{{1e6, -1e6},
                                         {1e9, -2e9},
                                         {1e12, -2e12}}};

  struct Lane {
    RS2::FormatType format;
    const char *extension;
  };
  const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                   {RS2::FormatDXFRW2000, "r2000.dxf"},
                                   {RS2::FormatDWG, "r2000.dwg"},
                                   {RS2::FormatDXFRW2018, "r2018.dxf"},
                                   {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
  QString libreDwgReader = qEnvironmentVariable("DWGREAD");
  if (libreDwgReader.isEmpty())
    libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

  qint64 requestId = 220000;
  std::size_t admittedRows = 0;
  for (const RS_Vector &origin : origins) {
    const bool veryHighOrigin = std::abs(origin.x) > 1e11 ||
                                std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    for (const double ratio : {0.05, 0.2}) {
      const LC_HyperbolaData data{
          origin, {semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
          ratio,  -0.4,
          0.4,    false};
      const LC_OffsetSourceGeometry source{data};
      REQUIRE(source.isWellFormed());
      const double vertexRadius = data.majorP.magnitude() * ratio * ratio;
      for (const double fraction : {0.5, 1.0, 1.5}) {
        for (const double sign : {-1.0, 1.0}) {
          const double signedDistance = sign * fraction * vertexRadius;
          CAPTURE(origin.x, origin.y, ratio, fraction, sign, signedDistance);
          const double requestedTolerance = veryHighOrigin ? 0.05 : 1e-4;
          const LC_OffsetSourceDefinition definition{
              source, signedDistance, requestedTolerance, false};
          const qint64 generationId = requestId++;
          Receipts generationReceipts;
          REQUIRE(client.get().submit(
              {token(generationId), Req::GenerateSource{definition, {}}},
              Client::Mode::Commit, generationReceipts.into(0)));
          rt.until([&] { return generationReceipts.calls[0] != 0; });
          const auto &generationCompletion =
              completed(generationReceipts.at(0), generationId, 7);
          const auto &generated =
              std::get<Reply::Native>(generationCompletion.reply().result);
          REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
          REQUIRE(generated.ordinaryStatus == Reply::OrdinaryStatus::Complete);
          REQUIRE_FALSE(generated.ordinary.empty());

          RS_SplineData cache;
          REQUIRE(
              LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
          const qint64 validationId = requestId++;
          Receipts validationReceipts;
          REQUIRE(client.get().submit(
              {token(validationId),
               Req::ValidateSourceCache{cache, definition, {}}},
              Client::Mode::Commit, validationReceipts.into(0)));
          rt.until([&] { return validationReceipts.calls[0] != 0; });
          const auto &validationCompletion =
              completed(validationReceipts.at(0), validationId, 8);
          const auto &validated =
              std::get<Reply::Native>(validationCompletion.reply().result);
          REQUIRE(validated.refusal == LC_OffsetCurveRefusal::None);
          REQUIRE(validated.changed);
          auto admitted =
              validationCompletion.nativeValidatedSource(attributes);
          REQUIRE(admitted);
          ++admittedRows;

          RS_Graphic graphic;
          graphic.initForNewDocument();
          auto *layer = new RS_Layer("Offset");
          graphic.addLayer(layer);
          REQUIRE(admitted->sourceDefinition());
          CHECK(admitted->sourceDefinition()->source.kind() ==
                LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
          CHECK(admitted->sourceDefinition()->signedDistance == signedDistance);
          exactCache(admitted->getData(), cache);
          const std::uint64_t expectedFingerprint =
              RS_Spline::geometryFingerprint(admitted->getData());
          admitted->setLayer(layer);
          graphic.addEntity(admitted.release());

          for (const Lane &lane : lanes) {
            CAPTURE(lane.extension);
#ifndef DWGSUPPORT
            if (lane.format == RS2::FormatDWG ||
                lane.format == RS2::FormatDWG2018)
              continue;
#endif
            const auto path = directory.file(std::to_string(generationId) +
                                             "-" + lane.extension);
            REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
            std::vector<std::uint64_t> actualFragments;
            LC_OffsetCurve *reopenedOffset = nullptr;
            for (RS_Entity *entity : reopened) {
              if (entity->isDeleted())
                continue;
              if (entity->rtti() == RS2::EntityOffsetCurve) {
                REQUIRE(reopenedOffset == nullptr);
                reopenedOffset = dynamic_cast<LC_OffsetCurve *>(entity);
              } else if (entity->rtti() == RS2::EntitySpline) {
                const auto *spline = dynamic_cast<RS_Spline *>(entity);
                REQUIRE(spline);
                actualFragments.push_back(
                    RS_Spline::geometryFingerprint(spline->getData()));
              }
            }
            REQUIRE(reopenedOffset);
            REQUIRE(reopenedOffset->sourceDefinition());
            CHECK(reopenedOffset->sourceDefinition()->source.kind() ==
                  LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
            CHECK(reopenedOffset->sourceDefinition()->signedDistance ==
                  signedDistance);
            CHECK(RS_Spline::geometryFingerprint(reopenedOffset->getData()) ==
                  expectedFingerprint);
            CHECK(actualFragments.empty());

#ifdef DWGSUPPORT
            if (!libreDwgReader.isEmpty() &&
                (lane.format == RS2::FormatDWG ||
                 lane.format == RS2::FormatDWG2018)) {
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
              const QJsonArray objects =
                  document.object().value("OBJECTS").toArray();
              std::size_t splineCount = 0;
              bool hasOffsetApp = false;
              bool hasTypedSource = false;
              for (const QJsonValue &objectValue : objects) {
                const QJsonObject object = objectValue.toObject();
                if (object.value("entity").toString() != "SPLINE")
                  continue;
                ++splineCount;
                for (const QJsonValue &record : object.value("eed").toArray()) {
                  const QString value =
                      record.toObject().value("value").toString();
                  hasOffsetApp = hasOffsetApp || value == "LC_OFFSET_CURVE";
                  hasTypedSource = hasTypedSource || value == "TYPED_SOURCE";
                }
              }
              CHECK(splineCount == 1);
              CHECK(hasOffsetApp);
              CHECK(hasTypedSource);
            }
#endif
          }
        }
      }
    }
  }
  CHECK(admittedRows == origins.size() * 2 * 3 * 2);
}

TEST_CASE("Tangent-constrained fit-point spline-points trim runs through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][fit-points][tangents][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    LC_SplinePointsData sourceData{false, false};
    sourceData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    sourceData.fitTangentsConstrained = true;
    sourceData.fitTolerance = 1e-10;
    LC_SplinePoints source{nullptr, sourceData};
    LC_CurveJet start;
    LC_CurveJet end;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
    REQUIRE(source.tryEvaluateJet(static_cast<double>(source.getSegmentCount()),
                                  LC_CurveEvaluationSide::Left, end));
    source.getData().fitStartTangent = start.first;
    source.getData().fitEndTangent = end.first;
    REQUIRE(source.fitTangentsMatchCurve());

    std::array<LC_SplinePointsData, 5> profiles;
    profiles[0] = source.getData();
    LC_SplinePoints reversed{nullptr, profiles[0]};
    reversed.revertDirection();
    REQUIRE(reversed.fitTangentsMatchCurve());
    profiles[1] = reversed.getData();
    LC_SplinePoints affine{nullptr, profiles[0]};
    affine.scale({0, 0}, {1.5, 0.75});
    REQUIRE(affine.fitTangentsMatchCurve());
    profiles[2] = affine.getData();
    LC_SplinePointsData repeatedFitPoints{false, false};
    repeatedFitPoints.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}};
    profiles[3] = repeatedFitPoints;
    LC_SplinePointsData separatedRepeatedFitPoints{false, false};
    separatedRepeatedFitPoints.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0},
                                                {3, 1}, {3, 1}, {4, 0}};
    profiles[4] = separatedRepeatedFitPoints;

    const std::array<double, 2> distances{{0.2, 0.5}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints profile{nullptr, profiles[profileIndex]};
        LC_CurveJet midpoint;
        for (double parameter = 0.1; parameter < static_cast<double>(profile.getSegmentCount()); parameter += 0.1) {
            if (profile.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, midpoint) &&
                midpoint.first.magnitude() > 0.0) {
                break;
            }
        }
        REQUIRE(midpoint.first.magnitude() > 0.0);
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        REQUIRE(normal.magnitude() > 0.0);
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};

        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(distanceIndex, side);
                const std::size_t requestId = 1 + profileIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distances[distanceIndex]; data.number = 1;
                data.multipleCopies = true; data.keepOriginals = true;
                LC_OffsetBatchPreparation prepared{data, {&profile}, false, {}};
                LC_DocumentModificationBatch batch;

                REQUIRE_FALSE(prepared.advance(batch));
                CHECK(prepared.pendingSource() == &profile);
                auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& operation = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                      LC_OffsetSourceGeometry::Kind::SplinePoints);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &profile);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                CHECK_FALSE(profile.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}

TEST_CASE("Repeated fit-point trims round-trip through DXF and DWG",
          "[lc-offsetcurve][worker-client][fit-points][trim][persistence]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory directory("offset-worker-repeated-fit-point-trim");
    auto& rt = runtime();
    OwnedClient owned{rt};
    LC_SplinePointsData sourceData{false, false};
    sourceData.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {2, 0},
                               {3, 1}, {3, 1}, {4, 0}};
    LC_SplinePointsData leadingRepeated = sourceData;
    leadingRepeated.splinePoints = {{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    LC_SplinePointsData trailingRepeated = sourceData;
    trailingRepeated.splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}};
    LC_SplinePointsData closedRepeated{true, false};
    closedRepeated.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, 0}};
    LC_SplinePointsData closedInteriorRepeated{true, false};
    closedInteriorRepeated.splinePoints = {{0, 0}, {10, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData closedNearCoincident{true, false};
    closedNearCoincident.splinePoints = {{0, 0}, {10, 0}, {10.001, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData openNearCoincident{false, false};
    openNearCoincident.splinePoints = {{0, 0}, {1, 1}, {1.0001, 1.0001}, {2, 0}, {3, 1}};
    std::array<LC_SplinePointsData, 27> sourceProfiles{{sourceData, sourceData,
                                                      leadingRepeated, trailingRepeated,
                                                      closedRepeated, closedInteriorRepeated,
                                                      closedNearCoincident, openNearCoincident}};
    std::reverse(sourceProfiles[1].splinePoints.begin(), sourceProfiles[1].splinePoints.end());
    const std::array<double, 3> conditioningScales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> conditioningOrigins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    for (std::size_t transformIndex = 0; transformIndex < conditioningScales.size(); ++transformIndex) {
        const double scale = conditioningScales[transformIndex];
        const RS_Vector origin = conditioningOrigins[transformIndex] * scale;
        const bool reflected = transformIndex == 2;
        LC_SplinePointsData openBoundary{false, false};
        openBoundary.fitTolerance = 1e-8 * scale;
        openBoundary.splinePoints = {{0, 0}, {1, 1}, {1.000051, 1.000051}, {2, 0}, {3, 1}};
        LC_SplinePointsData closedBoundary{true, false};
        closedBoundary.fitTolerance = 1e-8 * scale;
        closedBoundary.splinePoints = {{0, 0}, {10, 0}, {10.00051, 0}, {13, 8}, {4, 13}, {-3, 8}};
        for (LC_SplinePointsData* profile : {&openBoundary, &closedBoundary}) {
            for (RS_Vector& point : profile->splinePoints) {
                point.x = origin.x + scale * point.x;
                point.y = origin.y + scale * (reflected ? -point.y : point.y);
            }
        }
        sourceProfiles[8 + transformIndex * 2] = openBoundary;
        sourceProfiles[9 + transformIndex * 2] = closedBoundary;
    }
    const double openPlacementGap = 2e-4;
    const double closedPlacementGap = 2e-3;
    sourceProfiles[14] = LC_SplinePointsData{false, false};
    sourceProfiles[14].splinePoints = {{0, 0}, {openPlacementGap, 0}, {1, 1}, {2, 0}, {3, 1}};
    sourceProfiles[15] = LC_SplinePointsData{false, false};
    sourceProfiles[15].splinePoints = {{0, 0}, {1, 1}, {1 + openPlacementGap, 1 + openPlacementGap}, {2, 0}, {3, 1}};
    sourceProfiles[16] = LC_SplinePointsData{false, false};
    sourceProfiles[16].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + openPlacementGap, 1}};
    sourceProfiles[17] = sourceProfiles[15];
    std::reverse(sourceProfiles[17].splinePoints.begin(), sourceProfiles[17].splinePoints.end());
    sourceProfiles[18] = LC_SplinePointsData{true, false};
    sourceProfiles[18].splinePoints = {{0, 0}, {closedPlacementGap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[19] = LC_SplinePointsData{true, false};
    sourceProfiles[19].splinePoints = {{0, 0}, {10, 0}, {10 + closedPlacementGap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[20] = LC_SplinePointsData{true, false};
    sourceProfiles[20].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + closedPlacementGap, 8}, {4, 13}, {-3, 8}};
    sourceProfiles[21] = LC_SplinePointsData{true, false};
    sourceProfiles[21].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, closedPlacementGap}};
    sourceProfiles[22] = LC_SplinePointsData{true, false};
    sourceProfiles[22].splinePoints = {{-5, -3}, {5, 3}, {-5, 3}, {5, -3}};
    sourceProfiles[23] = sourceProfiles[22];
    for (RS_Vector& point : sourceProfiles[23].splinePoints) {
        const double reflectedY = -point.y;
        point = {-18.0 + 0.5 * (point.x * std::cos(0.41) - reflectedY * std::sin(0.41)),
                 27.0 + 0.5 * (point.x * std::sin(0.41) + reflectedY * std::cos(0.41))};
    }
    std::reverse(sourceProfiles[23].splinePoints.begin(), sourceProfiles[23].splinePoints.end());
    sourceProfiles[24] = LC_SplinePointsData{true, false};
    constexpr double starPi = 3.14159265358979323846;
    for (const std::size_t vertex : {0U, 2U, 4U, 1U, 3U}) {
        const double angle = -starPi / 2.0 + 2.0 * starPi * static_cast<double>(vertex) / 5.0;
        sourceProfiles[24].splinePoints.emplace_back(8.0 * std::cos(angle),
                                                      8.0 * std::sin(angle));
    }
    sourceProfiles[25] = sourceProfiles[24];
    const RS_Vector repeatedStarPoint = sourceProfiles[25].splinePoints[1];
    sourceProfiles[25].splinePoints.insert(sourceProfiles[25].splinePoints.begin() + 2,
                                           repeatedStarPoint);
    sourceProfiles[26] = sourceProfiles[24];
    for (RS_Vector& point : sourceProfiles[26].splinePoints) {
        const double reflectedY = -point.y;
        point = {1.0e6 + 1.25 * (point.x * std::cos(0.73) - reflectedY * std::sin(0.73)),
                 -2.0e6 + 1.25 * (point.x * std::sin(0.73) + reflectedY * std::cos(0.73))};
    }
    std::reverse(sourceProfiles[26].splinePoints.begin(), sourceProfiles[26].splinePoints.end());
    for (std::size_t profileIndex = 14; profileIndex < sourceProfiles.size(); ++profileIndex)
        sourceProfiles[profileIndex].fitTolerance = 1e-8;
    const std::array<double, 2> distances{{0.2, 0.5}};
    const std::array<double, 2> sides{{1.0, -1.0}};
    struct Lane {
        RS2::FormatType format;
        const char* extension;
    };
    const std::array<Lane, 5> lanes{{{RS2::FormatDXFRW14, "r14.dxf"},
                                     {RS2::FormatDXFRW2000, "r2000.dxf"},
                                     {RS2::FormatDWG, "r2000.dwg"},
                                     {RS2::FormatDXFRW2018, "r2018.dxf"},
                                     {RS2::FormatDWG2018, "r2018.dwg"}}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty())
        libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif

    std::size_t fixture = 0;
    for (std::size_t profileIndex = 0; profileIndex < sourceProfiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, sourceProfiles[profileIndex]};
        LC_CurveJet sourceJet;
        REQUIRE(source.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, sourceJet));
        REQUIRE(sourceJet.first.magnitude() > 0.0);
        const RS_Vector leftNormal{-sourceJet.first.y / sourceJet.first.magnitude(), sourceJet.first.x / sourceJet.first.magnitude()};
        const double distanceScale = profileIndex == 7 ? 0.1
            : profileIndex >= 24 && profileIndex <= 26 ? 1.0
            : profileIndex >= 14 ? ((profileIndex % 2 == 0) ? 0.01 : 0.1)
            : profileIndex >= 8 ? conditioningScales[(profileIndex - 8) / 2] *
                                     ((profileIndex % 2 == 0) ? 0.1 : 1.0)
                                : 1.0;
        const double pickScale = profileIndex >= 8 && profileIndex < 14
            ? conditioningScales[(profileIndex - 8) / 2]
            : 1.0;
        for (const double distance : distances) {
            for (const double side : sides) {
                const double actualDistance = distance * distanceScale;
                CAPTURE(distance, actualDistance, side);
                RS_OffsetData offset;
                offset.coord = sourceJet.point + leftNormal * (side * 8.0 * pickScale);
                offset.distance = actualDistance;
                offset.number = 1;
                offset.multipleCopies = true;
                offset.keepOriginals = true;
                offset.sideFallback = offset.coord;
                LC_OffsetBatchPreparation prepared{offset, {&source}, false, {}};
                LC_DocumentModificationBatch batch;
                REQUIRE_FALSE(prepared.advance(batch));
                const qint64 requestId = static_cast<qint64>(fixture + 1);
                const auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& produce = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(produce.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(produce.source).kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
                Receipts receipts;
                REQUIRE(owned.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));
                REQUIRE(prepared.outcome().sources.size() == 1);
                REQUIRE(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());

                RS_Graphic graphic;
                graphic.initForNewDocument();
                auto* offsetLayer = new RS_Layer("Offset");
                graphic.addLayer(offsetLayer);
                std::vector<RS_SplineData> expected;
                for (const RS_Entity* generated : batch.entitiesToAdd) {
                    REQUIRE(generated);
                    const auto* spline = dynamic_cast<const RS_Spline*>(generated);
                    REQUIRE(spline);
                    expected.push_back(spline->getData());
                    auto copy = std::unique_ptr<RS_Entity>{generated->clone()};
                    REQUIRE(copy);
                    copy->setLayer(offsetLayer);
                    graphic.addEntity(copy.release());
                }
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
                CHECK_FALSE(source.isDeleted());

                for (const Lane& lane : lanes) {
#ifndef DWGSUPPORT
                    if (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)
                        continue;
#endif
                    CAPTURE(lane.extension);
                    const auto path = directory.file(std::to_string(fixture) + "-" + lane.extension);
                    REQUIRE(lc::test::exportDrawing(graphic, path, lane.format));
#ifdef DWGSUPPORT
                    if (!libreDwgReader.isEmpty() && (lane.format == RS2::FormatDWG || lane.format == RS2::FormatDWG2018)) {
                        QProcess reader;
                        reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(path)});
                        REQUIRE(reader.waitForStarted());
                        REQUIRE(reader.waitForFinished(30000));
                        INFO(reader.readAllStandardError().toStdString());
                        REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                        REQUIRE(reader.exitCode() == 0);
                        const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                        REQUIRE(document.isObject());
                        const QJsonArray objects = document.object().value("OBJECTS").toArray();
                        std::vector<bool> matchedObjects(static_cast<std::size_t>(objects.size()), false);
                        for (const RS_SplineData& wanted : expected) {
                            bool found = false;
                            for (qsizetype objectIndex = 0; objectIndex < objects.size(); ++objectIndex) {
                                if (matchedObjects[static_cast<std::size_t>(objectIndex)])
                                    continue;
                                const QJsonObject object = objects[objectIndex].toObject();
                                if (object.value("entity").toString() != "SPLINE" || object.value("degree").toInt() != wanted.degree)
                                    continue;
                                const QJsonArray knots = object.value("knots").toArray();
                                const QJsonArray controls = object.value("ctrl_pts").toArray();
                                if (knots.size() != static_cast<qsizetype>(wanted.knotslist.size()) ||
                                    controls.size() != static_cast<qsizetype>(wanted.controlPoints.size()))
                                    continue;
                                bool matches = true;
                                for (qsizetype i = 0; i < knots.size() && matches; ++i)
                                    matches = std::abs(knots[i].toDouble() - wanted.knotslist[static_cast<std::size_t>(i)]) <= 1e-10;
                                for (qsizetype i = 0; i < controls.size() && matches; ++i) {
                                    const std::size_t index = static_cast<std::size_t>(i);
                                    const QJsonObject point = controls[i].toObject();
                                    const double weight = wanted.weights.empty() ? 1.0 : wanted.weights[index];
                                    matches = std::abs(point.value("x").toDouble() - wanted.controlPoints[index].x) <= 1e-9 &&
                                        std::abs(point.value("y").toDouble() - wanted.controlPoints[index].y) <= 1e-9 &&
                                        std::abs(point.value("z").toDouble() - wanted.controlPoints[index].z) <= 1e-9 &&
                                        std::abs(point.value("w").toDouble(1.0) - weight) <= 1e-9;
                                }
                                if (matches) {
                                    matchedObjects[static_cast<std::size_t>(objectIndex)] = true;
                                    found = true;
                                    break;
                                }
                            }
                            CHECK(found);
                        }
                    }
#endif
                    RS_Graphic reopened;
                    REQUIRE(lc::test::importDrawing(reopened, path, lane.format));
                    std::vector<RS_SplineData> actual;
                    for (const RS_Entity* entity : reopened) {
                        if (entity->isDeleted() || !entity->getLayer() || entity->getLayer()->getName() != "Offset")
                            continue;
                        const auto* spline = dynamic_cast<const RS_Spline*>(entity);
                        REQUIRE(spline);
                        actual.push_back(spline->getData());
                    }
                    REQUIRE(actual.size() == expected.size());
                    for (std::size_t i = 0; i < expected.size(); ++i) {
                        REQUIRE(actual[i].degree == expected[i].degree);
                        REQUIRE(actual[i].knotslist.size() == expected[i].knotslist.size());
                        REQUIRE(actual[i].weights.size() == expected[i].weights.size());
                        REQUIRE(actual[i].controlPoints.size() == expected[i].controlPoints.size());
                        for (std::size_t knot = 0; knot < expected[i].knotslist.size(); ++knot)
                            CHECK(std::abs(actual[i].knotslist[knot] - expected[i].knotslist[knot]) <= 1e-9);
                        for (std::size_t weight = 0; weight < expected[i].weights.size(); ++weight)
                            CHECK(std::abs(actual[i].weights[weight] - expected[i].weights[weight]) <= 1e-9);
                        for (std::size_t point = 0; point < expected[i].controlPoints.size(); ++point)
                            CHECK(actual[i].controlPoints[point].distanceTo(expected[i].controlPoints[point]) <= 1e-8);
                    }
                }
                ++fixture;
            }
        }
    }
}

TEST_CASE("All-coincident fit-point trims fail closed through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][fit-points][singular]"
          "[trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    std::array<LC_SplinePointsData, 1> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        const auto originalData = source.getData();
        RS_OffsetData data;
        data.coord = {0.5, 0.5};
        data.distance = 0.2;
        data.number = 1;
        data.multipleCopies = true;
        data.keepOriginals = true;
        LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
        LC_DocumentModificationBatch batch;

        REQUIRE_FALSE(prepared.advance(batch));
        CHECK(prepared.pendingSource() == &source);
        auto request = prepared.request(token(1 + profileIndex));
        REQUIRE(request);
        REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
        const auto& operation = std::get<Req::Produce>(request->operation);
        REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
        CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);

        Receipts receipts;
        REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
        rt.until([&] { return receipts.calls[0] != 0; });
        const auto& completion = completed(receipts.at(0), 1 + profileIndex, 5);
        const auto* result = std::get_if<Reply::Produced>(&completion.reply().result);
        REQUIRE(result);
        CHECK(result->outputStatus == Reply::OrdinaryStatus::None);
        CHECK(result->source.status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(result->source.copiesMade == 0);
        CHECK(result->source.engineStatus != LC_CurveOffsetStatus::Ok);
        CHECK(result->outputs.empty());

        REQUIRE(prepared.accept(completion));
        REQUIRE(prepared.advance(batch));
        REQUIRE(prepared.outcome().sources.size() == 1);
        CHECK(prepared.outcome().sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK_FALSE(prepared.outcome().sources.front().complete());
        CHECK(batch.entitiesToAdd.empty());
        CHECK(batch.entitiesToDelete.empty());
        CHECK_FALSE(source.isDeleted());
        CHECK(source.getData().splinePoints == originalData.splinePoints);
        CHECK(source.getData().controlPoints == originalData.controlPoints);
        prepared.release();
    }
}

TEST_CASE("Stationary control-point spline-points trim runs through worker preparation",
          "[lc-offsetcurve][worker-client][ordered-preparation][spline-points][stationary][trim]") {
    auto& rt = runtime();
    OwnedClient client{rt};
    const auto makeProfile = [](std::vector<RS_Vector> controls) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = std::move(controls);
        return data;
    };
    const std::array<LC_SplinePointsData, 5> profiles{{
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                     {3, 1}, {3, 1}, {3, 1}, {4, 0}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                     {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}}),
        makeProfile({{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}}),
        makeProfile({{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}})
    }};
    const std::array<double, 2> distances{{0.2, 0.5}};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        const std::vector<RS_Vector> originalControls = source.getData().controlPoints;
        LC_CurveJet midpoint;
        const double endParameter = static_cast<double>(source.getSegmentCount());
        for (double parameter = 0.1; parameter < endParameter; parameter += 0.1) {
            if (source.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, midpoint) &&
                midpoint.first.magnitude() > 0.0) {
                break;
            }
        }
        REQUIRE(midpoint.first.magnitude() > 0.0);
        RS_Vector normal{-midpoint.first.y, midpoint.first.x};
        normal = normal / normal.magnitude() * 8.0;
        const std::array<RS_Vector, 2> sidePicks{{midpoint.point + normal, midpoint.point - normal}};

        for (std::size_t distanceIndex = 0; distanceIndex < distances.size(); ++distanceIndex) {
            for (std::size_t side = 0; side < sidePicks.size(); ++side) {
                CAPTURE(distanceIndex, side);
                const std::size_t requestId = 1 + profileIndex * 4 + distanceIndex * 2 + side;
                Receipts receipts;
                RS_OffsetData data;
                data.coord = sidePicks[side]; data.distance = distances[distanceIndex]; data.number = 1;
                data.multipleCopies = true; data.keepOriginals = true;
                LC_OffsetBatchPreparation prepared{data, {&source}, false, {}};
                LC_DocumentModificationBatch batch;

                REQUIRE_FALSE(prepared.advance(batch));
                CHECK(prepared.pendingSource() == &source);
                auto request = prepared.request(token(requestId));
                REQUIRE(request);
                REQUIRE(std::holds_alternative<Req::Produce>(request->operation));
                const auto& operation = std::get<Req::Produce>(request->operation);
                REQUIRE(std::holds_alternative<LC_OffsetSourceGeometry>(operation.source));
                CHECK(std::get<LC_OffsetSourceGeometry>(operation.source).kind() ==
                      LC_OffsetSourceGeometry::Kind::SplinePoints);
                REQUIRE(client.get().submit(*request, Client::Mode::Commit, receipts.into(0)));
                rt.until([&] { return receipts.calls[0] != 0; });
                const auto& completion = completed(receipts.at(0), requestId, 5);
                REQUIRE(prepared.accept(completion));
                REQUIRE(prepared.advance(batch));

                REQUIRE(prepared.outcome().sources.size() == 1);
                CHECK(prepared.outcome().sources.front().source == &source);
                CHECK(prepared.outcome().sources.front().complete());
                REQUIRE_FALSE(batch.entitiesToAdd.empty());
                CHECK(source.getData().controlPoints == originalControls);
                CHECK_FALSE(source.isDeleted());
                prepared.release();
                qDeleteAll(batch.entitiesToAdd);
                batch.entitiesToAdd.clear();
            }
        }
    }
}
